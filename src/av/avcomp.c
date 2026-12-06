/*
    Engine1999 - A 2D games engine written in C
    Copyright (C) 2026  Ekkehard Morgenstern

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

    ADDITIONAL PERMISSION (GPLv3 section 7): the Engine1999 Runtime Exception
        applies. Programs written in the built-in programming language, and
        executables made from them with BUILD, do not fall under this license
        as the exception describes (see the file LICENSE-EXCEPTION).

    CONTACT INFO:
        E-Mail: ekkehard@ekkehardmorgenstern.de
        Mail: Ekkehard Morgenstern, Mozartstr. 1, D-76744 Woerth am Rhein,
              Germany, Europe
*/

// The compose thread of the captures (avcomp.h).

#include "avcomp.h"
#include "avcap.h"
#include "av.h"
#include "shot.h"
#include <pthread.h>

static avq_t        avcomp_q;
static pthread_t    avcomp_thr;
static int          avcomp_state = 0;       // atomic: 0 not running, 1 running, 2 stopping
static int          avcomp_busy = 0;        // atomic: AVSNAP_SHOT snapshots posted and not served
static uint32_t     avcomp_shotbuf[SHOT_WIDTH * SHOT_HEIGHT];  // (the thread's own: the picture served to SCREENSHOT)

// the layers of a snapshot for shot_compose(); false when it is not one
static bool avcomp_layers( const avmsg_t* m, shot_layer_t* sl, int* pn, uint32_t* backdrop ) {
    const avsnap_t* sn = (const avsnap_t*) m->data;
    if ( m->kind != AVM_LAYERS || sn == 0 || m->len < sizeof(avsnap_t) || sn->n < 0 || sn->n > AVSNAP_MAXLAYERS ) {
        return false;
    }
    const uint8_t* base = (const uint8_t*) m->data;
    size_t npix = (size_t) SHOT_WIDTH * (size_t) SHOT_HEIGHT;
    for ( int i=0; i < sn->n; ++i ) {
        const avsnap_layer_t* l = &sn->lay[i];
        memset( &sl[i], 0, sizeof(sl[i]) );
        sl[i].priority = (uint8_t) i;
        sl[i].enabled = l->enabled;
        if ( !l->enabled ) {
            continue;
        }
        if ( l->argb != 0 && l->argb + npix * sizeof(uint32_t) <= m->len ) {
            sl[i].argb = (const uint32_t*)( base + l->argb );
        } else if ( l->mem != 0 && l->pal != 0 && l->mem + npix <= m->len && l->pal + 256U * sizeof(uint32_t) <= m->len ) {
            sl[i].mem = base + l->mem;
            sl[i].pal = (const uint32_t*)( base + l->pal );
        } else {
            sl[i].enabled = false;
        }
    }
    *pn = sn->n;
    *backdrop = sn->backdrop;
    return true;
}

// a newer video snapshot follows in the list
static bool avcomp_superseded( const avmsg_t* rest ) {
    for ( ; rest != 0; rest = rest->next ) {
        if ( rest->kind == AVM_LAYERS && rest->data != 0 && ((const avsnap_t*) rest->data)->purpose == AVSNAP_VIDEO ) {
            return true;
        }
    }
    return false;
}

static void avcomp_video( const avmsg_t* m, const shot_layer_t* sl, int n, uint32_t backdrop, bool superseded ) {
    if ( !avcap_video_active() ) {
        return;                                     // (the capture ended meanwhile)
    }
    if ( superseded || av_late( m->t ) ) {
        av_stat_add( superseded ? AVST_SUPER : AVST_COMPLATE, 1 );
        avcap_video_dropped( 1 );
        return;
    }
    avmsg_t* f = avcap_video_take();               // (an empty pool is counted there)
    if ( f == 0 ) {
        return;
    }
    if ( f->w != SHOT_WIDTH || f->h != SHOT_HEIGHT || f->cap < sizeof(uint32_t) * (size_t) SHOT_WIDTH * SHOT_HEIGHT ) {
        avcap_video_dropped( 1 );
        avmsg_free( f );
        return;
    }
    uint64_t c0 = avq_now();
    shot_compose( sl, n, backdrop, (uint32_t*) f->data );
    av_stat_max( AVST_COMPUS, ( avq_now() - c0 ) / 1000U );
    f->t = m->t;                                    // (the time of the picture is the time of the copy)
    avcap_video_post( f );
}

static void avcomp_shotkey( const shot_layer_t* sl, int n, uint32_t backdrop ) {
    avmsg_t* s = avmsg_new( AVM_SHOT );
    char name[80];
    if ( s == 0 ) {
        return;
    }
    s->w = SHOT_WIDTH; s->h = SHOT_HEIGHT;
    s->len = sizeof(uint32_t) * SHOT_WIDTH * SHOT_HEIGHT;
    s->data = malloc( s->len );
    shot_autoname( name, sizeof(name), time( 0 ), shot_nextnumber() );
    s->name = strdup( name );
    if ( s->data == 0 || s->name == 0 ) {
        avmsg_free( s );
        return;
    }
    shot_compose( sl, n, backdrop, (uint32_t*) s->data );
    av_post( s );
}

static void avcomp_handle( avmsg_t* m, bool stopping ) {
    shot_layer_t sl[AVSNAP_MAXLAYERS];
    int n = 0;
    uint32_t backdrop = 0;
    int purpose = m->kind == AVM_LAYERS && m->data != 0 && m->len >= sizeof(avsnap_t) ? ((const avsnap_t*) m->data)->purpose : -1;
    if ( !avcomp_layers( m, sl, &n, &backdrop ) ) {
        purpose = -1;
    }
    switch ( purpose ) {
        case AVSNAP_VIDEO:
            avcomp_video( m, sl, n, backdrop, stopping || avcomp_superseded( m->next ) );
            break;
        case AVSNAP_SHOTKEY:
            avcomp_shotkey( sl, n, backdrop );
            break;
        case AVSNAP_SHOT:
            shot_compose( sl, n, backdrop, avcomp_shotbuf );
            shot_serve_size( avcomp_shotbuf, SHOT_WIDTH, SHOT_HEIGHT );    // (false: the request was given up; nothing to do)
            break;
        default:
            break;
    }
    if ( m->kind == AVM_LAYERS && m->data != 0 && m->len >= sizeof(avsnap_t) && ((const avsnap_t*) m->data)->purpose == AVSNAP_SHOT ) {
        __atomic_sub_fetch( &avcomp_busy, 1, __ATOMIC_ACQ_REL );       // (served, or not a usable snapshot: the next request gets one)
    }
}

static void* avcomp_main( void* arg ) {
    (void) arg;
    for (;;) {
        bool stopping = __atomic_load_n( &avcomp_state, __ATOMIC_ACQUIRE ) == 2;   // (read before the take: all that was posted before the stop is in it)
        avmsg_t* l = avq_take( &avcomp_q );
        if ( l == 0 ) {
            if ( stopping ) {
                break;
            }
            struct timespec ts = { 0, 2000000L };   // 2 ms
            nanosleep( &ts, 0 );
            continue;
        }
        while ( l != 0 ) {
            avmsg_t* nx = l->next;
            avcomp_handle( l, stopping );          // (l->next still links the rest: a newer snapshot drops this one)
            l->next = 0;
            avmsg_free( l );
            l = nx;
        }
    }
    return 0;
}

bool avcomp_start( void ) {
    int expect = 0;
    if ( !__atomic_compare_exchange_n( &avcomp_state, &expect, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        return expect == 1;
    }
    if ( pthread_create( &avcomp_thr, 0, avcomp_main, 0 ) != 0 ) {
        __atomic_store_n( &avcomp_state, 0, __ATOMIC_RELEASE );
        return false;
    }
    return true;
}

void avcomp_stop( void ) {
    int expect = 1;
    if ( !__atomic_compare_exchange_n( &avcomp_state, &expect, 2, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        return;
    }
    pthread_join( avcomp_thr, 0 );
    avmsg_freelist( avq_take( &avcomp_q ) );       // (posted while it ended)
    __atomic_store_n( &avcomp_busy, 0, __ATOMIC_RELEASE );
    __atomic_store_n( &avcomp_state, 0, __ATOMIC_RELEASE );
}

bool avcomp_post( avmsg_t* m ) {
    if ( m == 0 ) {
        return false;
    }
    if ( __atomic_load_n( &avcomp_state, __ATOMIC_ACQUIRE ) != 1 ) {
        avmsg_free( m );
        return false;
    }
    if ( m->kind == AVM_LAYERS && m->data != 0 && ((const avsnap_t*) m->data)->purpose == AVSNAP_SHOT ) {
        __atomic_add_fetch( &avcomp_busy, 1, __ATOMIC_ACQ_REL );
    }
    avq_push( &avcomp_q, m );
    return true;
}

bool avcomp_shot_busy( void ) {
    return __atomic_load_n( &avcomp_busy, __ATOMIC_ACQUIRE ) > 0;
}
