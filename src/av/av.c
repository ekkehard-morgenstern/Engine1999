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

#include "av.h"
#include "wav.h"
#include "bmp.h"
#include <pthread.h>

// -- state ---------------------------------------------------------------------------------------------------
// shared words (atomic): the queue, av_state, av_synced, the counters, the report function. Everything else belongs to the AV thread.

enum { AVS_IDLE = 0, AVS_STARTING, AVS_RUNNING, AVS_STOPPING };

static avq_t        av_q;
static int          av_state = AVS_IDLE;
static uint64_t     av_synced = 0;                  // seq + 1 of the newest AVM_SYNC handled
static uint64_t     av_counters[AVC_N];
static unsigned     av_namenum = 0;
static pthread_t    av_th;
static void         (*av_reportfn)( void* ud, const char* line ) = 0;
static void*        av_reportud = 0;

// the AV thread's own
static wav_t        av_wav;
static bool         av_audio_open = false;
static char         av_audio_name[1100];
static bool         av_video_open = false;
static char         av_video_base[1100];
static int          av_video_w = 0, av_video_h = 0;
static uint64_t     av_video_n = 0;

uint64_t av_count( av_counter_t c ) {
    return (unsigned) c < AVC_N ? __atomic_load_n( &av_counters[c], __ATOMIC_ACQUIRE ) : 0;
}

static void av_inc( av_counter_t c, uint64_t n ) {
    __atomic_add_fetch( &av_counters[c], n, __ATOMIC_ACQ_REL );
}

void av_set_report( void (*fn)( void* ud, const char* line ), void* ud ) {
    __atomic_store_n( &av_reportud, ud, __ATOMIC_RELEASE );
    __atomic_store_n( &av_reportfn, fn, __ATOMIC_RELEASE );
}

static void av_report( const char* fmt, ... ) {
    char line[1400];
    va_list ap;
    va_start( ap, fmt );
    vsnprintf( line, sizeof(line), fmt, ap );
    va_end( ap );
    void (*fn)( void*, const char* ) = __atomic_load_n( &av_reportfn, __ATOMIC_ACQUIRE );
    if ( fn != 0 ) {
        fn( __atomic_load_n( &av_reportud, __ATOMIC_ACQUIRE ), line );
    } else {
        fprintf( stderr, "%s\n", line );
    }
}

void av_autoname( char* buf, size_t size, const char* prefix, const char* ext, time_t t ) {
    struct tm tmv;
    memset( &tmv, 0, sizeof(tmv) );
    localtime_r( &t, &tmv );
    unsigned n = __atomic_add_fetch( &av_namenum, 1U, __ATOMIC_ACQ_REL );
    snprintf( buf, size, "%s-%04d%02d%02d-%02d%02d%02d-%u%s", prefix, tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
              tmv.tm_hour, tmv.tm_min, tmv.tm_sec, n, ext );
}

// -- the writers (AV thread) --------------------------------------------------------------------------------

static bool av_pixels_ok( const avmsg_t* m ) {
    return m->data != 0 && m->w > 0 && m->h > 0 && m->w <= BMP_MAXDIM && m->h <= BMP_MAXDIM &&
           m->len == (size_t) m->w * (size_t) m->h * sizeof(uint32_t);
}

static bool av_write_bmp( const char* name, const avmsg_t* m ) {
    uint8_t* data = 0; size_t len = 0;
    if ( !bmp_encode24( m->w, m->h, (const uint32_t*) m->data, &data, &len ) ) {
        return false;
    }
    FILE* f = fopen( name, "wb" );
    bool ok = f != 0 && fwrite( data, 1U, len, f ) == len;
    if ( f != 0 && fclose( f ) != 0 ) {
        ok = false;
    }
    free( data );
    return ok;
}

static void av_do_shot( const avmsg_t* m ) {
    if ( !av_pixels_ok( m ) ) {
        av_inc( AVC_DROPPED, 1 );
        return;
    }
    char name[1100];
    if ( m->name != 0 && m->name[0] != '\0' ) {
        snprintf( name, sizeof(name), "%s", m->name );
    } else {
        av_autoname( name, sizeof(name), "shot", ".bmp", time( 0 ) );
    }
    if ( av_write_bmp( name, m ) ) {
        av_inc( AVC_SHOTS, 1 );
        av_report( "screenshot saved: %s", name );
    } else {
        av_inc( AVC_ERRORS, 1 );
        av_report( "screenshot %s: can't write the file", name );
    }
}

static void av_audio_close( void ) {
    if ( !av_audio_open ) {
        return;
    }
    av_audio_open = false;
    uint64_t frames = av_wav.frames;
    int rate = av_wav.rate;
    if ( wav_close( &av_wav ) ) {
        av_inc( AVC_STREAMS, 1 );
        av_report( "audio capture saved: %s (%.1f s)", av_audio_name, rate > 0 ? (double) frames / (double) rate : 0.0 );
    } else {
        av_inc( AVC_ERRORS, 1 );
        av_report( "audio capture %s: can't write the file", av_audio_name );
    }
}

static void av_audio_start( const avmsg_t* m ) {
    av_audio_close();
    if ( m->name != 0 && m->name[0] != '\0' ) {
        snprintf( av_audio_name, sizeof(av_audio_name), "%s", m->name );
    } else {
        av_autoname( av_audio_name, sizeof(av_audio_name), "audio", ".wav", time( 0 ) );
    }
    if ( !wav_open( &av_wav, av_audio_name, m->rate, m->channels ) ) {
        av_inc( AVC_ERRORS, 1 );
        av_report( "audio capture %s: can't make the file", av_audio_name );
        return;
    }
    av_audio_open = true;
}

static void av_audio_block( const avmsg_t* m ) {
    size_t fbytes = sizeof(float) * (size_t)( av_audio_open ? av_wav.channels : 1 );
    if ( !av_audio_open || m->data == 0 || m->len % fbytes != 0 ) {
        av_inc( AVC_DROPPED, 1 );
        return;
    }
    size_t frames = m->len / fbytes;
    if ( !wav_write( &av_wav, (const float*) m->data, frames ) ) {
        return;                                     // (wav_close() reports it)
    }
    av_inc( AVC_AUDIOFRAMES, frames );
}

static void av_video_close( void ) {
    if ( !av_video_open ) {
        return;
    }
    av_video_open = false;
    av_inc( AVC_STREAMS, 1 );
    av_report( "video capture saved: %s-000001.bmp ... (%" PRIu64 " frames)", av_video_base, av_video_n );
}

static void av_video_start( const avmsg_t* m ) {
    av_video_close();
    if ( m->name != 0 && m->name[0] != '\0' ) {
        snprintf( av_video_base, sizeof(av_video_base), "%s", m->name );
        char* dot = strrchr( av_video_base, '.' );
        char* slash = strrchr( av_video_base, '/' );
        if ( dot != 0 && dot != av_video_base && ( slash == 0 || dot > slash + 1 ) ) {
            *dot = '\0';
        }
    } else {
        av_autoname( av_video_base, sizeof(av_video_base), "video", "", time( 0 ) );
    }
    av_video_w = m->w; av_video_h = m->h;
    av_video_n = 0;
    av_video_open = true;
}

static void av_video_frame( const avmsg_t* m ) {
    if ( !av_video_open || !av_pixels_ok( m ) || ( av_video_w > 0 && ( m->w != av_video_w || m->h != av_video_h ) ) ) {
        av_inc( AVC_DROPPED, 1 );
        return;
    }
    char name[1200];
    snprintf( name, sizeof(name), "%s-%06" PRIu64 ".bmp", av_video_base, av_video_n + 1 );
    if ( !av_write_bmp( name, m ) ) {
        av_inc( AVC_ERRORS, 1 );
        av_report( "video capture %s: can't write the file; the capture stops", name );
        av_video_open = false;
        return;
    }
    ++av_video_n;
    av_inc( AVC_VIDEOFRAMES, 1 );
}

static void av_handle( avmsg_t* m ) {
    switch ( m->kind ) {
        case AVM_SHOT:          av_do_shot( m ); break;
        case AVM_AUDIO_OPEN:    av_audio_start( m ); break;
        case AVM_AUDIO:         av_audio_block( m ); break;
        case AVM_AUDIO_CLOSE:   av_audio_close(); break;
        case AVM_VIDEO_OPEN:    av_video_start( m ); break;
        case AVM_VIDEO:         av_video_frame( m ); break;
        case AVM_VIDEO_CLOSE:   av_video_close(); break;
        case AVM_SYNC:          __atomic_store_n( &av_synced, m->seq + 1U, __ATOMIC_RELEASE ); break;
        default:                av_inc( AVC_DROPPED, 1 ); break;
    }
}

// handles a sorted list and frees it
static void av_handle_list( avmsg_t* l ) {
    while ( l != 0 ) {
        avmsg_t* n = l->next;
        av_handle( l );
        avmsg_free( l );
        l = n;
    }
}

// -- the thread --------------------------------------------------------------------------------------------

static void* av_main( void* arg ) {
    (void) arg;
    for (;;) {
        avmsg_t* l = avq_take( &av_q );
        if ( l != 0 ) {
            av_handle_list( l );
            continue;
        }
        if ( __atomic_load_n( &av_state, __ATOMIC_ACQUIRE ) == AVS_STOPPING ) {
            break;
        }
        struct timespec ts = { 0, 2000000L };       // 2 ms
        nanosleep( &ts, 0 );
    }
    return 0;
}

bool av_running( void ) {
    int st = __atomic_load_n( &av_state, __ATOMIC_ACQUIRE );
    return st == AVS_STARTING || st == AVS_RUNNING;
}

bool av_post( avmsg_t* m ) {
    if ( m == 0 ) {
        return false;
    }
    int st = __atomic_load_n( &av_state, __ATOMIC_ACQUIRE );
    if ( st == AVS_STOPPING ) {
        avmsg_free( m );
        return false;
    }
    avq_push( &av_q, m );
    if ( st == AVS_IDLE ) {
        int expect = AVS_IDLE;
        if ( __atomic_compare_exchange_n( &av_state, &expect, AVS_STARTING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
            if ( pthread_create( &av_th, 0, av_main, 0 ) != 0 ) {
                avmsg_freelist( avq_take( &av_q ) );    // (nobody will handle them)
                __atomic_store_n( &av_state, AVS_IDLE, __ATOMIC_RELEASE );
                return false;
            }
            __atomic_store_n( &av_state, AVS_RUNNING, __ATOMIC_RELEASE );
        }
    }
    return true;
}

bool av_flush( unsigned timeout_ms ) {
    if ( !av_running() ) {
        return true;
    }
    avmsg_t* m = avmsg_new( AVM_SYNC );
    if ( m == 0 ) {
        return false;
    }
    uint64_t want = avq_push( &av_q, m ) + 1U;      // (m may be handled and freed right after the push)
    for ( unsigned waited = 0; ; waited += 1U ) {
        if ( __atomic_load_n( &av_synced, __ATOMIC_ACQUIRE ) >= want ) {
            return true;
        }
        if ( waited >= timeout_ms || !av_running() ) {
            return __atomic_load_n( &av_synced, __ATOMIC_ACQUIRE ) >= want;
        }
        struct timespec ts = { 0, 1000000L };
        nanosleep( &ts, 0 );
    }
}

void av_shutdown( void ) {
    int expect = AVS_RUNNING;
    // (a thread that is just being started: wait for it to be running)
    for ( int i=0; i < 1000 && __atomic_load_n( &av_state, __ATOMIC_ACQUIRE ) == AVS_STARTING; ++i ) {
        struct timespec ts = { 0, 1000000L };
        nanosleep( &ts, 0 );
    }
    if ( __atomic_compare_exchange_n( &av_state, &expect, AVS_STOPPING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        pthread_join( av_th, 0 );
        // the thread is gone: this thread is the consumer now (messages posted between its last look and the stop)
        av_handle_list( avq_take( &av_q ) );
        av_audio_close();
        av_video_close();
        __atomic_store_n( &av_state, AVS_IDLE, __ATOMIC_RELEASE );
    }
}

bool av_post_shot( const uint32_t* argb, int w, int h, const char* name ) {
    avmsg_t* m = avmsg_new( AVM_SHOT );
    if ( m == 0 ) {
        return false;
    }
    m->w = w; m->h = h;
    m->len = (size_t) w * (size_t) h * sizeof(uint32_t);
    m->data = malloc( m->len );
    if ( name != 0 ) {
        m->name = strdup( name );
    }
    if ( m->data == 0 || ( name != 0 && m->name == 0 ) ) {
        avmsg_free( m );
        return false;
    }
    memcpy( m->data, argb, m->len );
    return av_post( m );
}

bool av_post_frame( const uint32_t* argb, int w, int h ) {
    avmsg_t* m = avmsg_new( AVM_VIDEO );
    if ( m == 0 ) {
        return false;
    }
    m->w = w; m->h = h;
    m->len = (size_t) w * (size_t) h * sizeof(uint32_t);
    m->data = malloc( m->len );
    if ( m->data == 0 ) {
        avmsg_free( m );
        return false;
    }
    memcpy( m->data, argb, m->len );
    return av_post( m );
}
