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

#include "sdlscreen.h"
#include "fixclock.h"
#include "sdlscript.h"
#include "ansi.h"
#include "sdllayer.h"
#include "glload.h"
#include "sdlevent.h"
#include "textscreen.h"
#include "tilescreen.h"
#include "sprscreen.h"
#include "sdlutil.h"
#include "gfxcore.h"
#include "sdlkeys.h"
#include "keystate.h"
#include "cursors.h"
#include "mouse.h"
#include "sdljoy.h"
#include "scrdrv.h"
#include "clipboard.h"
#include "shot.h"
#include "av.h"
#include "avcap.h"
#include "avcomp.h"

#define NLAYERS 5
#define LAY_BG          0
#define LAY_TIL         1
#define LAY_TXT         2
#define LAY_GFX         3
#define LAY_SPR         4

static sdllayer_t layers[NLAYERS];
static const char* const layer_titles[NLAYERS] = {
    "background", "tiles", "text", "graphics", "sprites"
};

// The 32 bit layer of the hardware 3D renderer (sdlscr_3d_put()): ARGB pixels, no palette. It has no place of its own in the stack: it is drawn
// just below the layer the 3D view belongs to (the graphics target when the picture was put), so that what a program draws on that layer
// (the HUD) stays in front of the 3D picture, and the sprites and the text layer keep their places. lay3d_under is the layer index, or -1 when
// the 3D layer is not shown; the program thread sets it, the screen thread reads it (atomic).
#define LAY_3D          NLAYERS
static sdllayer_t lay3d;
static int lay3d_under = -1;        // the layer the 3D picture was put for (program thread writes, screen thread reads)
static int lay3d_place = -1;        // the layer it is drawn below (screen thread only, see lay3d_settle())
static int lay3d_prev = -1;         // the layer the picture was put for before lay3d_under (atomic: the capture thread reads it, see sdlcap_read())
static int lay3d_x0 = -1, lay3d_y0 = -1, lay3d_x1 = -1, lay3d_y1 = -1;     // the region of the last picture (program thread)

static bool init_layers( SDL_Renderer* renderer ) {
    if ( !sdllay_init_many( &layers[0], NLAYERS, layer_titles, renderer ) ) {
        return false;
    }
    if ( !sdllay_init32( &lay3d, "3d", NLAYERS, renderer ) ) {
        sdllay_cleanup_many( &layers[0], NLAYERS );
        return false;
    }
    cursors_palette( layers[LAY_SPR].palette );     // (the pointer's colors, the reserved last entries of the sprite palette)
    return true;
}

static void cleanup_layers( void ) {
    sdllay_cleanup_many( &layers[0], NLAYERS );
    sdllay_cleanup( &lay3d );
}

// the layers from the back to the front: indices into layers[], and LAY_3D where the 3D layer comes; returns how many
// The 3D picture moves to its new place in the stack only when the layer it was put for is on (the screen thread, after sdllay_snapshot()). A program
// that flips two graphics layers puts the picture for the back layer first and draws the HUD on it, and switches layers when it is done: placed at once, the
// picture would lie over the old, still visible layer for that time and hide the part of the HUD inside the 3D region (the compass flickered).
static void lay3d_settle( void ) {
    int want = __atomic_load_n( &lay3d_under, __ATOMIC_ACQUIRE );
    if ( want < 0 || layers[want].vis || lay3d_place < 0 ) {
        __atomic_store_n( &lay3d_place, want, __ATOMIC_RELEASE );   // (the capture thread reads it)
    } else if ( !layers[lay3d_place].vis ) {
        // a fast program flipped and put the next picture (for the layer that is hidden now) before this frame began: the layer it flipped to gets the
        // picture (it is the one that is on), the same rule as sdlcap_read()
        int prev = __atomic_load_n( &lay3d_prev, __ATOMIC_ACQUIRE );
        if ( prev >= 0 && layers[prev].vis ) {
            __atomic_store_n( &lay3d_place, prev, __ATOMIC_RELEASE );
        }
    }
}

static int layer_order( int* out ) {
    int under = lay3d_place;
    int n = 0;
    for ( int pri=0; pri < NLAYERS; ++pri ) {
        for ( int j=0; j < NLAYERS; ++j ) {
            if ( layers[j].priority == (uint8_t) pri ) {
                if ( j == under ) {
                    out[n++] = LAY_3D;
                }
                out[n++] = j;
                break;
            }
        }
    }
    return n;
}

static void draw_layers( SDL_Renderer* renderer ) {
    int ord[NLAYERS + 1];
    int n = layer_order( ord );
    for ( int i=0; i < n; ++i ) {
        sdllay_draw_texture( ord[i] == LAY_3D ? &lay3d : &layers[ord[i]], renderer );
    }
}

// the capture keys (roadmap item 83, owner's choice of 2026-12-05): Ctrl + left Shift + left Alt with A (audio capture), V (video capture),
// M (movie: video and audio in one file), S (stop every capture). The keys are the Engine's (not the program's); true when the key was one of them.
static bool sdlscr_capturekey( const SDL_KeyboardEvent* k ) {
    Uint16 mod = k->keysym.mod;
    if ( ( mod & KMOD_CTRL ) == 0 || ( mod & KMOD_LSHIFT ) == 0 || ( mod & KMOD_LALT ) == 0 ) {
        return false;
    }
    const char* err = 0;
    switch ( k->keysym.sym ) {
        case SDLK_a:
            if ( !k->repeat && !avcap_audio_begin( 0, 0, 0U, &err ) ) {
                av_reportf( "audio capture: %s", err );
            }
            return true;
        case SDLK_v:
            if ( !k->repeat && !avcap_video_begin( 0, false, 0, 0U, &err ) ) {
                av_reportf( "video capture: %s", err );
            }
            return true;
        case SDLK_m:
            if ( !k->repeat && !avcap_video_begin( 0, true, 0, 0U, &err ) ) {
                av_reportf( "movie capture: %s", err );
            }
            return true;
        case SDLK_s:
            if ( !k->repeat ) {
                bool v = avcap_video_end();         // (a movie with its sound)
                bool a = avcap_audio_end();
                if ( !v && !a ) {
                    av_reportf( "capture: none is running" );
                }
            }
            return true;
        default:
            return false;
    }
}

static void print_sdlerror( const char* scope ) {
    const char* msg = SDL_GetError();
    fprintf( stderr, "SDL error [%s]: %s\n", scope, msg );
}

static void render_tiles( struct _sdllayer_t* lay, void* usrdata ) {
    tilescr_render( lay->memory );
}

static void render_text( struct _sdllayer_t* lay, void* usrdata ) {
    txtscr_render( lay->memory );
}

static void render_sprites( struct _sdllayer_t* lay, void* usrdata ) {
    sprscr_render( lay->memory );
}

static bool sdlscr_initok = false;
static bool sdlscr_doexit = false;

#define SDLSCR_DEFAULT_BGCOL    UINT32_C(0XFF708090)        // SlateGray
static uint32_t sdlscr_bgcol = SDLSCR_DEFAULT_BGCOL;

static SDL_Thread* sdlscr_workerthr = 0;

static uint64_t sdlscr_framecnt = 0;       // the screen thread's loop counter (the top of every iteration)
// The frame counter that programs see (GFX VSYNC, FRAME, GFX("FRAME")): it is increased when a frame has been converted and drawn, right before it is presented. A program that
// waits for it therefore starts its updates of the layers *after* the screen thread has taken the previous ones, and has the whole wait for the vertical blank to finish them: the
// updates can't be cut in two by the conversion of the next frame (tearing between the tiles, the sprites and the text). (Before 2026-11-03 the counter was increased at the top of
// the loop, so the program woke up at the same moment the screen thread began to convert the layers, and a burst of updates could overlap it.)
static uint64_t sdlscr_vblankcnt = 0;
static volatile bool sdlscr_awaitinput = false;     // line input in progress: queue keys, show the cursor
static volatile bool sdlscr_pollinput = false;      // a program is running: queue keys, ESC = break
static volatile bool sdlscr_breakreq = false;
static SDL_mutex* sdlscr_inputmtx = 0;

#define SDLSCR_INPUTQUEUE_SIZE  16

static sdlscr_inputmsg_t*   sdlscr_inputqueue[SDLSCR_INPUTQUEUE_SIZE];

// -- the capture thread (screenshots, video captures) ---------------------------------------------------------
// Owner's design (2026-12-05): the screen thread does no work for a capture: it only counts the presses of the screenshot key and marks the
// time in which it converts the layers. The capture thread runs beside it and copies the layers and their palettes (a snapshot, AVM_LAYERS)
// for the compose thread (avcomp.h), which composes them and hands the picture on (to the AV thread, or to the SCREENSHOT statement):
//   - a video frame when one is due (avcap_video_due(), 30 a second) and the screen converted the layers since the last copy;
//   - a picture for each press of the screenshot key, and one for each SCREENSHOT request (shot_wanted()).
// No locks: while the screen thread converts, it renders the tiles, the text and the sprites into their layers' memories, so it makes
// sdlscr_convseq odd before and even after (two atomic stores); the capture thread copies only between them and copies again when the number
// changed under it (a sequence lock: the writer never waits). What the program writes meanwhile may be torn, as on the screen. The layer
// memories are never freed while the thread runs (it is ended before cleanup_layers()). The snapshots come from a pool that the capture thread
// fills itself the first time it needs one; an empty pool (the composer is behind) drops a video frame (counted) and delays a screenshot.
static uint64_t     sdlscr_convseq = 0;         // atomic: odd while the screen thread converts the layers
static uint64_t     sdlscr_3dseq = 0;           // atomic: odd while the program thread writes the 3D picture (sdlscr_3d_put(), sdlscr_3d_hide())
static unsigned     sdlscr_shotkeys = 0;        // atomic: presses of the screenshot key (the screen thread counts, the capture thread takes)
static SDL_Thread*  sdlcap_thr = 0;
static int          sdlcap_stop = 0;            // atomic
static avpool_t     sdlcap_pool;                // the snapshots (taken from by the capture thread only)

#define SDLCAP_NPIX     ( (size_t) SHOT_WIDTH * (size_t) SHOT_HEIGHT )
#define SDLCAP_SNAPS    3
#define SDLCAP_ALIGN(x) ( ( (x) + 15U ) & ~(size_t) 15U )
#define SDLCAP_SIZE     ( SDLCAP_ALIGN( sizeof(avsnap_t) ) + NLAYERS * SDLCAP_ALIGN( 256U * sizeof(uint32_t) + SDLCAP_NPIX ) + SDLCAP_NPIX * sizeof(uint32_t) )

// what decides which layers make the picture, read once for a copy: the place of the 3D layer, the priorities, the flags (layers on or off)
typedef struct _sdlcap_state_t {
    int     place;
    uint8_t pri[NLAYERS];
    bool    off[NLAYERS + 1];       // (the last one: the 3D layer)
} sdlcap_state_t;

static void sdlcap_read( sdlcap_state_t* st ) {
    memset( st, 0, sizeof(*st) );
    for ( int j=0; j < NLAYERS; ++j ) {
        st->pri[j] = __atomic_load_n( &layers[j].priority, __ATOMIC_ACQUIRE );
        st->off[j] = __atomic_load_n( &layers[j].disabled, __ATOMIC_ACQUIRE );
    }
    st->off[NLAYERS] = __atomic_load_n( &lay3d.disabled, __ATOMIC_ACQUIRE );
    // The place of the 3D picture as lay3d_settle() makes it, but with the flags read here: the screen thread settles it once a frame, so for up to a
    // frame after a program's flip (the new page on, the old one off) lay3d_place still names the old page, and the picture then lay over the new
    // one and hid the part of the HUD inside the 3D region (the owner's movie of 2026-12-06, 05:13: the compass, the coordinates, REC and the axes
    // were missing in 3 % of the frames, the bar below the 3D region was not).
    int place = __atomic_load_n( &lay3d_place, __ATOMIC_ACQUIRE );
    int want = __atomic_load_n( &lay3d_under, __ATOMIC_ACQUIRE );
    if ( want < 0 || ( want < NLAYERS && !st->off[want] ) || place < 0 ) {
        place = want;
    } else if ( place < NLAYERS && st->off[place] ) {
        // neither the layer the picture was put for last nor the one it is placed below is on: the program flipped and began the next frame (the picture
        // is put for the layer that is hidden now) before the screen thread moved the picture to the layer that was switched on; it belongs to that one
        // (the owner's movie of 2026-12-06, 06:18: 8 frames of 9590 still without the HUD inside the 3D region)
        int prev = __atomic_load_n( &lay3d_prev, __ATOMIC_ACQUIRE );
        if ( prev >= 0 && prev < NLAYERS && !st->off[prev] ) {
            place = prev;
        }
    }
    st->place = place;
}

// the layers from the back to the front as layer_order() gives them
static int sdlcap_order( const sdlcap_state_t* st, int* out ) {
    int n = 0;
    for ( int pri=0; pri < NLAYERS; ++pri ) {
        for ( int j=0; j < NLAYERS; ++j ) {
            if ( st->pri[j] == (uint8_t) pri ) {
                if ( j == st->place ) {
                    out[n++] = LAY_3D;
                }
                out[n++] = j;
                break;
            }
        }
    }
    return n;
}

// a change of these changes the picture without a conversion
static uint64_t sdlcap_key( const sdlcap_state_t* st ) {
    uint64_t k = (uint64_t)( st->place + 1 ) & 15U;
    for ( int j=0; j < NLAYERS; ++j ) {
        k = k << 5 | (uint64_t)( st->pri[j] & 15U ) << 1 | ( st->off[j] ? 1U : 0U );
    }
    return k << 1 | ( st->off[NLAYERS] ? 1U : 0U );
}

// copies the layers into m (purpose AVSNAP_*); false when no clean copy could be made in SDLCAP_TRYNS. *pseq: the conversion copied.
// A copy is clean when, from its start to its end, the screen thread did not convert (sdlscr_convseq), no layer was switched on or off or
// moved (sdllay_switches, and the state read at the start is still the state at the end) and the program did not write the 3D picture
// (sdlscr_3dseq). All the flags are read once, before the copy: a program that flips two layers (draws on the hidden one, switches it on and
// the other off, then clears and draws the other) was copied half way before (2026-12-06, the owner's movie of 1987: the HUD was missing
// in some frames, the flag of each layer was read when the copy reached it, so the new page was still off and the old one already off).
#define SDLCAP_TRYNS    ( UINT64_C(20000000) )      // 20 ms (less than a frame of the capture: 33 ms)
static bool sdlcap_copy( avmsg_t* m, int purpose, uint64_t* pseq ) {
    uint8_t* base = (uint8_t*) m->data;
    avsnap_t* sn = (avsnap_t*) m->data;
    uint64_t t0 = avq_now();
    for ( int tries=0; ; ++tries ) {
        if ( tries > 0 ) {
            if ( avq_now() - t0 > SDLCAP_TRYNS ) {
                return false;
            }
            av_stat_add( AVST_RETRY, 1 );
            struct timespec ts = { 0, 300000L };   // 0.3 ms
            nanosleep( &ts, 0 );
        }
        uint64_t s1 = __atomic_load_n( &sdlscr_convseq, __ATOMIC_ACQUIRE );
        uint64_t w1 = __atomic_load_n( &sdllay_switches, __ATOMIC_ACQUIRE );
        uint64_t d1 = __atomic_load_n( &sdlscr_3dseq, __ATOMIC_ACQUIRE );
        if ( ( ( s1 | w1 | d1 ) & 1U ) != 0 ) {
            continue;                               // (one of them is at work)
        }
        sdlcap_state_t st, st2;
        sdlcap_read( &st );
        int ord[NLAYERS + 1];
        int n = sdlcap_order( &st, ord );
        memset( sn, 0, sizeof(*sn) );
        sn->purpose = purpose;
        sn->n = n;
        sn->backdrop = __atomic_load_n( &sdlscr_bgcol, __ATOMIC_ACQUIRE );
        size_t off = SDLCAP_ALIGN( sizeof(avsnap_t) );
        for ( int i=0; i < n; ++i ) {
            const sdllayer_t* l = ord[i] == LAY_3D ? &lay3d : &layers[ord[i]];
            avsnap_layer_t* sl = &sn->lay[i];
            sl->enabled = !st.off[ord[i]];
            if ( !sl->enabled ) {
                continue;
            }
            if ( l->argb != 0 ) {
                if ( off + SDLCAP_NPIX * sizeof(uint32_t) > m->cap ) { sl->enabled = false; continue; }
                memcpy( base + off, l->argb, SDLCAP_NPIX * sizeof(uint32_t) );
                sl->argb = off;
                off += SDLCAP_ALIGN( SDLCAP_NPIX * sizeof(uint32_t) );
            } else {
                if ( l->memory == 0 || off + 256U * sizeof(uint32_t) + SDLCAP_NPIX > m->cap ) { sl->enabled = false; continue; }
                memcpy( base + off, l->palette, 256U * sizeof(uint32_t) );
                sl->pal = off;
                memcpy( base + off + 256U * sizeof(uint32_t), l->memory, SDLCAP_NPIX );
                sl->mem = off + 256U * sizeof(uint32_t);
                off += SDLCAP_ALIGN( 256U * sizeof(uint32_t) + SDLCAP_NPIX );
            }
        }
        m->len = off;
        __atomic_thread_fence( __ATOMIC_ACQUIRE );
        sdlcap_read( &st2 );
        if ( __atomic_load_n( &sdlscr_convseq, __ATOMIC_RELAXED ) == s1 && __atomic_load_n( &sdllay_switches, __ATOMIC_RELAXED ) == w1
             && __atomic_load_n( &sdlscr_3dseq, __ATOMIC_RELAXED ) == d1 && memcmp( &st, &st2, sizeof(st) ) == 0 ) {
            *pseq = s1;
            av_stat_max( AVST_COPYUS, ( avq_now() - t0 ) / 1000U );
            return true;
        }
    }
}

// a snapshot for the compose thread; false when there is no pooled message or no clean copy (nothing posted)
static bool sdlcap_snap( int purpose, uint64_t* pseq ) {
    if ( sdlcap_pool.count == 0 && !avpool_fill( &sdlcap_pool, SDLCAP_SNAPS, SDLCAP_SIZE ) && sdlcap_pool.count == 0 ) {
        return false;
    }
    avmsg_t* m = avpool_get( &sdlcap_pool, AVM_LAYERS );
    if ( m == 0 ) {
        if ( purpose == AVSNAP_VIDEO ) {
            av_stat_add( AVST_SNAPPOOL, 1 );
        }
        return false;
    }
    if ( !sdlcap_copy( m, purpose, pseq ) ) {
        if ( purpose == AVSNAP_VIDEO ) {
            av_stat_add( AVST_COPYFAIL, 1 );
        }
        avmsg_free( m );
        return false;
    }
    if ( purpose == AVSNAP_VIDEO ) {
        av_stat_add( AVST_COPIED, 1 );
    }
    m->t = avq_now();                               // (the time of the copy)
    return avcomp_post( m );
}

static int sdlcap_main( void* arg ) {
    (void) arg;
    unsigned keys = __atomic_load_n( &sdlscr_shotkeys, __ATOMIC_ACQUIRE );
    uint64_t lastseq = UINT64_MAX;                  // (the conversion of the last video frame: none yet)
    uint32_t lastbg = 0;                            // (its backdrop: a new one is drawn by the screen thread without converting a layer)
    uint64_t lastkey = 0;                           // (its layers on and off, their order: sdlcap_key())
    uint64_t lastfc = 0, lastcv = 0;                // (the screen's frames and conversions at the last due frame: the capture log)
    while ( !__atomic_load_n( &sdlcap_stop, __ATOMIC_ACQUIRE ) ) {
        uint64_t seq = 0;
        if ( keys != __atomic_load_n( &sdlscr_shotkeys, __ATOMIC_ACQUIRE ) && sdlcap_snap( AVSNAP_SHOTKEY, &seq ) ) {
            ++keys;                                 // (one picture a press; a failed one is tried again)
        }
        if ( shot_wanted() && !avcomp_shot_busy() ) {
            sdlcap_snap( AVSNAP_SHOT, &seq );
        }
        bool first = false;
        if ( avcap_video_due( &first ) ) {
            uint64_t fc = sdlscr_getframecnt(), cv = __atomic_load_n( &sdlscr_convseq, __ATOMIC_ACQUIRE ) / 2U;
            if ( !first ) {                         // (for the capture log: what the screen did since the last due frame)
                av_stat_add( AVST_SCREEN, fc - lastfc );
                av_stat_add( AVST_CONV, cv - lastcv );
            }
            lastfc = fc; lastcv = cv;
            av_stat_add( AVST_DUE, 1 );
            uint32_t bg = __atomic_load_n( &sdlscr_bgcol, __ATOMIC_ACQUIRE );
            sdlcap_state_t st;
            sdlcap_read( &st );
            uint64_t key = sdlcap_key( &st );
            if ( !( first || __atomic_load_n( &sdlscr_convseq, __ATOMIC_ACQUIRE ) != lastseq || bg != lastbg || key != lastkey ) ) {
                av_stat_add( AVST_SAME, 1 );
            } else {
                if ( sdlcap_snap( AVSNAP_VIDEO, &seq ) ) {
                    lastseq = seq;
                    lastbg = bg;
                    lastkey = key;
                } else {
                    avcap_video_dropped( 1 );       // (the next due frame tries again)
                }
            }
        }
        struct timespec ts = { 0, 2000000L };       // 2 ms
        nanosleep( &ts, 0 );
    }
    return 0;
}

// starts the compose and the capture thread (the screen thread, after the layers were made); false: no captures
static bool sdlcap_start( void ) {
    if ( !avcomp_start() ) {
        return false;
    }
    __atomic_store_n( &sdlcap_stop, 0, __ATOMIC_RELEASE );
    sdlcap_thr = SDL_CreateThread( sdlcap_main, "sdlcap", 0 );
    if ( sdlcap_thr == 0 ) {
        avcomp_stop();
        return false;
    }
    return true;
}

// ends them (the screen thread, before the layers are freed)
static void sdlcap_end( void ) {
    if ( sdlcap_thr != 0 ) {
        __atomic_store_n( &sdlcap_stop, 1, __ATOMIC_RELEASE );
        SDL_WaitThread( sdlcap_thr, 0 );
        sdlcap_thr = 0;
    }
    avcomp_stop();                                  // (every snapshot is back in the pool now)
    if ( sdlcap_pool.count > 0 ) {
        avpool_retire( &sdlcap_pool );
    }
    memset( &sdlcap_pool, 0, sizeof(sdlcap_pool) );
}
static int                  sdlscr_iqr = 0;
static int                  sdlscr_iqw = 0;

void sdlscr_enableinput( bool enable ) {
    sdlscr_awaitinput = enable;
}

sdlscr_inputmsg_t* sdlscr_dequeueinputmsg( void ) {
    SDL_LockMutex( sdlscr_inputmtx );
    if ( sdlscr_iqr == sdlscr_iqw ) {
        SDL_UnlockMutex( sdlscr_inputmtx );
        return 0;
    }
    sdlscr_inputmsg_t* msg = sdlscr_inputqueue[ sdlscr_iqr++ ];
    if ( sdlscr_iqr >= SDLSCR_INPUTQUEUE_SIZE ) {
        sdlscr_iqr = 0;
    }
    SDL_UnlockMutex( sdlscr_inputmtx );
    return msg;
}

static bool sdlscr_enqueueinputmsg( sdlscr_inputmsg_t* msg ) {
    SDL_LockMutex( sdlscr_inputmtx );
    int limit = sdlscr_iqr - 1;
    if ( limit < 0 ) limit += SDLSCR_INPUTQUEUE_SIZE;
    if ( sdlscr_iqw == limit ) {
        SDL_UnlockMutex( sdlscr_inputmtx );
        return false;
    }
    sdlscr_inputqueue[ sdlscr_iqw++ ] = msg;
    if ( sdlscr_iqw >= SDLSCR_INPUTQUEUE_SIZE ) {
        sdlscr_iqw = 0;
    }
    SDL_UnlockMutex( sdlscr_inputmtx );
    return true;
}

static sdlscr_inputmsg_t* sdlscr_createinputmsg( int inputtype ) {
    sdlscr_inputmsg_t* msg = (sdlscr_inputmsg_t*) SDL_malloc( sizeof(sdlscr_inputmsg_t) );
    if ( msg == 0 ) return 0;
    msg->inputtype = inputtype;
    return msg;
}

void sdlscr_deleteinputmsg( sdlscr_inputmsg_t* msg ) {
    SDL_free( msg );
}

static bool sdlscr_enqueuekeypress( SDL_Keycode key, Uint16 mods ) {
    sdlscr_inputmsg_t* msg = sdlscr_createinputmsg( SDLSCR_INPUT_KEYPRESS );
    if ( msg == 0 ) return false;
    msg->symbol = key;
    msg->mods = mods;
    if ( !sdlscr_enqueueinputmsg( msg ) ) {
        sdlscr_deleteinputmsg( msg );
        return false;
    }
    return true;
}

// a mouse event for the full-screen editor (the cell of the 80 x 25 text screen under the pointer; x, y are the pointer in the layer's pixels)
static bool sdlscr_inputpending( void );
static volatile bool sdlscr_wantmouse = false;

// The system clipboard. SDL's clipboard calls belong to the thread of the video system (the screen thread), the editors run in the program
// thread: a request is handed over in atomic words and the screen thread serves it once a frame (no mutex, as for all shared state here).
// 0 = no request, 1 = get (the text comes back in sdlscr_clip_out), 2 = set (the text is in sdlscr_clip_in); the screen thread sets it to 0 when done.
static volatile int sdlscr_clip_req = 0;
static char* volatile sdlscr_clip_in = 0;
static char* volatile sdlscr_clip_out = 0;
static bool sdlscr_lbdown = false;                  // the left button is held (for the editor): SM_REPEAT every SM_REPEAT_MS after SM_REPEAT_DELAY_MS, at the pointer's cell
static Uint32 sdlscr_lbnext = 0;
static int sdlscr_lbx = 0, sdlscr_lby = 0;

static bool sdlscr_enqueuemouse( int mouse, int x, int y, int button, int wheel ) {
    sdlscr_inputmsg_t* msg = sdlscr_createinputmsg( SDLSCR_INPUT_MOUSE );
    if ( msg == 0 ) return false;
    msg->mouse = mouse; msg->button = button; msg->wheel = wheel;
    msg->mx = x < 0 ? 0 : x / 8; msg->my = y < 0 ? 0 : y / 12;
    if ( msg->mx > 79 ) msg->mx = 79;
    if ( msg->my > 24 ) msg->my = 24;
    if ( !sdlscr_enqueueinputmsg( msg ) ) {
        sdlscr_deleteinputmsg( msg );
        return false;
    }
    sdlev_raise( SDLEV_INPUT );
    return true;
}

static bool sdlscr_enqueuetext( const char text[SDL_TEXTINPUTEVENT_TEXT_SIZE] ) {
    sdlscr_inputmsg_t* msg = sdlscr_createinputmsg( SDLSCR_INPUT_TEXT );
    if ( msg == 0 ) return false;
    snprintf( msg->text, SDL_TEXTINPUTEVENT_TEXT_SIZE, "%s", text );
    if ( !sdlscr_enqueueinputmsg( msg ) ) {
        sdlscr_deleteinputmsg( msg );
        return false;
    }
    return true;
}

bool sdlscr_inputwaiting( void ) {
    return sdlscr_awaitinput;
}

uint64_t sdlscr_getframecnt( void ) {
    return sdlscr_vblankcnt;
}

// -- key debugging (--debug-keys) ---------------------------------------------------------------

static volatile bool sdlscr_keydebug = false;

void sdlscr_setkeydebug( bool on ) {
    sdlscr_keydebug = on;
}

// -- frame timing (--debug-frames) -----------------------------------------------------------------

static volatile bool sdlscr_framedebug = false;

void sdlscr_setframedebug( bool on ) {
    sdlscr_framedebug = on;
}

static void sdlscr_modnames( Uint16 mods, char* out, size_t cap ) {
    static const struct { Uint16 bit; const char* name; } names[] = {
        { KMOD_LSHIFT, "LShift" }, { KMOD_RSHIFT, "RShift" }, { KMOD_LCTRL, "LCtrl" }, { KMOD_RCTRL, "RCtrl" }, { KMOD_LALT, "LAlt" }, { KMOD_RALT, "RAlt" },
        { KMOD_LGUI, "LGui" }, { KMOD_RGUI, "RGui" }, { KMOD_NUM, "Num" }, { KMOD_CAPS, "Caps" }, { KMOD_MODE, "Mode" } };
    size_t n = 0;
    out[0] = '\0';
    for ( size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i ) {
        if ( ( mods & names[i].bit ) != 0 && n + 12U < cap ) {
            n += (size_t) snprintf( out + n, cap - n, "%s%s", n ? "+" : "", names[i].name );
        }
    }
}

// one line per event on standard output: what SDL says and the sequence made from it (the same code that feeds GET / INKEY$)
static void sdlscr_debugkeyevent( const SDL_KeyboardEvent* k ) {
    char mods[96], seq[KEYSEQ_MAXLEN], hex[64], esc[64], name[KEYSEQ_NAMELEN];
    sdlscr_modnames( k->keysym.mod, mods, sizeof(mods) );
    size_t n = sdlkeys_sequence( k->keysym.sym, k->keysym.mod, seq );
    printf( "[keys] %8u ms  SDL key %-4s sym=0x%08x \"%s\" scancode=%d mods=0x%04x(%s)%s", (unsigned) k->timestamp, k->type == SDL_KEYDOWN ? "down" : "up",
        (unsigned) k->keysym.sym, SDL_GetKeyName( k->keysym.sym ), (int) k->keysym.scancode, (unsigned) k->keysym.mod, mods, k->repeat ? " repeat" : "" );
    if ( n > 0 && k->type == SDL_KEYDOWN ) {
        int key, km;
        sdlkeys_map( k->keysym.sym, k->keysym.mod, &key, &km );
        keyseq_name( key, km, name );
        keyseq_hex( seq, n, hex, sizeof(hex) );
        keyseq_escape( seq, n, esc, sizeof(esc) );
        printf( "  ->  %s  \"%s\"  = %s", hex, esc, name );
    } else if ( k->type == SDL_KEYDOWN ) {
        printf( "  ->  (no sequence)" );
    }
    printf( "\n" );
    fflush( stdout );
}

static void sdlscr_debugtextevent( const SDL_TextInputEvent* t ) {
    char hex[64], esc[64];
    size_t len = strlen( t->text );
    keyseq_hex( t->text, len, hex, sizeof(hex) );
    keyseq_escape( t->text, len, esc, sizeof(esc) );
    printf( "[keys] %8u ms  SDL text input  %s  \"%s\"  (UTF-8, as the keyboard layout and the shift state make it)\n", (unsigned) t->timestamp, hex, esc );
    fflush( stdout );
}

static volatile bool sdlscr_escbreak = true;         // ESC is the break key (BREAK ON); with BREAK OFF it is an ordinary key

void sdlscr_setescbreak( bool on ) {
    sdlscr_escbreak = on;
}

// the break keys while a program runs: ESC (unless BREAK OFF), Ctrl+C, PAUSE/BREAK (also with Ctrl)
static bool sdlscr_isbreakkey( SDL_KeyCode key ) {
    if ( key == SDLK_PAUSE || key == SDLK_CANCEL ) {
        return true;
    }
    if ( key == SDLK_c && ( SDL_GetModState() & KMOD_CTRL ) != 0 ) {
        return true;
    }
    return key == SDLK_ESCAPE && sdlscr_escbreak;
}

// The window title: the name of the running executable (a program made with BUILD shows its own name), "Engine1999" if it can't be found.
static void sdlscr_settitle( SDL_Window* window ) {
    char path[4096];
    ssize_t len = readlink( "/proc/self/exe", path, sizeof(path) - 1U );
    const char* name = "Engine1999";
    if ( len > 0 ) {
        path[len] = '\0';
        char* slash = strrchr( path, '/' );
        const char* base = slash ? slash + 1 : path;
        const char* deleted = strstr( base, " (deleted)" );     // (an executable that was replaced while it runs)
        if ( deleted ) {
            path[ deleted - path ] = '\0';
        }
        if ( *base != '\0' ) {
            name = base;
        }
    }
    SDL_SetWindowTitle( window, name );
}

// F11 and ALT+RETURN switch the window between the full screen (the desktop's size) and a normal window. The window manager does not do this for
// F11: the application has to. The keys are used up here (a program does not see them; KEY("F11") still works, it reads the keyboard state).
static bool sdlscr_isfullscreenkey( const SDL_KeyboardEvent* k ) {
    return k->keysym.sym == SDLK_F11 || ( k->keysym.sym == SDLK_RETURN && ( k->keysym.mod & KMOD_ALT ) != 0 );
}

static void sdlscr_togglefullscreen( SDL_Window* window ) {
    bool isfull = ( SDL_GetWindowFlags( window ) & SDL_WINDOW_FULLSCREEN_DESKTOP ) != 0;
    if ( isfull ) {
        // to a window: a whole multiple of the 640 x 300 screen that fits into 80 % of the display, centered, resizable (the picture is scaled)
        int scale = 1;
        SDL_Rect usable;
        int disp = SDL_GetWindowDisplayIndex( window );
        if ( disp >= 0 && SDL_GetDisplayUsableBounds( disp, &usable ) == 0 ) {
            int sx = usable.w * 8 / 10 / SDL_SCREENWIDTH, sy = usable.h * 8 / 10 / SDL_SCREENHEIGHT;
            scale = sx < sy ? sx : sy;
            if ( scale < 1 ) {
                scale = 1;
            }
        }
        if ( SDL_SetWindowFullscreen( window, 0 ) != 0 ) {
            print_sdlerror( "leave fullscreen mode" );
            return;
        }
        SDL_SetWindowResizable( window, SDL_TRUE );
        SDL_SetWindowSize( window, SDL_SCREENWIDTH * scale, SDL_SCREENHEIGHT * scale );
        SDL_SetWindowPosition( window, SDL_WINDOWPOS_CENTERED_DISPLAY( disp >= 0 ? disp : 0 ), SDL_WINDOWPOS_CENTERED_DISPLAY( disp >= 0 ? disp : 0 ) );
    } else if ( SDL_SetWindowFullscreen( window, SDL_WINDOW_FULLSCREEN_DESKTOP ) != 0 ) {
        print_sdlerror( "enter fullscreen mode" );
    }
}

static void sdlscr_handlekey( SDL_KeyCode key ) {
    if ( !sdlscr_awaitinput && !sdlscr_pollinput ) return;
    if ( sdlscr_pollinput && sdlscr_isbreakkey( key ) ) {
        sdlscr_breakreq = true;
        sdlev_raise( SDLEV_BREAK );
        return;
    }
    if ( sdlscr_enqueuekeypress( key, (Uint16) SDL_GetModState() ) ) {
        sdlev_raise( SDLEV_INPUT );
    }
}

// text from the keyboard (UTF-8, as the layout makes it) as the printable ISO-8859-15 characters in it; the others are dropped. Returns the length.
static size_t sdlscr_textlatin9( const char* utf8, char* out, size_t cap ) {
    char tmp[ SDL_TEXTINPUTEVENT_TEXT_SIZE ];
    size_t len = strlen( utf8 );
    if ( len >= sizeof(tmp) ) {
        len = sizeof(tmp) - 1U;
    }
    size_t m = keyseq_utf8_to_latin9( utf8, len, tmp ), n = 0;
    for ( size_t i = 0; i < m && n + 1U < cap; ++i ) {
        int c = (unsigned char) tmp[i];
        if ( ( c >= 32 && c < 127 ) || c >= 160 ) {
            out[n++] = (char) c;
        }
    }
    out[n] = '\0';
    return n;
}

// a printable character of the character set (not a control code, not DEL)
#define SDLSCR_PRINTABLE(c)     ( ( (c) >= 32 && (c) < 127 ) || ( (c) >= 160 && (c) <= 255 ) )

static void sdlscr_handletext( const char text[SDL_TEXTINPUTEVENT_TEXT_SIZE] ) {
    if ( !sdlscr_awaitinput && !sdlscr_pollinput ) return;
    char latin[SDL_TEXTINPUTEVENT_TEXT_SIZE];
    if ( sdlscr_textlatin9( text, latin, sizeof(latin) ) == 0 ) return;
    if ( sdlscr_enqueuetext( latin ) ) {
        sdlev_raise( SDLEV_INPUT );
    }
}

// the index of the display that holds the mouse pointer (0 if it can't be found or SDL_VIDEO_FULLSCREEN_DISPLAY is set)
static int sdlscr_pointerdisplay( void ) {
    if ( getenv( "SDL_VIDEO_FULLSCREEN_DISPLAY" ) != 0 || getenv( "SDL_VIDEO_FULLSCREEN_HEAD" ) != 0 ) {
        return 0;
    }
    int n = SDL_GetNumVideoDisplays();
    if ( n < 2 ) {
        return 0;
    }
    int mx = 0, my = 0;
    SDL_GetGlobalMouseState( &mx, &my );
    for ( int i = 0; i < n; ++i ) {
        SDL_Rect r;
        if ( SDL_GetDisplayBounds( i, &r ) == 0 && mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h ) {
            return i;
        }
    }
    return 0;
}

// bring the window to the front: the window manager may have opened it behind other windows or not given it the focus
static void sdlscr_tryraise( SDL_Window* window ) {
    if ( ( SDL_GetWindowFlags( window ) & SDL_WINDOW_INPUT_FOCUS ) == 0 ) {
        SDL_ShowWindow( window );
        SDL_RaiseWindow( window );
    }
}

static int sdlscr_dbgdelay;              // E1999_SCREENDELAY (milliseconds, a test aid), E1999_NOSNAP
static bool sdlscr_dbgnosnap;
static bool sdlscr_keepsbackbuffer;    // the renderer keeps its back buffer between frames (the software renderer): unchanged frames need no drawing

static int sdlscr_worker( void* arg ) {

    sdlscr_initok = false;
    sdlscr_doexit = false;

    sdlscr_inputmtx = SDL_CreateMutex();
    if ( sdlscr_inputmtx == 0 ) {
        print_sdlerror( "create input mutex" );
        goto ERR1;
    }

    // the window opens on the display where the pointer is (the user started the program from a window on that display, as a rule);
    // SDL_VIDEO_FULLSCREEN_DISPLAY, if set, decides instead
    int startdisp = sdlscr_pointerdisplay();
    SDL_SetHint( SDL_HINT_FORCE_RAISEWINDOW, "1" );     // ask the window manager to activate the window, not only to raise it
    SDL_Window* window = SDL_CreateWindow(
        "",
        SDL_WINDOWPOS_CENTERED_DISPLAY( startdisp ),
        SDL_WINDOWPOS_CENTERED_DISPLAY( startdisp ),
        0,
        0,
        SDL_WINDOW_FULLSCREEN_DESKTOP
    );
    if ( window == 0 ) {
        print_sdlerror( "create window" );
        goto ERR2;
    }

    sdlscr_settitle( window );

    SDL_Renderer* renderer = SDL_CreateRenderer(
        window,
        -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if ( renderer == 0 ) {
        // no accelerated renderer (the "dummy" video driver, no GPU): draw in software on the window's surface
        renderer = SDL_CreateRenderer( window, -1, SDL_RENDERER_SOFTWARE );
    }
    if ( renderer == 0 ) {
        SDL_Surface* ws = SDL_GetWindowSurface( window );
        if ( ws != 0 ) renderer = SDL_CreateSoftwareRenderer( ws );
    }
    if ( renderer == 0 ) {
        print_sdlerror( "create renderer" );
        goto ERR3;
    }

    {
        SDL_RendererInfo info;
        sdlscr_keepsbackbuffer = SDL_GetRendererInfo( renderer, &info ) == 0 && info.name != 0 && strcmp( info.name, "software" ) == 0;
    }
    { const char* e = getenv( "E1999_SCREENDELAY" ); sdlscr_dbgdelay = e != 0 ? atoi( e ) : 0; sdlscr_dbgnosnap = getenv( "E1999_NOSNAP" ) != 0; }
    SDL_SetHint( SDL_HINT_RENDER_SCALE_QUALITY, "linear" );
    int rv = SDL_RenderSetLogicalSize(
        renderer,
        SDL_SCREENWIDTH,
        SDL_SCREENHEIGHT
    );
    if ( rv < 0 ) {
        print_sdlerror( "set logical size" );
        goto ERR4;
    }

    glload_probe();                     // is OpenGL 2 there? (the screen thread owns SDL's video: M3D HARDWARE asks glload_state() later)

    if ( !init_layers( renderer ) ) {
        fprintf( stderr, "failed to initialize layers\n" );
        goto ERR4;
    }

    sdllay_setcall( &layers[LAY_TIL], render_tiles, 0 );
    sdllay_setcall( &layers[LAY_TXT], render_text, 0 );
    sdllay_setcall( &layers[LAY_SPR], render_sprites, 0 );

    txtscr_init();
    tilescr_init();
    sprscr_init();
    mouse_init();
    sdljoy_init();                          // the game controllers (events of plugged in pads arrive in the loop below)
    SDL_ShowCursor( SDL_DISABLE );          // the pointer is the engine's own (cursors.h, mouse.h): shown for a while after the mouse did something

    // sdllay_disable( &layers[LAY_BG]  );
    // sdllay_disable( &layers[LAY_TIL] );
    // sdllay_disable( &layers[LAY_TXT] );
    // sdllay_disable( &layers[LAY_GFX] );
    // sdllay_disable( &layers[LAY_SPR] );

    // confirm init ok
    sdlscr_initok = true;
    if ( sdlcap_start() ) {                                // (the capture and the compose thread: screenshots and video captures)
        avcap_set_video_source( SHOT_WIDTH, SHOT_HEIGHT );
    }
    sdlev_raise( SDLEV_SCREENWORKERINITDONE );

    // 1/60 s; lts/lastTick: due time of the current frame
    const uint64_t FRAME_NSEC = UINT64_C(16666667);
    struct timespec lts;
    uint64_t lastTick = sdlutil_getnsec( &lts );

    bool oldwantinput = false;
    uint64_t prevf0 = 0;                // --debug-frames: the start of the previous frame

    // main loop
    for (;;) {
        if ( sdlscr_doexit ) {
            break;
        }

        bool lockstep = fixclock_on() && fixclock_sync( sdlscr_inputwaiting );      // (--fixedstep: the program has finished its work for this tick, fixclock.h)

        ++sdlscr_framecnt;
        if ( sdlscr_framecnt <= 180 && sdlscr_framecnt % 10 == 1 ) {         // up to 3 seconds: ask again every 10 frames until the window has the focus
            sdlscr_tryraise( window );
        }

        // --debug-frames: the times of this frame (nanoseconds from the monotonic clock; printed as microseconds)
        struct timespec fts;
        uint64_t tf0 = sdlscr_framedebug ? sdlutil_getnsec( &fts ) : 0;
        int fmouse = 0;                 // mouse events polled in this frame
        Uint32 foldest = 0;             // the SDL timestamp (ms) of the oldest of them

        bool wantinput = sdlscr_awaitinput || sdlscr_pollinput;
        if ( wantinput != oldwantinput ) {
            if ( wantinput ) {
                SDL_StartTextInput();
            } else {
                SDL_StopTextInput();
            }
            oldwantinput = wantinput;
        }

        if ( sdlscr_awaitinput && ( txtscr_enablecursor( true ) || txtscr_blinkcursor() ) ) {
            sdllay_set_modified( &layers[LAY_TXT] );
        } else if ( !sdlscr_awaitinput && txtscr_enablecursor( false ) ) {
            sdllay_set_modified( &layers[LAY_TXT] );
        }

        if ( sdllay_enabled( &layers[LAY_SPR] ) ) {
            sprscr_periodicals();
            if ( sprscr_changed() ) {
                sdllay_set_modified( &layers[LAY_SPR] );
            }
        }

        // process messages
        int dragx = 0, dragy = 0;
        bool dragged = false;
        bool shotkey = false;
        SDL_Event ev;
        while ( SDL_PollEvent( &ev ) ) {
            Uint32 ty = ev.type;
            sdlscript_record( &ev );                // (--record: nothing unless recording)
            switch ( ty ) {
                case SDL_QUIT:
                    sdlscr_doexit = true;
                    break;
                case SDL_KEYDOWN:
                    if ( sdlscr_keydebug ) {
                        sdlscr_debugkeyevent( &ev.key );
                    }
                    if ( sdlscr_isfullscreenkey( &ev.key ) ) {
                        if ( !ev.key.repeat ) {
                            sdlscr_togglefullscreen( window );
                        }
                        break;
                    }
                    if ( ev.key.keysym.sym == SDLK_PRINTSCREEN ||        // the screenshot keys (not keys of the program): Print, and Ctrl+Shift+P for window managers that take Print
                         ( ev.key.keysym.sym == SDLK_p && ( ev.key.keysym.mod & KMOD_CTRL ) != 0 && ( ev.key.keysym.mod & KMOD_SHIFT ) != 0 ) ) {
                        if ( !ev.key.repeat ) {
                            shotkey = true;
                        }
                        break;
                    }
                    if ( sdlscr_capturekey( &ev.key ) ) {
                        break;
                    }
                    if ( sdlscr_pollinput && !ev.key.repeat ) {         // (a running program: the key events of ON KEY and KEY$("EVENT"))
                        int kid = sdlkeys_keyid( ev.key.keysym.sym );
                        if ( kid > 0 ) {
                            keystate_event_push( kid, true );
                        }
                    }
                    sdlscr_handlekey( ev.key.keysym.sym );
                    break;
                case SDL_KEYUP:
                    if ( sdlscr_keydebug ) {
                        sdlscr_debugkeyevent( &ev.key );
                    }
                    if ( sdlscr_pollinput ) {
                        int kid = sdlkeys_keyid( ev.key.keysym.sym );
                        if ( kid > 0 ) {
                            keystate_event_push( kid, false );
                        }
                    }
                    break;
                case SDL_MOUSEMOTION:
                    if ( fmouse++ == 0 ) foldest = ev.motion.timestamp;
                    mouse_event_motion( ev.motion.x, ev.motion.y );
                    if ( sdlscr_lbdown ) {
                        sdlscr_lbx = ev.motion.x; sdlscr_lby = ev.motion.y;
                    }
                    if ( sdlscr_wantmouse && ( ev.motion.state & SDL_BUTTON_LMASK ) != 0 ) {
                        dragx = ev.motion.x; dragy = ev.motion.y; dragged = true;      // (one event per frame: see below)
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP: {
                    // (the position is that of the renderer's logical size, the sprite layer's: 640 x 300)
                    if ( fmouse++ == 0 ) foldest = ev.button.timestamp;
                    mouse_event_motion( ev.button.x, ev.button.y );
                    int b = ev.button.button == SDL_BUTTON_LEFT ? MOUSE_LEFT : ev.button.button == SDL_BUTTON_RIGHT ? MOUSE_RIGHT :
                        ev.button.button == SDL_BUTTON_MIDDLE ? MOUSE_MIDDLE : 0;
                    mouse_event_button( b, ty == SDL_MOUSEBUTTONDOWN );
                    if ( sdlscr_wantmouse && ev.button.button == SDL_BUTTON_LEFT ) {
                        sdlscr_enqueuemouse( ty == SDL_MOUSEBUTTONDOWN ? SM_PRESS : SM_RELEASE, ev.button.x, ev.button.y, 1, 0 );
                        dragged = false;
                        sdlscr_lbdown = ty == SDL_MOUSEBUTTONDOWN;
                        sdlscr_lbx = ev.button.x; sdlscr_lby = ev.button.y;
                        sdlscr_lbnext = SDL_GetTicks() + SM_REPEAT_DELAY_MS;
                    }
                    break;
                }
                case SDL_MOUSEWHEEL:
                    if ( fmouse++ == 0 ) foldest = ev.wheel.timestamp;
                    mouse_event_wheel( ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev.wheel.y : ev.wheel.y );
                    if ( sdlscr_wantmouse && ev.wheel.y != 0 ) {
                        int wy = ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev.wheel.y : ev.wheel.y;
                        int steps = wy < 0 ? -wy : wy;
                        for ( int i = 0; i < steps && i < 4; ++i ) {
                            sdlscr_enqueuemouse( SM_WHEEL, 0, 0, 0, wy > 0 ? 1 : -1 );     // (the wheel is not tied to a place)
                        }
                    }
                    break;
                case SDL_TEXTINPUT:
                    if ( sdlscr_keydebug ) {
                        sdlscr_debugtextevent( &ev.text );
                    }
                    sdlscr_handletext( ev.text.text );
                    break;
                default:
                    sdljoy_handle_event( &ev );     // the game controllers (joy.h)
                    break;
            }
        }

        if ( sdlscr_lbdown && !sdlscr_wantmouse ) {
            sdlscr_lbdown = false;
        }
        if ( sdlscr_lbdown && (Sint32)( SDL_GetTicks() - sdlscr_lbnext ) >= 0 ) {
            if ( !sdlscr_inputpending() ) {         // (an editor that is behind gets no pile of repeats)
                sdlscr_enqueuemouse( SM_REPEAT, sdlscr_lbx, sdlscr_lby, 1, 0 );
            }
            sdlscr_lbnext = SDL_GetTicks() + SM_REPEAT_MS;
        }
        if ( dragged && sdlscr_wantmouse ) {
            sdlscr_enqueuemouse( SM_DRAG, dragx, dragy, 1, 0 );        // (the last position of the frame)
        }

        {
            int rq = __atomic_load_n( &sdlscr_clip_req, __ATOMIC_ACQUIRE );
            if ( rq == 1 ) {
                char* t = SDL_HasClipboardText() ? SDL_GetClipboardText() : 0;
                char* copy = t != 0 && t[0] != '\0' ? strdup( t ) : 0;
                if ( t != 0 ) {
                    SDL_free( t );
                }
                __atomic_store_n( &sdlscr_clip_out, copy, __ATOMIC_RELEASE );
                __atomic_store_n( &sdlscr_clip_req, 0, __ATOMIC_RELEASE );
            } else if ( rq == 2 ) {
                char* t = __atomic_exchange_n( &sdlscr_clip_in, (char*) 0, __ATOMIC_ACQ_REL );
                if ( t != 0 ) {
                    SDL_SetClipboardText( t );
                    free( t );
                }
                __atomic_store_n( &sdlscr_clip_req, 0, __ATOMIC_RELEASE );
            }
        }

        // the mouse pointer: the events of this frame are applied now, so that the pointer is drawn where the mouse is as of this frame's poll
        // (the events and requests are taken, the pointer is shown or hidden: the only place that changes it)
        struct timespec tfs;
        uint64_t tf1 = sdlscr_framedebug ? sdlutil_getnsec( &tfs ) : 0;     // after the events were polled
        {
            struct timespec mts;
            uint64_t mnow = sdlutil_getnsec( &mts ) / UINT64_C(1000000);
            mouse_tick( mnow );
            int wx = 0, wy = 0;
            if ( mouse_warp_wanted( &wx, &wy ) ) {
                int px = 0, py = 0;
                SDL_RenderLogicalToWindow( renderer, (float) wx, (float) wy, &px, &py );
                SDL_WarpMouseInWindow( window, px, py );
            }
            if ( sdllay_enabled( &layers[LAY_SPR] ) && sprscr_changed() ) {
                sdllay_set_modified( &layers[LAY_SPR] );
            }
        }
        uint64_t tf2 = sdlscr_framedebug ? sdlutil_getnsec( &tfs ) : 0;     // after the pointer was moved
        bool fredraw = false;

        // The layer textures are converted only when a layer changed (they keep their contents), but the scene is drawn into the back buffer
        // EVERY frame and then presented: after SDL_RenderPresent() the content of the back buffer is undefined (SDL documentation). On
        // a display that really flips between two buffers (most GPU drivers, compositors, Wayland), presenting a back buffer that was not drawn
        // shows the picture of two frames ago: an unchanged screen then alternated between the old and the new picture at the frame rate
        // (flickering cursor, line highlight, shifted sections: the owner's report of 2026-11-03). The software renderer keeps its buffer, so
        // it may skip the drawing of unchanged frames (this saves a lot of time there).
        // Which layers are on is read ONCE for the whole frame (the program thread switches layers while it flips between two of them): a layer that is switched on
        // between the conversion and the drawing would be drawn with the texture of two frames ago (it was not converted as long as it was off), the other view of a
        // double buffered picture, now and then, at the beat between the program's and the screen's frame rate.
        sdllay_snapshot( &layers[0], NLAYERS ); sdllay_snapshot( &lay3d, 1 ); lay3d_settle();
        bool changed = sdllay_needsredraw( &layers[0], NLAYERS ) || sdllay_needsredraw( &lay3d, 1 );
        if ( changed ) {
            // (odd while the layers are converted: the capture thread copies them only between conversions; see "the capture thread")
            __atomic_store_n( &sdlscr_convseq, __atomic_load_n( &sdlscr_convseq, __ATOMIC_RELAXED ) + 1U, __ATOMIC_RELAXED );
            __atomic_thread_fence( __ATOMIC_RELEASE );
            bool convok = sdllay_to_texture_many( &layers[0], NLAYERS ) && sdllay_to_texture( &lay3d );
            __atomic_store_n( &sdlscr_convseq, __atomic_load_n( &sdlscr_convseq, __ATOMIC_RELAXED ) + 1U, __ATOMIC_RELEASE );
            if ( !convok ) {
                break;
            }
        }
        if ( sdlscr_dbgdelay > 0 ) {            // (a test of the snapshot above: E1999_SCREENDELAY=ms waits here, between the conversion and the drawing, E1999_NOSNAP=1 reads the flags again after it, as the screen did before)
            SDL_Delay( (Uint32) sdlscr_dbgdelay );
            if ( sdlscr_dbgnosnap ) { sdllay_snapshot( &layers[0], NLAYERS ); sdllay_snapshot( &lay3d, 1 ); }
        }
        if ( shotkey ) {                        // (the capture thread makes the picture)
            __atomic_add_fetch( &sdlscr_shotkeys, 1U, __ATOMIC_RELEASE );
        }
        if ( changed || !sdlscr_keepsbackbuffer ) {
            uint32_t c = sdlscr_bgcol;
            uint8_t a = (uint8_t)( c >> UINT8_C(24) );
            uint8_t r = (uint8_t)( c >> UINT8_C(16) );
            uint8_t g = (uint8_t)( c >> UINT8_C( 8) );
            uint8_t b = (uint8_t)( c                );
            SDL_SetRenderDrawColor( renderer, r, g, b, a );
            SDL_RenderClear( renderer );
            draw_layers( renderer );
            fredraw = changed;
        }
        uint64_t tf3 = sdlscr_framedebug ? sdlutil_getnsec( &tfs ) : 0;     // after the layers were drawn (the GPU may still be working)

        if ( fixclock_on() ) {
            fixclock_tick();                    // (before the frame count: a program that sees the new frame sees the new time)
        }
        __atomic_store_n( &sdlscr_vblankcnt, sdlscr_vblankcnt + 1U, __ATOMIC_RELEASE );     // (after the layers were converted and drawn: see the comment at the declaration)
        sdlev_raise( SDLEV_VBLANK );
        SDL_RenderPresent( renderer );
        uint64_t tf4 = sdlscr_framedebug ? sdlutil_getnsec( &tfs ) : 0;     // after the present (it waits for the vertical blank)

        // pace the frames: each one is due exactly one period after the previous one's due time
        // (not after the time it was actually finished, so jitter and the work done in a frame don't
        // accumulate into a lower or irregular rate); sleeping covers the display's own rate if it is faster
        lastTick += FRAME_NSEC;
        sdlutil_projecttime( FRAME_NSEC, &lts, &lts );
        struct timespec ts;
        uint64_t now = sdlutil_getnsec( &ts );
        if ( lockstep ) {
            lastTick = now; lts = ts;           // (the frames of a fixed step run as fast as the program lets them: no pacing)
        } else if ( now < lastTick ) {
            sdlutil_nanosleep( 0, &lts );
        } else if ( now - lastTick > FRAME_NSEC ) {
            // more than a frame late (slow machine, suspended, clock set): don't try to catch up
            lastTick = now; lts = ts;
        }
        if ( sdlscr_framedebug && fmouse > 0 ) {
            // one line for every frame in which the mouse did something; all times in microseconds
            uint64_t tf5 = sdlutil_getnsec( &tfs );
            unsigned age = (unsigned)( SDL_GetTicks() - foldest );      // (SDL's time stamps have a resolution of 1 ms: this one is a multiple of 1000 us)
            printf( "[frames] #%-6u mouse events %3d | period %6llu | poll at +%5llu | pointer moved %4llu | redraw %5llu%s | present %6llu | sleep %6llu | oldest event %5u (SDL ms) -> on screen after about %llu\n",
                (unsigned) sdlscr_framecnt, fmouse,
                (unsigned long long)( prevf0 ? ( tf0 - prevf0 ) / 1000U : 0U ), (unsigned long long)( ( tf1 - tf0 ) / 1000U ),
                (unsigned long long)( ( tf2 - tf1 ) / 1000U ), (unsigned long long)( ( tf3 - tf2 ) / 1000U ), fredraw ? "" : " (none)",
                (unsigned long long)( ( tf4 - tf3 ) / 1000U ), (unsigned long long)( ( tf5 - tf4 ) / 1000U ),
                age * 1000U, (unsigned long long)( age * 1000U + ( tf4 - tf1 ) / 1000U ) );
            fflush( stdout );
        }
        if ( sdlscr_framedebug ) {
            prevf0 = tf0;
        }
    }

    if ( oldwantinput ) {
        SDL_StopTextInput();
    }

    // cleanup
    sdlscr_initok = false;
    avcap_video_end();                          // (no more frames: a video capture or movie ends here)
    avcap_set_video_source( 0, 0 );
    sdlcap_end();                               // (before the layers are freed)
    sdljoy_shutdown();

/* ERR5: */ cleanup_layers();
ERR4:   SDL_DestroyRenderer( renderer );
ERR3:   SDL_DestroyWindow( window );
ERR2:   SDL_DestroyMutex( sdlscr_inputmtx ); sdlscr_inputmtx = 0;
ERR1:   sdlev_raise( SDLEV_SCREENWORKERINITDONE | SDLEV_SCREENWORKERFINISHED );
        return 0;
}

bool sdlscr_init( void ) {

    // create worker thread
    sdlscr_workerthr = SDL_CreateThread(
        sdlscr_worker,
        "sdlscr_worker",
        0
    );
    if ( sdlscr_workerthr == 0 ) {
        print_sdlerror( "sdlscr_init" );
        return false;
    }

    // wait for handshake (init completion)
    sdlev_wait( SDLEV_SCREENWORKERINITDONE );
    if ( !sdlscr_initok ) {
        // wait for thread to terminate and reap the thread status
        int rv = 0;
        SDL_WaitThread( sdlscr_workerthr, &rv );
        sdlscr_workerthr = 0;
        return false;
    }

    return true;
}

void sdlscr_cleanup( void ) {

    if ( sdlscr_workerthr == 0 ) {
        // thread already cleaned up or not running
        return;
    }

    // wait for handshake (thread termination)
    if ( sdlscr_initok ) {
        // thread did not reach its cleanup code yet: set termination flag and wait for signal
        sdlscr_doexit = true;
        sdlev_wait( SDLEV_SCREENWORKERFINISHED );
    }

    // wait for thread to terminate and reap the thread status
    int rv = 0;
    SDL_WaitThread( sdlscr_workerthr, &rv ); sdlscr_workerthr = 0;
}

void sdlscr_printf( int y, int x, int bg, int fg, const char* fmt, ... ) {
      static char buf[2048U];
      va_list ap;
      va_start( ap, fmt );
      vsnprintf( buf, 2048U, fmt, ap );
      va_end( ap );
      txtscr_print( y, x, bg, fg, buf );
      sdllay_set_modified( &layers[LAY_TXT] );
}

void sdlscr_puts( const char* text ) {
    txtscr_print( -1, -1, -1, -1, text );
    sdllay_set_modified( &layers[LAY_TXT] );
}

// text with ANSI escape sequences (SGR colors only, see ansi.h). No locking, like the other text screen functions: the
// screen thread may render while this writes, and the text screen tolerates that; rendering must never block.
// one decoder per text screen: the default colors and the colors set by a sequence belong to the screen
static ansi_t sdlscr_ansi[TXTSCR_NSCREENS];
static bool   sdlscr_ansiok[TXTSCR_NSCREENS];

static void sdlscr_ansi_emit( void* usrdata, int bg, int fg, const char* text, size_t len ) {
    txtscr_print_n( -1, -1, bg, fg, text, len );
    sdllay_set_modified( &layers[LAY_TXT] );
}

void sdlscr_ansi_puts( const char* text ) {
    sdlscr_ansi_write( text, strlen( text ) );
}

void sdlscr_ansi_write( const char* text, size_t len ) {
    int n = txtscr_selected();
    if ( !sdlscr_ansiok[n] ) {
        int bg = TXTSCR_BGCOL, fg = TXTSCR_FGCOL;
        txtscr_getcolors( &bg, &fg );
        ansi_init( &sdlscr_ansi[n], fg, bg );
        sdlscr_ansiok[n] = true;
    }
    ansi_feed_n( &sdlscr_ansi[n], text, len, sdlscr_ansi_emit, 0 );
}

void sdlscr_ansi_printf( const char* fmt, ... ) {
    char buf[1024U];
    va_list ap;
    va_start( ap, fmt );
    int n = vsnprintf( buf, sizeof(buf), fmt, ap );
    va_end( ap );
    if ( n < 0 ) {
        return;
    }
    if ( (size_t) n < sizeof(buf) ) {
        sdlscr_ansi_puts( buf );
        return;
    }
    // longer than the buffer: format again into a heap buffer instead of truncating
    char* big = (char*) malloc( (size_t) n + 1U );
    if ( big == 0 ) {
        sdlscr_ansi_puts( buf );        // truncated, but better than nothing
        return;
    }
    va_start( ap, fmt );
    vsnprintf( big, (size_t) n + 1U, fmt, ap );
    va_end( ap );
    sdlscr_ansi_puts( big );
    free( big );
}

// -- keyboard access for running programs ---------------------------------------------

// Keys that are not one byte arrive as ANSI escape sequences (keyseq.h): the host hands out one byte per call, the rest of the sequence waits here.
static char sdlscr_pend[ KEYSEQ_MAXLEN > SDL_TEXTINPUTEVENT_TEXT_SIZE ? KEYSEQ_MAXLEN : SDL_TEXTINPUTEVENT_TEXT_SIZE ];
static size_t sdlscr_pendpos = 0, sdlscr_pendlen = 0;

static void sdlscr_flushinput( void ) {
    sdlscr_pendpos = sdlscr_pendlen = 0;
    sdlscr_inputmsg_t* msg;
    while ( ( msg = sdlscr_dequeueinputmsg() ) != 0 ) {
        sdlscr_deleteinputmsg( msg );
    }
}

void sdlscr_pollkeys( bool enable ) {
    sdlscr_escbreak = true;                 // (a run starts, and ends, with BREAK ON)
    if ( enable ) {
        sdlscr_flushinput();
        sdlscr_breakreq = false;
        sdlev_clear( SDLEV_BREAK );
    }
    sdlscr_pollinput = enable;
    if ( !enable ) {
        sdlscr_flushinput();
    }
}

// the bytes a message stands for (0 = it isn't a key we deliver): RETURN 13, BACKSPACE 8, TAB 9, the escape sequence of a cursor / function key
// with its modifiers, the characters of ISO-8859-15
static size_t sdlscr_msgbytes( const sdlscr_inputmsg_t* msg, char* out ) {
    if ( msg->inputtype == SDLSCR_INPUT_KEYPRESS ) {
        switch ( msg->symbol ) {
            case SDLK_RETURN:       out[0] = 13; return 1U;
            case SDLK_BACKSPACE:    out[0] = 8;  return 1U;
            case SDLK_ESCAPE:       out[0] = 27; return 1U;     // (only reaches here after BREAK OFF)
            case SDLK_TAB:
                if ( ( msg->mods & KMOD_SHIFT ) == 0 ) {
                    out[0] = 9;
                    return 1U;
                }
                break;                  // Shift+Tab is a sequence (BackTab)
            default:                break;
        }
        if ( ( msg->mods & KMOD_CTRL ) != 0 && ( msg->mods & KMOD_ALT ) == 0 && msg->symbol >= 'a' && msg->symbol <= 'z' ) {
            out[0] = (char)( msg->symbol - 'a' + 1 );       // Ctrl + a letter is the control code (Ctrl+C only gets here when it is not the break key: in the editors' mode)
            return 1U;
        }
        return sdlkeys_sequence( msg->symbol, msg->mods, out );
    }
    if ( msg->inputtype == SDLSCR_INPUT_TEXT ) {
        size_t n = 0;
        for ( const char* p = msg->text; *p != '\0' && n < sizeof(sdlscr_pend); ++p ) {
            int chr = *p & 255;
            if ( SDLSCR_PRINTABLE( chr ) ) {
                out[n++] = (char) chr;
            }
        }
        return n;
    }
    return 0;
}

int sdlscr_pollkey( void ) {
    if ( sdlscr_pendpos < sdlscr_pendlen ) {
        return (unsigned char) sdlscr_pend[ sdlscr_pendpos++ ];
    }
    sdlscr_inputmsg_t* msg;
    while ( ( msg = sdlscr_dequeueinputmsg() ) != 0 ) {
        size_t n = sdlscr_msgbytes( msg, sdlscr_pend );
        sdlscr_deleteinputmsg( msg );
        if ( n > 0 ) {
            sdlscr_pendlen = n;
            sdlscr_pendpos = 1U;
            return (unsigned char) sdlscr_pend[0];
        }
    }
    return 0;
}

bool sdlscr_breakrequested( void ) {
    return sdlscr_breakreq || sdlscr_term();
}

int sdlscr_getkey( void ) {
    bool oldpoll = sdlscr_pollinput;
    sdlscr_pollinput = true;
    int key = 0;
    for (;;) {
        key = sdlscr_pollkey();
        if ( key ) {
            break;
        }
        int ev = sdlev_wait( SDLEV_INPUT | SDLEV_BREAK | SDLEV_SCREENWORKERFINISHED | SDLEV_VBLANK );
        if ( ( ev & ( SDLEV_BREAK | SDLEV_SCREENWORKERFINISHED ) ) || sdlscr_breakrequested() ) {
            key = -1;
            break;
        }
    }
    sdlscr_pollinput = oldpoll;
    return key;
}

void sdlscr_setbreak( void ) {
    sdlscr_breakreq = true;
    sdlev_raise( SDLEV_BREAK );
}

// the mouse (mouse.h): requests of the program, values of the screen thread
void sdlscr_mouse_show( void )                  { mouse_request_show(); }
void sdlscr_mouse_hide( void )                  { mouse_request_hide(); }
void sdlscr_mouse_pos( int x, int y )           { mouse_request_pos( x, y ); }
void sdlscr_mouse_shape( int shape )            { mouse_request_shape( shape ); }
void sdlscr_mouse_timeout( int ms )             { mouse_request_timeout( ms ); }
int  sdlscr_mouse_get( int what )               { return mouse_get( what ); }

void sdlscr_cursor_show( bool on ) {
    cursors_show( on );
}

void sdlscr_cursor_move( int x, int y ) {
    cursors_move( x, y );
}

bool sdlscr_cursor_shape( int shape ) {
    return cursors_set( shape );
}

int sdlscr_cursor_getshape( void ) {
    return cursors_shape();
}

bool sdlscr_cursor_image( int image, uint8_t out[SPRITE_WIDTH * SPRITE_HEIGHT] ) {
    return sprscr_sys_readmap( image, out );
}

// KEY("name"): the state of the key right now, from SDL's keyboard state (which the event loop of the screen thread keeps; no lock: a read that
// races an update sees the old or the new state). A key that types a character is found by that character, whatever the keyboard layout is.
bool sdlscr_keydown( int keyid ) {
    int n = 0;
    const Uint8* st = SDL_GetKeyboardState( &n );
    if ( st == 0 ) {
        return false;
    }
    #define SDLSCR_DOWN(sc) ( (int)(sc) > 0 && (int)(sc) < n && st[ (int)(sc) ] != 0 )
    if ( keyid == KEYID_ANY ) {
        for ( int i = 1; i < n; ++i ) {
            if ( st[i] != 0 ) {
                return true;
            }
        }
        return false;
    }
    if ( keyid >= 32 && keyid < 127 ) {
        return SDLSCR_DOWN( SDL_GetScancodeFromKey( (SDL_Keycode) keyid ) );
    }
    if ( keyid >= KEYID_KP0 && keyid <= KEYID_KP0 + 9 ) {
        static const int kp[10] = { SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_4,
            SDL_SCANCODE_KP_5, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_9 };
        return SDLSCR_DOWN( kp[ keyid - KEYID_KP0 ] );
    }
    int ks = keystate_ks( keyid );
    if ( ks != KS_NONE ) {
        static const struct { int ks, sc; } map[] = {
            { KS_UP, SDL_SCANCODE_UP }, { KS_DOWN, SDL_SCANCODE_DOWN }, { KS_LEFT, SDL_SCANCODE_LEFT }, { KS_RIGHT, SDL_SCANCODE_RIGHT },
            { KS_HOME, SDL_SCANCODE_HOME }, { KS_END, SDL_SCANCODE_END }, { KS_INSERT, SDL_SCANCODE_INSERT }, { KS_DELETE, SDL_SCANCODE_DELETE },
            { KS_PGUP, SDL_SCANCODE_PAGEUP }, { KS_PGDN, SDL_SCANCODE_PAGEDOWN },
            { KS_F1, SDL_SCANCODE_F1 }, { KS_F2, SDL_SCANCODE_F2 }, { KS_F3, SDL_SCANCODE_F3 }, { KS_F4, SDL_SCANCODE_F4 },
            { KS_F5, SDL_SCANCODE_F5 }, { KS_F6, SDL_SCANCODE_F6 }, { KS_F7, SDL_SCANCODE_F7 }, { KS_F8, SDL_SCANCODE_F8 },
            { KS_F9, SDL_SCANCODE_F9 }, { KS_F10, SDL_SCANCODE_F10 }, { KS_F11, SDL_SCANCODE_F11 }, { KS_F12, SDL_SCANCODE_F12 }
        };
        for ( size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i ) {
            if ( map[i].ks == ks ) {
                return SDLSCR_DOWN( map[i].sc );
            }
        }
        return false;
    }
    switch ( keyid ) {
        case KEYID_ESC:         return SDLSCR_DOWN( SDL_SCANCODE_ESCAPE );
        case KEYID_RETURN:      return SDLSCR_DOWN( SDL_SCANCODE_RETURN ) || SDLSCR_DOWN( SDL_SCANCODE_KP_ENTER );
        case KEYID_TAB:         return SDLSCR_DOWN( SDL_SCANCODE_TAB );
        case KEYID_BACKSPACE:   return SDLSCR_DOWN( SDL_SCANCODE_BACKSPACE );
        case KEYID_SHIFT:       return SDLSCR_DOWN( SDL_SCANCODE_LSHIFT ) || SDLSCR_DOWN( SDL_SCANCODE_RSHIFT );
        case KEYID_LSHIFT:      return SDLSCR_DOWN( SDL_SCANCODE_LSHIFT );
        case KEYID_RSHIFT:      return SDLSCR_DOWN( SDL_SCANCODE_RSHIFT );
        case KEYID_CTRL:        return SDLSCR_DOWN( SDL_SCANCODE_LCTRL ) || SDLSCR_DOWN( SDL_SCANCODE_RCTRL );
        case KEYID_LCTRL:       return SDLSCR_DOWN( SDL_SCANCODE_LCTRL );
        case KEYID_RCTRL:       return SDLSCR_DOWN( SDL_SCANCODE_RCTRL );
        case KEYID_ALT:         return SDLSCR_DOWN( SDL_SCANCODE_LALT ) || SDLSCR_DOWN( SDL_SCANCODE_RALT );
        case KEYID_LALT:        return SDLSCR_DOWN( SDL_SCANCODE_LALT );
        case KEYID_RALT:        return SDLSCR_DOWN( SDL_SCANCODE_RALT );
        case KEYID_KPENTER:     return SDLSCR_DOWN( SDL_SCANCODE_KP_ENTER );
        case KEYID_KPPLUS:      return SDLSCR_DOWN( SDL_SCANCODE_KP_PLUS );
        case KEYID_KPMINUS:     return SDLSCR_DOWN( SDL_SCANCODE_KP_MINUS );
        case KEYID_KPMUL:       return SDLSCR_DOWN( SDL_SCANCODE_KP_MULTIPLY );
        case KEYID_KPDIV:       return SDLSCR_DOWN( SDL_SCANCODE_KP_DIVIDE );
        case KEYID_KPDOT:       return SDLSCR_DOWN( SDL_SCANCODE_KP_PERIOD );
        default:                return false;
    }
    #undef SDLSCR_DOWN
}

// a line for the prompt, INPUT, AUTO and the pagers: the one-line editor (scr_lineedit(), the same as for EDIT n and in the console host). ESC
// cancels: at INPUT (stop_evtmsk has SDLEV_BREAK) that is Break, elsewhere the line is empty. Returns the events that ended it.
int sdlscr_lineinput( int stop_evtmsk, char* buf, size_t bufsz, void (*vblank_handler)( void* ), void* usrdata ) {
    if ( buf == 0 || bufsz < 2U ) return 0;
    int r = scr_lineedit( sdlscr_driver( vblank_handler, usrdata ), buf, bufsz, 0, 0 );
    switch ( r ) {
        case SCREDIT_CLOSED:
            return SDLEV_SCREENWORKERFINISHED;
        case SCREDIT_BREAK:
            if ( ( stop_evtmsk & SDLEV_BREAK ) != 0 ) {
                sdlscr_setbreak();
                return SDLEV_BREAK;
            }
            buf[0] = '\0';
            return 0;
        case SCREDIT_CANCELLED:
        case SCREDIT_EOF:
            if ( ( stop_evtmsk & SDLEV_BREAK ) != 0 && sdlscr_escbreak ) {
                sdlscr_setbreak();
                return SDLEV_BREAK;
            }
            buf[0] = '\0';         // (after BREAK OFF ESC at INPUT is an empty line)
            return 0;
        case SCREDIT_TOOLONG:
            buf[0] = '\0';
            return 0;
        default:
            return 0;
    }
}

// -- the screen driver of the editors (scrdrv.h) --------------------------------------------------------
//
// The full-screen editor, the monitor and the one-line editor draw and read keys through scrdrv_t, so that the console host runs the same code.

static bool sdlscr_editmode_begin( void ) {
    bool oldpoll = sdlscr_pollinput;
    sdlscr_pollinput = false;       // ESC is a key here, not the break request
    sdlscr_awaitinput = true;
    return oldpoll;
}

static void sdlscr_editmode_end( bool oldpoll ) {
    sdlscr_awaitinput = false;
    sdlscr_pollinput = oldpoll;
}

void sdlscr_textchanged( void ) {
    sdllay_set_modified( &layers[LAY_TXT] );
}

static void (*sdlscr_drv_vblank)( void* ) = 0;
static void* sdlscr_drv_usrdata = 0;

static bool sdlscr_inputpending( void ) {
    SDL_LockMutex( sdlscr_inputmtx );
    bool pending = sdlscr_iqr != sdlscr_iqw;
    SDL_UnlockMutex( sdlscr_inputmtx );
    return pending;
}

// the key an input message stands for; false for keys the editors don't use
static bool sdlscr_msgtoscrkey( const sdlscr_inputmsg_t* msg, scrkey_t* k ) {
    memset( k, 0, sizeof(*k) );
    if ( msg->inputtype == SDLSCR_INPUT_MOUSE ) {
        k->kind = SK_MOUSE; k->mouse = msg->mouse; k->mx = msg->mx; k->my = msg->my; k->button = msg->button; k->wheel = msg->wheel;
        return true;
    }
    if ( msg->inputtype == SDLSCR_INPUT_TEXT ) {
        int chr = msg->text[0] & 255;
        if ( msg->text[0] != '\0' && msg->text[1] == '\0' && SDLSCR_PRINTABLE( chr ) ) {
            k->kind = SK_CHAR; k->ch = chr;
            return true;
        }
        return false;
    }
    if ( msg->inputtype != SDLSCR_INPUT_KEYPRESS ) {
        return false;
    }
    int key, mods;
    if ( msg->symbol == SDLK_PAUSE || msg->symbol == SDLK_CANCEL || ( msg->symbol == SDLK_c && ( msg->mods & KMOD_CTRL ) != 0 ) ) {
        k->kind = SK_BREAK;
        if ( msg->symbol == SDLK_c ) {
            k->ch = 'c'; k->mods = KSMOD_CTRL;       // (Ctrl+C: the full-screen editor copies; everyone else treats it as the break key)
        }
        return true;
    }
    switch ( msg->symbol ) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER:     k->kind = SK_RETURN;    return true;
        case SDLK_ESCAPE:       k->kind = SK_ESCAPE;    return true;
        case SDLK_BACKSPACE:    k->kind = SK_BACKSPACE; return true;
        default:
            break;
    }
    if ( sdlkeys_map( msg->symbol, msg->mods, &key, &mods ) ) {
        k->kind = SK_KEY; k->key = key; k->mods = mods;
        return true;
    }
    if ( msg->symbol == SDLK_TAB ) {
        k->kind = SK_TAB;
        return true;
    }
    if ( ( msg->mods & KMOD_CTRL ) != 0 && msg->symbol >= 'a' && msg->symbol <= 'z' ) {
        k->kind = SK_CHAR; k->ch = (int) msg->symbol; k->mods = KSMOD_CTRL;
        return true;
    }
    return false;
}

static bool sdlscr_drv_nextkey( scrkey_t* k ) {
    for (;;) {
        sdlscr_inputmsg_t* msg;
        while ( ( msg = sdlscr_dequeueinputmsg() ) != 0 ) {
            bool got = sdlscr_msgtoscrkey( msg, k );
            sdlscr_deleteinputmsg( msg );
            if ( got ) {
                return true;
            }
        }
        int ev = sdlev_wait( SDLEV_VBLANK | SDLEV_SCREENWORKERFINISHED | SDLEV_INPUT );
        if ( ev & SDLEV_SCREENWORKERFINISHED ) {
            memset( k, 0, sizeof(*k) );
            k->kind = SK_CLOSED;
            return false;
        }
        if ( ( ev & SDLEV_VBLANK ) != 0 && sdlscr_drv_vblank != 0 ) {
            sdlscr_drv_vblank( sdlscr_drv_usrdata );
        }
    }
}

static void sdlscr_drv_wantmouse( bool enable ) {
    sdlscr_wantmouse = enable;
    if ( !enable ) {
        sdlscr_lbdown = false;
    }                                   // (mouse events that are still queued afterwards are ignored by every reader)
}

static void sdlscr_drv_screensize( int* cols, int* rows ) { txtscr_getscreensize( cols, rows ); }
static void sdlscr_drv_getsize( int* cols, int* rows ) { txtscr_getsize( cols, rows ); }
static void sdlscr_drv_print( int y, int x, int bg, int fg, const char* text ) { sdlscr_printf( y, x, bg, fg, "%s", text ); }
static int sdlscr_drv_begin( void ) { return sdlscr_editmode_begin() ? 1 : 0; }
static void sdlscr_drv_end( int state ) { sdlscr_editmode_end( state != 0 ); }
static int sdlscr_drv_restart( int absy, int startx, size_t pos ) { (void) startx; (void) pos; return absy; }
static void sdlscr_drv_reserve( int rows ) { (void) rows; }
static void sdlscr_drv_getviewport( int* x, int* y, int* w, int* h ) { sdlscr_text_getviewport( x, y, w, h ); }
static void sdlscr_drv_getcursor( int* x, int* y ) { sdlscr_text_getcursor( x, y ); }

static void sdlscr_drv_palette( uint32_t pal[256], uint32_t* backdrop ) {
    memcpy( pal, layers[LAY_TXT].palette, 256 * sizeof(uint32_t) );
    *backdrop = sdlscr_bgcol;
}

// the clipboard for the editors: ISO-8859-15 text with LF line ends. The internal clipboard (clipboard.h) always gets a copy and is the answer
// when the system has no text (no window, no clipboard manager, or the screen thread does not answer within a second)
static bool sdlscr_clip_wait( void ) {
    for ( int i = 0; i < 1000 && __atomic_load_n( &sdlscr_clip_req, __ATOMIC_ACQUIRE ) != 0; ++i ) {
        SDL_Delay( 1 );
    }
    return __atomic_load_n( &sdlscr_clip_req, __ATOMIC_ACQUIRE ) == 0;
}

static char* sdlscr_drv_clip_get( size_t* len ) {
    if ( sdlscr_initok && !sdlscr_doexit && __atomic_load_n( &sdlscr_clip_req, __ATOMIC_ACQUIRE ) == 0 ) {
        __atomic_store_n( &sdlscr_clip_req, 1, __ATOMIC_RELEASE );
        if ( sdlscr_clip_wait() ) {
            char* u = __atomic_exchange_n( &sdlscr_clip_out, (char*) 0, __ATOMIC_ACQ_REL );
            if ( u != 0 ) {
                size_t ulen = strlen( u ), lost = 0;
                char* out = (char*) malloc( ulen + 1U );
                if ( out != 0 ) {
                    size_t n = keyseq_listing_from_utf8( u, ulen, out, &lost );
                    out[n] = '\0';
                    free( u );
                    *len = n;
                    return out;
                }
                free( u );
            }
        }
    }
    return clip_internal_get( len );
}

static void sdlscr_drv_clip_set( const char* text, size_t len ) {
    clip_internal_set( text, len );
    if ( !sdlscr_initok || sdlscr_doexit || __atomic_load_n( &sdlscr_clip_req, __ATOMIC_ACQUIRE ) != 0 ) {
        return;
    }
    char* u = (char*) malloc( 3U * len + 1U );
    if ( u == 0 ) {
        return;
    }
    size_t n = keyseq_latin9_to_utf8( text, len, u );
    u[n] = '\0';
    __atomic_store_n( &sdlscr_clip_in, u, __ATOMIC_RELEASE );
    __atomic_store_n( &sdlscr_clip_req, 2, __ATOMIC_RELEASE );
    sdlscr_clip_wait();
}

char* sdlscr_clipboard_get( size_t* len ) { return sdlscr_drv_clip_get( len ); }
void sdlscr_clipboard_set( const char* text, size_t len ) { sdlscr_drv_clip_set( text, len ); }

static const scrdrv_t sdlscr_drv = {
    sdlscr_drv_screensize, sdlscr_drv_getsize,
    sdlscr_text_select, sdlscr_text_selected, sdlscr_text_setviewport, sdlscr_text_resetviewport, sdlscr_drv_getviewport,
    sdlscr_text_setcolors, sdlscr_text_setblank, sdlscr_text_clear, sdlscr_text_write, sdlscr_drv_print, sdlscr_locate, sdlscr_drv_getcursor,
    sdlscr_textchanged, sdlscr_drv_reserve, sdlscr_drv_restart,
    sdlscr_drv_begin, sdlscr_drv_end, sdlscr_drv_nextkey, sdlscr_inputpending, sdlscr_pollkeys,
    sdlscr_drv_palette, sdlscr_drv_wantmouse, sdlscr_drv_clip_get, sdlscr_drv_clip_set
};

const scrdrv_t* sdlscr_driver( void (*vblank_handler)( void* ), void* usrdata ) {
    sdlscr_drv_vblank = vblank_handler;
    sdlscr_drv_usrdata = usrdata;
    return &sdlscr_drv;
}

// the line of the prompt: the screen editor (scr_screenedit()) of text screen 0. Same results as sdlscr_lineinput(); the typing mode
// (insert / overwrite) is kept between calls.
int sdlscr_screeninput( char* buf, size_t bufsz, void (*vblank_handler)( void* ), void* usrdata ) {
    static bool insert = false;
    if ( buf == 0 || bufsz < 2U ) return 0;
    int r = scr_screenedit( sdlscr_driver( vblank_handler, usrdata ), buf, bufsz, &insert, 0, 0 );
    switch ( r ) {
        case SCREDIT_CLOSED:
            return SDLEV_SCREENWORKERFINISHED;
        case SCREDIT_CANCELLED:     // (the screen is too small)
            return sdlscr_lineinput( 0, buf, bufsz, vblank_handler, usrdata );
        case SCREDIT_ACCEPTED:
            return 0;
        default:                    // Break, end of input: no line
            buf[0] = '\0';
            return 0;
    }
}

int sdlscr_lineedit( char* buf, size_t bufsz, void (*vblank_handler)( void* ), void* usrdata ) {
    return scr_lineedit( sdlscr_driver( vblank_handler, usrdata ), buf, bufsz, 0, 0 );
}

void sdlscr_gettextscreensize( int* outsx, int* outsy ) {
    txtscr_getsize( outsx, outsy );
}

void sdlscr_gettextcursor( int* outx, int* outy ) {
    txtscr_getcursor( outx, outy );
}

void sdlscr_locate( int x, int y ) {
    txtscr_locate( x, y );
}

void sdlscr_writetile( int tileno, const uint8_t data[TILE_WIDTH * TILE_HEIGHT]) {
    tilescr_writetile( tileno, data );
    sdllay_set_modified( &layers[LAY_TIL] );
}

bool sdlscr_term( void ) {
    return !sdlscr_initok;
}

void sdlscr_scrolltiles( int sx, int sy ) {
    tilescr_scroll( sx, sy );
    sdllay_set_modified( &layers[LAY_TIL] );
}

void sdlscr_showsprite( int sprno, bool active ) {
    sprscr_show( sprno, active );
}

void sdlscr_spriteprio( int sprno, int prio ) {
    sprscr_prio( sprno, prio );
}

void sdlscr_movesprite( int sprno, int x, int y ) {
    sprscr_move( sprno, x, y );
}

void sdlscr_spriteanimdata( int animno, const uint8_t* seq, size_t size ) {
    sprscr_animdata( animno, seq, size );
}

void sdlscr_spriteanimcfg( int sprno, int animno, int length, int speed ) {
    sprscr_animcfg( sprno, animno, length, speed );
}

void sdlscr_writesprite( int sprno, const uint8_t data[SPRITE_WIDTH * SPRITE_HEIGHT]) {
    sprscr_writemap( sprno, data );
}

// -- the internal API (see sdlscreen.h) ------------------------------------------------------

static bool sdlscr_goodlayer( int layer ) {
    return layer >= 0 && layer < NLAYERS;
}

void sdlscr_layer_enable( int layer, bool enable ) {
    if ( !sdlscr_goodlayer( layer ) ) {
        return;
    }
    if ( enable ) {
        sdllay_enable( &layers[layer] );
    } else {
        sdllay_disable( &layers[layer] );
    }
    sdllay_set_modified( &layers[layer] );
    sdllay_set_modified( &layers[LAY_BG] );     // (something has to make the screen redraw when a layer vanishes)
}

bool sdlscr_layer_enabled( int layer ) {
    return sdlscr_goodlayer( layer ) && sdllay_enabled( &layers[layer] );
}

void sdlscr_layer_setpriority( int layer, int prio ) {
    if ( !sdlscr_goodlayer( layer ) || prio < 0 || prio >= NLAYERS ) {
        return;
    }
    for ( int i=0; i < NLAYERS; ++i ) {
        if ( layers[i].priority == (uint8_t) prio ) {
            sdllay_switch_priority( &layers[0], NLAYERS, (uint8_t) layer, (uint8_t) i );
            break;
        }
    }
    sdllay_set_modified( &layers[LAY_BG] );
}

int sdlscr_layer_getpriority( int layer ) {
    return sdlscr_goodlayer( layer ) ? (int) layers[layer].priority : -1;
}

// the palette of a layer back to the color table; the sprite layer's last entries (CUR_PAL_FIRST ..) are the colors of the mouse pointer
static void sdlscr_layer_palette_reset( int i ) {
    sdllay_reset_palette( &layers[i] );
    if ( i == LAY_SPR ) {
        cursors_palette( layers[i].palette );
    }
}

// how many entries of a layer's palette programs can use freely (the pointer's colors are reserved on the sprite layer)
int sdlscr_palette_usable( int layer ) {
    return layer == LAY_SPR ? CUR_PAL_FIRST : 256;
}

// a program's change of a reserved entry is ignored unless it asks for it (reserved = true: GFX PALETTE ..., POINTER)
void sdlscr_palette_setx( int layer, int index, uint32_t argb, bool reserved ) {
    if ( !sdlscr_goodlayer( layer ) || index < 0 || index > 255 ) {
        return;
    }
    if ( index >= sdlscr_palette_usable( layer ) && !reserved ) {
        return;
    }
    layers[layer].palette[index] = argb;
    sdllay_set_modified( &layers[layer] );
}

void sdlscr_palette_set( int layer, int index, uint32_t argb ) {
    sdlscr_palette_setx( layer, index, argb, false );
}

uint32_t sdlscr_palette_get( int layer, int index ) {
    if ( !sdlscr_goodlayer( layer ) || index < 0 || index > 255 ) {
        return 0;
    }
    return layers[layer].palette[index];
}

void sdlscr_palette_reset( int layer ) {
    for ( int i=0; i < NLAYERS; ++i ) {
        if ( layer < 0 || layer == i ) {
            sdlscr_layer_palette_reset( i );
        }
    }
}

bool sdlscr_palette_setbyname( int layer, int index, const char* name, bool reserved ) {
    uint32_t argb = 0;
    if ( !sdlscr_goodlayer( layer ) || index < 0 || index > 255 || !sdllay_findcolor( name, &argb ) ) {
        return false;
    }
    sdlscr_palette_setx( layer, index, argb, reserved );
    return true;
}

void sdlscr_setbackdrop( uint32_t argb ) {
    __atomic_store_n( &sdlscr_bgcol, argb, __ATOMIC_RELEASE );
    sdllay_set_modified( &layers[LAY_BG] );
}

// the drawing contexts of the two bitmap layers
static gfx_t sdlscr_gfxctx[2];
static bool  sdlscr_gfxok = false;
static int   sdlscr_gfxtgt = LAY_GFX;
static int   sdlscr_gfxpen = 1, sdlscr_gfxmode = GFXM_SET;

static gfx_t* sdlscr_gfxof( int layer ) {
    if ( layer != LAY_BG && layer != LAY_GFX ) {
        return 0;
    }
    if ( !sdlscr_gfxok ) {
        if ( layers[LAY_BG].memory == 0 || layers[LAY_GFX].memory == 0 ) {
            return 0;
        }
        gfx_init( &sdlscr_gfxctx[0], layers[LAY_BG].memory, SDL_SCREENWIDTH, SDL_SCREENHEIGHT );
        gfx_init( &sdlscr_gfxctx[1], layers[LAY_GFX].memory, SDL_SCREENWIDTH, SDL_SCREENHEIGHT );
        sdlscr_gfxok = true;
    }
    gfx_t* g = &sdlscr_gfxctx[ layer == LAY_BG ? 0 : 1 ];
    g->pen = sdlscr_gfxpen;
    g->mode = sdlscr_gfxmode;
    return g;
}

void sdlscr_gfx_settarget( int layer ) {
    if ( layer == LAY_BG || layer == LAY_GFX ) {
        sdlscr_gfxtgt = layer;
    }
}

int sdlscr_gfx_target( void ) {
    return sdlscr_gfxtgt;
}

void sdlscr_gfx_setpen( int color ) {
    if ( color >= 0 && color <= 255 ) {
        sdlscr_gfxpen = color;
    }
}

void sdlscr_gfx_setmode( int mode ) {
    if ( mode >= GFXM_SET && mode <= GFXM_AND ) {
        sdlscr_gfxmode = mode;
    }
}

int sdlscr_gfx_getmode( void ) {
    return sdlscr_gfxmode;
}

#define SDLSCR_GFX(layer) gfx_t* g = sdlscr_gfxof( layer ); if ( g == 0 ) return

void sdlscr_gfx_clear( int layer, int color ) {
    SDLSCR_GFX( layer );
    gfx_clear( g, color );
    sdllay_set_modified( &layers[layer] );
}

void sdlscr_gfx_pset( int layer, int x, int y, int color ) {
    SDLSCR_GFX( layer );
    gfx_pset( g, x, y, color );
    sdllay_set_modified( &layers[layer] );
}

int sdlscr_gfx_point( int layer, int x, int y ) {
    gfx_t* g = sdlscr_gfxof( layer );
    return g ? gfx_point( g, x, y ) : -1;
}

void sdlscr_gfx_line( int layer, int x1, int y1, int x2, int y2, int color ) {
    SDLSCR_GFX( layer );
    gfx_line( g, x1, y1, x2, y2, color );
    sdllay_set_modified( &layers[layer] );
}

void sdlscr_gfx_box( int layer, int x1, int y1, int x2, int y2, int color, bool fill ) {
    SDLSCR_GFX( layer );
    gfx_box( g, x1, y1, x2, y2, color, fill );
    sdllay_set_modified( &layers[layer] );
}

void sdlscr_gfx_circle( int layer, int x, int y, int r, int color, int a1, int a2, double ratio ) {
    SDLSCR_GFX( layer );
    gfx_circle( g, x, y, r, color, a1, a2, ratio );
    sdllay_set_modified( &layers[layer] );
}

void sdlscr_gfx_radius( int layer, int x, int y, int r, double angle, int color ) {
    SDLSCR_GFX( layer );
    gfx_radius( g, x, y, r, angle, color );
    sdllay_set_modified( &layers[layer] );
}

void sdlscr_gfx_paint( int layer, int x, int y, int color, int border ) {
    SDLSCR_GFX( layer );
    gfx_paint( g, x, y, color, border );
    sdllay_set_modified( &layers[layer] );
}

size_t sdlscr_gfx_grab( int layer, int x1, int y1, int x2, int y2, uint8_t* out, size_t outsize ) {
    gfx_t* g = sdlscr_gfxof( layer );
    return g ? gfx_grab( g, x1, y1, x2, y2, out, outsize ) : 0;
}

void sdlscr_gfx_putbuf( int layer, int x, int y, const uint8_t* src, int sw, int sh, int scale ) {
    SDLSCR_GFX( layer );
    gfx_putbuf( g, x, y, src, sw, sh, scale );
    sdllay_set_modified( &layers[layer] );
}

bool sdlscr_gfx_blit( int layer, const uint8_t* block, size_t size, int x, int y, bool transparent ) {
    gfx_t* g = sdlscr_gfxof( layer );
    if ( g == 0 ) {
        return false;
    }
    bool ok = gfx_blit( g, block, size, x, y, transparent );
    sdllay_set_modified( &layers[layer] );
    return ok;
}

void sdlscr_gfx_text( int layer, int x, int y, const char* text, size_t len, int color, int sx, int sy ) {
    SDLSCR_GFX( layer );
    gfx_text( g, x, y, text, len, color, sx, sy, txtscr_font() );
    sdllay_set_modified( &layers[layer] );
}

bool sdlscr_gfx_draw( int layer, const char* cmd, size_t len, char* err, size_t errsz ) {
    gfx_t* g = sdlscr_gfxof( layer );
    if ( g == 0 ) {
        return false;
    }
    bool ok = gfx_draw( g, cmd, len, err, errsz );
    sdllay_set_modified( &layers[layer] );
    return ok;
}

// text screen

int sdlscr_text_select( int screen ) {
    int old = txtscr_selected();
    if ( !txtscr_select( screen ) ) {
        return -1;
    }
    sdllay_set_modified( &layers[LAY_TXT] );
    return old;
}

int sdlscr_text_selected( void ) {
    return txtscr_selected();
}

bool sdlscr_text_setviewport( int x, int y, int w, int h ) {
    return txtscr_setviewport( x, y, w, h );
}

void sdlscr_text_resetviewport( void ) {
    txtscr_resetviewport();
}

void sdlscr_text_getviewport( int* x, int* y, int* w, int* h ) {
    txtscr_getviewport( x, y, w, h );
}

void sdlscr_text_setblank( int bg, int fg ) {
    txtscr_setblank( bg, fg );
}

void sdlscr_text_setcolors( int bg, int fg ) {
    txtscr_setcolors( bg, fg );
    // PRINT goes through the ANSI decoder of the screen, which holds its own current colors: it starts again from the new ones
    sdlscr_ansiok[ txtscr_selected() ] = false;
}

void sdlscr_text_getcolors( int* bg, int* fg ) {
    txtscr_getcolors( bg, fg );
}

int sdlscr_text_write( int y, int x, int bg, int fg, const char* text, int len ) {
    int n = txtscr_write( y, x, bg, fg, text, len );
    sdllay_set_modified( &layers[LAY_TXT] );
    return n;
}

uint32_t sdlscr_text_getcell( int y, int x ) {
    return txtscr_getcell( y, x );
}

void sdlscr_text_getcursor( int* x, int* y ) {
    txtscr_getcursor( x, y );
}

void sdlscr_text_clear( void ) {
    txtscr_clear();
    sdllay_set_modified( &layers[LAY_TXT] );
}

void sdlscr_text_fill( int x1, int y1, int x2, int y2, int ch, int fg, int bg ) {
    txtscr_fill( x1, y1, x2, y2, ch, fg, bg );
    sdllay_set_modified( &layers[LAY_TXT] );
}

void sdlscr_text_copy( int x1, int y1, int x2, int y2, int tx, int ty ) {
    txtscr_copy( x1, y1, x2, y2, tx, ty );
    sdllay_set_modified( &layers[LAY_TXT] );
}

void sdlscr_text_invert( int x1, int y1, int x2, int y2 ) {
    txtscr_invert( x1, y1, x2, y2 );
    sdllay_set_modified( &layers[LAY_TXT] );
}

size_t sdlscr_text_save( uint8_t* out, size_t outsize ) {
    return txtscr_save( out, outsize );
}

bool sdlscr_text_restore( const uint8_t* data, size_t size ) {
    bool ok = txtscr_restore( data, size );
    sdllay_set_modified( &layers[LAY_TXT] );
    return ok;
}

void sdlscr_text_defchar( int code, const uint8_t rows[12] ) {
    txtscr_defchar( code, rows );
    sdllay_set_modified( &layers[LAY_TXT] );
}

int sdlscr_text_glyph( int code, int row, bool builtin ) {
    if ( code < 0 || code > 255 || row < 0 || row > 11 ) {
        return -1;
    }
    return ( builtin ? txtscr_builtin_font() : txtscr_font() )[ (size_t) code * 12U + (size_t) row ];
}

// tiles

void sdlscr_tile_setcell( int x, int y, int tile ) {
    tilescr_setcell( x, y, tile );
    sdllay_set_modified( &layers[LAY_TIL] );
}

int sdlscr_tile_getcell( int x, int y ) {
    return tilescr_getcell( x, y );
}

void sdlscr_tile_setcells( const uint8_t* cells, size_t count ) {
    tilescr_setcells( cells, count );
    sdllay_set_modified( &layers[LAY_TIL] );
}

bool sdlscr_tile_getimage( int tile, uint8_t out[TILE_WIDTH * TILE_HEIGHT] ) {
    return tilescr_readtile( tile, out );
}

// sprites

void sdlscr_sprite_setimage( int sprno, int image ) {
    sprscr_setimage( sprno, image );
    sdllay_set_modified( &layers[LAY_SPR] );
}

int sdlscr_sprite_getimage( int sprno ) {
    return sprscr_getimage( sprno );
}

bool sdlscr_sprite_getpos( int sprno, int* x, int* y ) {
    return sprscr_getpos( sprno, x, y );
}

bool sdlscr_sprite_active( int sprno ) {
    return sprscr_isactive( sprno );
}

bool sdlscr_sprite_getmap( int image, uint8_t out[SPRITE_WIDTH * SPRITE_HEIGHT] ) {
    return sprscr_readmap( image, out );
}

void sdlscr_sprite_moveto( int sprno, int x, int y, int ticks ) {
    sprscr_moveto( sprno, x, y, ticks );
    sdllay_set_modified( &layers[LAY_SPR] );
}

bool sdlscr_sprite_setpath( int sprno, const char* s, size_t slen, char* err, size_t errsize ) {
    size_t pos = 0;
    sprpath_t* p = sprpath_parse( s, slen, err, errsize, &pos );
    if ( p == 0 ) {
        size_t n = strlen( err );
        if ( n + 24 < errsize ) {
            snprintf( err + n, errsize - n, " (at %lu)", (unsigned long) pos + 1UL );
        }
        return false;
    }
    sprscr_setpath( sprno, p );
    sdllay_set_modified( &layers[LAY_SPR] );
    return true;
}

bool sdlscr_sprite_pathrunning( int sprno ) {
    return sprscr_pathrunning( sprno );
}

int sdlscr_sprite_pathevent( void ) {
    return sprscr_pathevent();
}

int sdlscr_sprite_pathevent_sprite( void ) {
    return sprscr_pathevent_sprite();
}

uint32_t sdlscr_sprite_pathevents( void ) {
    return sprscr_pathevents();
}

bool sdlscr_sprite_setsize( int head, int w, int h ) {
    bool ok = sprscr_setsize( head, w, h );
    sdllay_set_modified( &layers[LAY_SPR] );
    return ok;
}

void sdlscr_sprite_getsize( int head, int* w, int* h ) {
    sprscr_getsize( head, w, h );
}

bool sdlscr_sprite_moving( int sprno ) {
    return sprscr_moving( sprno );
}

void sdlscr_sprite_setcollide( int sprno, bool sprites, bool tiles ) {
    sprscr_setcollide( sprno, sprites, tiles );
}

uint32_t sdlscr_sprite_hits( int sprno ) {
    return sprscr_hits( sprno );
}

int sdlscr_sprite_collide( int sprno ) {
    return sprscr_collidewith( sprno );
}

int sdlscr_sprite_nextevent( void ) {
    return sprscr_nextevent();
}

// -- the 32 bit layer of the hardware 3D renderer -----------------------------------------------------------------

void sdlscr_3d_hide( void ) {
    if ( __atomic_load_n( &lay3d_under, __ATOMIC_ACQUIRE ) < 0 ) {
        return;
    }
    __atomic_add_fetch( &sdlscr_3dseq, 1U, __ATOMIC_ACQ_REL );     // (odd: the capture thread does not copy now)
    __atomic_store_n( &lay3d_under, -1, __ATOMIC_RELEASE );
    lay3d_x0 = -1;
    sdllay_disable( &lay3d );
    for ( int i=0; i < NLAYERS; ++i ) {
        sdllay_set_modified( &layers[i] );          // (the screen is redrawn without the layer)
    }
    __atomic_add_fetch( &sdlscr_3dseq, 1U, __ATOMIC_ACQ_REL );
}

void sdlscr_3d_put( int x, int y, const uint32_t* src, int bw, int bh, int scale ) {
    if ( lay3d.argb == 0 || src == 0 || bw < 1 || bh < 1 ) {
        return;
    }
    if ( scale < 1 ) {
        scale = 1;
    }
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + bw * scale, y1 = y + bh * scale;
    if ( x1 > SDL_SCREENWIDTH ) { x1 = SDL_SCREENWIDTH; }
    if ( y1 > SDL_SCREENHEIGHT ) { y1 = SDL_SCREENHEIGHT; }
    if ( x1 <= x0 || y1 <= y0 ) {
        return;
    }
    __atomic_add_fetch( &sdlscr_3dseq, 1U, __ATOMIC_ACQ_REL );     // (odd while the picture is written: the capture thread copies it whole or not at all)
    // everything outside the picture stays transparent: cleared only when the region changes (no flicker from a clear-then-fill every frame)
    if ( x0 != lay3d_x0 || y0 != lay3d_y0 || x1 != lay3d_x1 || y1 != lay3d_y1 ) {
        memset( lay3d.argb, 0, sizeof(uint32_t) * (size_t) SDL_SCREENWIDTH * SDL_SCREENHEIGHT );
        lay3d_x0 = x0; lay3d_y0 = y0; lay3d_x1 = x1; lay3d_y1 = y1;
    }
    for ( int dy = y0; dy < y1; ++dy ) {
        const uint32_t* row = src + (size_t)( ( dy - y ) / scale ) * (size_t) bw;
        uint32_t* dst = lay3d.argb + (size_t) dy * SDL_SCREENWIDTH;
        for ( int dx = x0; dx < x1; ++dx ) {
            uint32_t px = row[ ( dx - x ) / scale ];
            dst[dx] = ( px >> 24 ) == 0 ? 0U : px | UINT32_C(0xFF000000);       // (alpha 0 = see-through: the layers below show)
        }
    }
    // what the target layer shows in that region is gone, as it was when the picture was copied into it: the program draws its HUD on the
    // transparent layer in front of the 3D picture
    int t = sdlscr_gfxtgt;
    if ( layers[t].memory != 0 ) {
        for ( int dy = y0; dy < y1; ++dy ) {
            memset( layers[t].memory + (size_t) dy * SDL_SCREENWIDTH + x0, 0, (size_t)( x1 - x0 ) );
        }
        sdllay_set_modified( &layers[t] );
    }
    sdllay_enable( &lay3d );
    int was = __atomic_load_n( &lay3d_under, __ATOMIC_RELAXED );
    if ( was >= 0 && was != t ) {
        __atomic_store_n( &lay3d_prev, was, __ATOMIC_RELEASE );
    }
    __atomic_store_n( &lay3d_under, t, __ATOMIC_RELEASE );
    sdllay_set_modified( &lay3d );
    __atomic_add_fetch( &sdlscr_3dseq, 1U, __ATOMIC_ACQ_REL );
}

// back to the defaults

void sdlscr_gfx_reset( bool images ) {
    sdlscr_3d_hide();
    for ( int i=0; i < NLAYERS; ++i ) {
        sdllay_enable( &layers[i] );
        layers[i].priority = (uint8_t) i;
        sdlscr_layer_palette_reset( i );
    }
    sdlscr_bgcol = SDLSCR_DEFAULT_BGCOL;
    sdlscr_gfxtgt = LAY_GFX;
    sdlscr_gfxpen = 1;
    sdlscr_gfxmode = GFXM_SET;
    if ( layers[LAY_BG].memory != 0 && layers[LAY_GFX].memory != 0 ) {
        memset( layers[LAY_BG].memory, 0, (size_t) SDL_SCREENWIDTH * SDL_SCREENHEIGHT );
        memset( layers[LAY_GFX].memory, 0, (size_t) SDL_SCREENWIDTH * SDL_SCREENHEIGHT );
    }
    sdlscr_gfxok = false;           // the contexts (the DRAW position, color and scale) start again
    txtscr_resetcolors();           // the pen and paper of the text screen (what COLOR and ANSI sequences set), not its contents
    for ( int i=0; i < TXTSCR_NSCREENS; ++i ) {
        sdlscr_ansiok[i] = false;   // the ANSI decoders start from the default colors again
    }
    tilescr_reset( images );
    sprscr_reset( images );
    if ( images ) {
        txtscr_resetfont();
    }
    for ( int i=0; i < NLAYERS; ++i ) {
        sdllay_set_modified( &layers[i] );
    }
}

// timing

void sdlscr_vsync( void ) {
    uint64_t f = __atomic_load_n( &sdlscr_vblankcnt, __ATOMIC_ACQUIRE );
    struct timespec nap = { 0, 1000000L };
    while ( __atomic_load_n( &sdlscr_vblankcnt, __ATOMIC_ACQUIRE ) == f && !sdlscr_doexit && sdlscr_initok ) {
        nanosleep( &nap, 0 );
    }
}
