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

#include "avcap.h"
#include "av.h"
#include <unistd.h>

enum { CAP_OFF = 0, CAP_STARTING, CAP_ON, CAP_STOPPING };

#define AVCAP_POOL  64                      // pooled audio messages (64 x 2048 frames is about 3 s of sound waiting for the disk)

static int          avcap_rate = 0, avcap_channels = 0, avcap_maxframes = 0;  // atomic words
static int          avcap_format = AVF_WAV;
static int          avcap_astate = CAP_OFF;
static uint64_t     avcap_lost = 0;
static avpool_t     avcap_pool;             // taken from by the audio callback only

void avcap_set_audio_source( int rate, int channels, int maxframes ) {
    __atomic_store_n( &avcap_maxframes, maxframes, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_channels, channels, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_rate, rate, __ATOMIC_RELEASE );
}

bool avcap_set_audio_format( const char* name, const char** err ) {
    int f = av_format_find( name );
    if ( f < 0 ) {
        *err = "Unknown audio format (WAV, FLAC, OGG, MP3, OPUS, M4A)";
        return false;
    }
    __atomic_store_n( &avcap_format, f, __ATOMIC_RELEASE );
    return true;
}

int avcap_audio_format( void ) {
    return __atomic_load_n( &avcap_format, __ATOMIC_ACQUIRE );
}

bool avcap_audio_active( void ) {
    return __atomic_load_n( &avcap_astate, __ATOMIC_ACQUIRE ) == CAP_ON;
}

uint64_t avcap_audio_lost( void ) {
    return __atomic_load_n( &avcap_lost, __ATOMIC_ACQUIRE );
}

// the file name and format of a capture (see avcap.h)
static bool avcap_name( const char* name, int* pfmt, char* out, size_t size ) {
    int fmt = *pfmt;
    if ( name == 0 || name[0] == '\0' ) {
        av_autoname( out, size, "audio", av_format_ext( fmt ), time( 0 ) );
        return true;
    }
    char full[1100];
    if ( name[0] != '/' ) {
        char cwd[900];
        if ( getcwd( cwd, sizeof(cwd) ) == 0 || strlen( cwd ) + strlen( name ) + 2 > sizeof(full) ) {
            return false;
        }
        size_t lc = strlen( cwd ), ln = strlen( name );
        memcpy( full, cwd, lc );
        full[lc] = '/';
        memcpy( full + lc + 1, name, ln + 1 );
    } else if ( strlen( name ) + 1 > sizeof(full) ) {
        return false;
    } else {
        snprintf( full, sizeof(full), "%s", name );
    }
    const char* base = strrchr( full, '/' );
    base = base != 0 ? base + 1 : full;
    const char* dot = strrchr( base, '.' );
    if ( dot == 0 || dot == base ) {
        if ( strlen( full ) + strlen( av_format_ext( fmt ) ) + 1 > size ) {
            return false;
        }
        snprintf( out, size, "%s%s", full, av_format_ext( fmt ) );
        return true;
    }
    int f = av_format_find( dot );
    if ( f >= 0 ) {
        *pfmt = f;
    }
    if ( strlen( full ) + 1 > size ) {
        return false;
    }
    snprintf( out, size, "%s", full );
    return true;
}

bool avcap_audio_begin( const char* name, char* used, size_t usedsize, const char** err ) {
    int rate = __atomic_load_n( &avcap_rate, __ATOMIC_ACQUIRE ), ch = __atomic_load_n( &avcap_channels, __ATOMIC_ACQUIRE );
    int maxf = __atomic_load_n( &avcap_maxframes, __ATOMIC_ACQUIRE );
    if ( rate <= 0 || ch <= 0 ) {
        *err = "No audio device";
        return false;
    }
    int expect = CAP_OFF;
    if ( !__atomic_compare_exchange_n( &avcap_astate, &expect, CAP_STARTING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        *err = "An audio capture is running";
        return false;
    }
    int fmt = avcap_audio_format();
    char fn[1100];
    if ( !avcap_name( name, &fmt, fn, sizeof(fn) ) ) {
        __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
        *err = "Illegal argument (file name)";
        return false;
    }
    // the pool: made once (by whichever thread begins first; the starting state keeps others out), never freed
    if ( avcap_pool.count == 0 ) {
        size_t cap = sizeof(float) * (size_t) ch * (size_t)( maxf > 256 ? maxf : 2048 );
        if ( !avpool_fill( &avcap_pool, AVCAP_POOL, cap ) && avcap_pool.count == 0 ) {
            __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
            *err = "Out of memory";
            return false;
        }
    }
    avmsg_t* m = avmsg_new( AVM_AUDIO_OPEN );
    if ( m != 0 ) {
        m->name = strdup( fn );
        m->rate = rate; m->channels = ch; m->format = fmt;
    }
    if ( m == 0 || m->name == 0 || !av_post( m ) ) {
        if ( m != 0 && m->name == 0 ) {
            avmsg_free( m );
        }
        __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
        *err = "Out of memory";
        return false;
    }
    if ( used != 0 && usedsize > 0 ) {
        snprintf( used, usedsize, "%s", fn );
    }
    // on only now: every block of the callback has a timestamp after the one of the AVM_AUDIO_OPEN (it is taken after the state is read)
    __atomic_store_n( &avcap_astate, CAP_ON, __ATOMIC_RELEASE );
    return true;
}

bool avcap_audio_end( void ) {
    int expect = CAP_ON;
    if ( !__atomic_compare_exchange_n( &avcap_astate, &expect, CAP_STOPPING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        return false;
    }
    av_post( avmsg_new( AVM_AUDIO_CLOSE ) );
    __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
    return true;
}

void avcap_audio_feed( const float* samples, int frames ) {
    if ( __atomic_load_n( &avcap_astate, __ATOMIC_ACQUIRE ) != CAP_ON || frames <= 0 ) {
        return;
    }
    int ch = __atomic_load_n( &avcap_channels, __ATOMIC_ACQUIRE );
    size_t fbytes = sizeof(float) * (size_t)( ch > 0 ? ch : 1 );
    size_t per = avcap_pool.cap / fbytes;
    if ( per == 0 ) {
        return;
    }
    while ( frames > 0 ) {
        size_t n = (size_t) frames < per ? (size_t) frames : per;
        avmsg_t* m = avpool_get( &avcap_pool, AVM_AUDIO );
        if ( m == 0 ) {
            __atomic_add_fetch( &avcap_lost, (uint64_t) frames, __ATOMIC_ACQ_REL );
            return;
        }
        m->len = n * fbytes;
        memcpy( m->data, samples, m->len );
        av_post( m );
        samples += n * (size_t) ( ch > 0 ? ch : 1 );
        frames -= (int) n;
    }
}
