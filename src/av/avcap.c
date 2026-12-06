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
#define AVCAP_VPOOL 12                      // pooled video frames (12 x 750 KB: 0.4 s of pictures waiting for the encoder; fewer when they are bigger)
#define AVCAP_VPOOLBYTES ( 12U * 640U * 300U * 4U )
#define AVCAP_FPS   30                      // the frame rate of video captures

static int          avcap_rate = 0, avcap_channels = 0, avcap_maxframes = 0;  // atomic words
static int          avcap_format = AVF_WAV;
static int          avcap_astate = CAP_OFF;
static uint64_t     avcap_lost = 0;
static uint64_t     avcap_pending = 0;      // atomic: frames lost since the last block that got through (it carries them: avmsg_t.lost)
static avpool_t     avcap_pool;             // taken from by the audio callback only

static int          avcap_vw = 0, avcap_vh = 0;    // atomic words: the size of the screen's picture (0: no video source)
static int          avcap_vformat = AVV_MP4;
static int          avcap_vstate = CAP_OFF;
static int          avcap_movie = 0;        // the video capture that runs is a movie (its sound is the audio capture that runs)
static unsigned     avcap_vsession = 0;     // + 1 at each begin of a video capture
static uint64_t     avcap_vlost = 0;
static uint64_t     avcap_vlostbase = 0;    // avcap_vlost when the running capture began
static avpool_t*    avcap_vpool = 0;        // taken from by the thread that fills the frames only (replaced by a bigger one when the picture grew; never freed)
static avpool_t* volatile avcap_oldpools[16];   // (the retired ones: kept, frames on their way still point to them; volatile: the stores stay)
static int          avcap_noldpools = 0;
static int          avcap_cw = 0, avcap_chh = 0;   // atomic words: the size of the running video capture's frames
static unsigned     avcap_vseen = 0;        // (the pacing thread's own: the session it paces, the time of its next frame)
static uint64_t     avcap_vnext = 0;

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

// the file name and format of a capture (see avcap.h): video selects the video formats (else the audio formats)
static bool avcap_name( const char* name, int* pfmt, char* out, size_t size, const char* prefix, bool video ) {
    int fmt = *pfmt;
    const char* fext = video ? av_vformat_ext( fmt ) : av_format_ext( fmt );
    if ( name == 0 || name[0] == '\0' ) {
        av_autoname( out, size, prefix, fext, time( 0 ) );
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
        if ( strlen( full ) + strlen( fext ) + 1 > size ) {
            return false;
        }
        size_t lf = strlen( full );
        memcpy( out, full, lf );
        memcpy( out + lf, fext, strlen( fext ) + 1 );
        return true;
    }
    int f = video ? av_vformat_find( dot ) : av_format_find( dot );
    if ( f >= 0 ) {
        *pfmt = f;
    }
    if ( strlen( full ) + 1 > size ) {
        return false;
    }
    snprintf( out, size, "%s", full );
    return true;
}

// the audio pool: made once (by whichever thread begins first; the starting state keeps others out), never freed
static bool avcap_audio_pool( int ch, int maxf ) {
    if ( avcap_pool.count == 0 ) {
        size_t cap = sizeof(float) * (size_t) ch * (size_t)( maxf > 256 ? maxf : 2048 );
        if ( !avpool_fill( &avcap_pool, AVCAP_POOL, cap ) && avcap_pool.count == 0 ) {
            return false;
        }
    }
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
    if ( !avcap_name( name, &fmt, fn, sizeof(fn), "audio", false ) ) {
        __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
        *err = "Illegal argument (file name)";
        return false;
    }
    if ( !avcap_audio_pool( ch, maxf ) ) {
        __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
        *err = "Out of memory";
        return false;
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
    __atomic_store_n( &avcap_pending, 0U, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_astate, CAP_ON, __ATOMIC_RELEASE );
    return true;
}

bool avcap_audio_end( void ) {
    if ( __atomic_load_n( &avcap_movie, __ATOMIC_ACQUIRE ) ) {
        return avcap_video_end();                   // (a movie's sound ends with its picture)
    }
    int expect = CAP_ON;
    if ( !__atomic_compare_exchange_n( &avcap_astate, &expect, CAP_STOPPING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        return false;
    }
    av_post( avmsg_new( AVM_AUDIO_CLOSE ) );
    __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
    return true;
}

void avcap_audio_feed( const float* samples, int frames, uint64_t t ) {
    if ( __atomic_load_n( &avcap_astate, __ATOMIC_ACQUIRE ) != CAP_ON || frames <= 0 ) {
        return;
    }
    int ch = __atomic_load_n( &avcap_channels, __ATOMIC_ACQUIRE ), rate = __atomic_load_n( &avcap_rate, __ATOMIC_ACQUIRE );
    size_t fbytes = sizeof(float) * (size_t)( ch > 0 ? ch : 1 );
    size_t per = avcap_pool.cap / fbytes;
    if ( per == 0 ) {
        return;
    }
    uint64_t done = 0;
    while ( frames > 0 ) {
        size_t n = (size_t) frames < per ? (size_t) frames : per;
        avmsg_t* m = avpool_get( &avcap_pool, AVM_AUDIO );
        if ( m == 0 ) {
            __atomic_add_fetch( &avcap_lost, (uint64_t) frames, __ATOMIC_ACQ_REL );
            __atomic_add_fetch( &avcap_pending, (uint64_t) frames, __ATOMIC_ACQ_REL );
            return;
        }
        m->lost = __atomic_exchange_n( &avcap_pending, 0U, __ATOMIC_ACQ_REL );     // (the AV thread puts as much silence before it)
        if ( t != 0 && rate > 0 ) {
            m->mt = t + done * UINT64_C(1000000000) / (uint64_t) rate;    // (the time of the piece's first sample; m->t stays the posting time)
        }
        m->len = n * fbytes;
        memcpy( m->data, samples, m->len );
        av_post( m );
        samples += n * (size_t) ( ch > 0 ? ch : 1 );
        frames -= (int) n;
        done += n;
    }
}

// -- video ---------------------------------------------------------------------------------------------------

void avcap_set_video_source( int w, int h ) {
    __atomic_store_n( &avcap_vh, h, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_vw, w, __ATOMIC_RELEASE );
}

bool avcap_set_video_format( const char* name, const char** err ) {
    int f = av_vformat_find( name );
    if ( f < 0 ) {
        *err = "Unknown video format (MP4, MKV, WEBM, BMP)";
        return false;
    }
    __atomic_store_n( &avcap_vformat, f, __ATOMIC_RELEASE );
    return true;
}

int avcap_video_format( void ) {
    return __atomic_load_n( &avcap_vformat, __ATOMIC_ACQUIRE );
}

bool avcap_video_active( void ) {
    return __atomic_load_n( &avcap_vstate, __ATOMIC_ACQUIRE ) == CAP_ON;
}

bool avcap_movie_active( void ) {
    return avcap_video_active() && __atomic_load_n( &avcap_movie, __ATOMIC_ACQUIRE ) != 0;
}

uint64_t avcap_video_lost( void ) {
    return __atomic_load_n( &avcap_vlost, __ATOMIC_ACQUIRE );
}

// the frame pool: made at the first video capture; a capture with bigger frames (the console's terminal grew) replaces it by a bigger one. The
// old one is retired (avq.h); its frames that are still on their way are freed when they come back. The video state is "starting" here, so no
// frame is taken meanwhile.
static bool avcap_video_pool( size_t frame ) {
    avpool_t* p = __atomic_load_n( &avcap_vpool, __ATOMIC_ACQUIRE );
    if ( p != 0 && p->cap >= frame ) {
        return true;
    }
    avpool_t* np = (avpool_t*) calloc( 1U, sizeof(avpool_t) );
    int n = (int)( AVCAP_VPOOLBYTES / frame );
    n = n < 4 ? 4 : n > AVCAP_VPOOL ? AVCAP_VPOOL : n;
    if ( np == 0 || ( !avpool_fill( np, n, frame ) && np->count == 0 ) ) {
        free( np );
        return false;
    }
    __atomic_store_n( &avcap_vpool, np, __ATOMIC_RELEASE );
    if ( p != 0 ) {
        avpool_retire( p );
        if ( avcap_noldpools < 16 ) {
            avcap_oldpools[avcap_noldpools++] = p;
        }
    }
    return true;
}

bool avcap_video_begin( const char* name, bool audio, char* used, size_t usedsize, const char** err ) {
    int w = __atomic_load_n( &avcap_vw, __ATOMIC_ACQUIRE ), h = __atomic_load_n( &avcap_vh, __ATOMIC_ACQUIRE );
    int rate = __atomic_load_n( &avcap_rate, __ATOMIC_ACQUIRE ), ch = __atomic_load_n( &avcap_channels, __ATOMIC_ACQUIRE );
    int maxf = __atomic_load_n( &avcap_maxframes, __ATOMIC_ACQUIRE );
    if ( w <= 0 || h <= 0 ) {
        *err = "No video source";
        return false;
    }
    if ( audio && ( rate <= 0 || ch <= 0 ) ) {
        *err = "No audio device";
        return false;
    }
    int expect = CAP_OFF;
    if ( audio && !__atomic_compare_exchange_n( &avcap_astate, &expect, CAP_STARTING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        *err = "An audio capture is running";
        return false;
    }
    expect = CAP_OFF;
    if ( !__atomic_compare_exchange_n( &avcap_vstate, &expect, CAP_STARTING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        if ( audio ) {
            __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
        }
        *err = "A video capture is running";
        return false;
    }
    int fmt = avcap_video_format();
    char fn[1100];
    const char* fail = 0;
    size_t frame = sizeof(uint32_t) * (size_t) w * (size_t) h;
    if ( !avcap_name( name, &fmt, fn, sizeof(fn), audio ? "movie" : "video", true ) ) {
        fail = "Illegal argument (file name)";
    } else if ( !avcap_video_pool( frame ) || ( audio && !avcap_audio_pool( ch, maxf ) ) ) {
        fail = "Out of memory";
    }
    avmsg_t* m = fail == 0 ? avmsg_new( AVM_VIDEO_OPEN ) : 0;
    if ( m != 0 ) {
        m->name = strdup( fn );
        m->w = w; m->h = h; m->fps = AVCAP_FPS; m->format = fmt;
        if ( audio ) {
            m->rate = rate; m->channels = ch;
        }
    }
    if ( fail == 0 && ( m == 0 || m->name == 0 || !av_post( m ) ) ) {
        if ( m != 0 && m->name == 0 ) {
            avmsg_free( m );
        }
        fail = "Out of memory";
    }
    if ( fail != 0 ) {
        __atomic_store_n( &avcap_vstate, CAP_OFF, __ATOMIC_RELEASE );
        if ( audio ) {
            __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
        }
        *err = fail;
        return false;
    }
    if ( used != 0 && usedsize > 0 ) {
        snprintf( used, usedsize, "%s", fn );
    }
    __atomic_store_n( &avcap_movie, audio ? 1 : 0, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_cw, w, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_chh, h, __ATOMIC_RELEASE );
    __atomic_store_n( &avcap_vlostbase, __atomic_load_n( &avcap_vlost, __ATOMIC_ACQUIRE ), __ATOMIC_RELEASE );
    __atomic_add_fetch( &avcap_vsession, 1U, __ATOMIC_ACQ_REL );
    // on only now: every frame and block has a timestamp after the one of the AVM_VIDEO_OPEN
    if ( audio ) {
        __atomic_store_n( &avcap_pending, 0U, __ATOMIC_RELEASE );
        __atomic_store_n( &avcap_astate, CAP_ON, __ATOMIC_RELEASE );
    }
    __atomic_store_n( &avcap_vstate, CAP_ON, __ATOMIC_RELEASE );
    return true;
}

bool avcap_video_end( void ) {
    int expect = CAP_ON;
    if ( !__atomic_compare_exchange_n( &avcap_vstate, &expect, CAP_STOPPING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) {
        return false;
    }
    bool movie = __atomic_load_n( &avcap_movie, __ATOMIC_ACQUIRE ) != 0;
    if ( movie ) {
        __atomic_store_n( &avcap_astate, CAP_STOPPING, __ATOMIC_RELEASE );
    }
    avmsg_t* cm = avmsg_new( AVM_VIDEO_CLOSE );
    if ( cm != 0 ) {
        cm->lost = __atomic_load_n( &avcap_vlost, __ATOMIC_ACQUIRE ) - __atomic_load_n( &avcap_vlostbase, __ATOMIC_ACQUIRE );
    }
    av_post( cm );
    __atomic_store_n( &avcap_movie, 0, __ATOMIC_RELEASE );
    if ( movie ) {
        __atomic_store_n( &avcap_astate, CAP_OFF, __ATOMIC_RELEASE );
    }
    __atomic_store_n( &avcap_vstate, CAP_OFF, __ATOMIC_RELEASE );
    return true;
}

bool avcap_video_due( bool* first ) {
    *first = false;
    if ( __atomic_load_n( &avcap_vstate, __ATOMIC_ACQUIRE ) != CAP_ON ) {
        return false;
    }
    uint64_t now = avq_now(), period = UINT64_C(1000000000) / AVCAP_FPS;
    unsigned ses = __atomic_load_n( &avcap_vsession, __ATOMIC_ACQUIRE );
    if ( ses != avcap_vseen ) {
        avcap_vseen = ses;
        avcap_vnext = now;
        *first = true;
    }
    if ( now < avcap_vnext ) {
        return false;
    }
    avcap_vnext += period;
    if ( avcap_vnext <= now ) {
        avcap_vnext = now + period;                 // (more than a frame late: no catching up)
    }
    return true;
}

void avcap_video_dropped( uint64_t n ) {
    __atomic_add_fetch( &avcap_vlost, n, __ATOMIC_ACQ_REL );
}

avmsg_t* avcap_video_take( void ) {
    int w = __atomic_load_n( &avcap_cw, __ATOMIC_ACQUIRE ), h = __atomic_load_n( &avcap_chh, __ATOMIC_ACQUIRE );
    size_t len = sizeof(uint32_t) * (size_t) w * (size_t) h;
    avpool_t* p = __atomic_load_n( &avcap_vpool, __ATOMIC_ACQUIRE );
    if ( w <= 0 || h <= 0 || p == 0 || p->cap < len ) {
        return 0;
    }
    avmsg_t* m = avpool_get( p, AVM_VIDEO );
    if ( m == 0 ) {
        av_stat_add( AVST_VPOOL, 1 );
        __atomic_add_fetch( &avcap_vlost, 1U, __ATOMIC_ACQ_REL );
        return 0;
    }
    m->w = w; m->h = h; m->len = len;
    return m;
}

void avcap_video_post( avmsg_t* m ) {
    av_post( m );
}
