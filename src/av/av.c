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
#include <signal.h>
#include <spawn.h>
#include <unistd.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/wait.h>

extern char** environ;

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
static wav_t        av_wav;                         // the audio stream: a WAV file ...
static int          av_pipefd = -1;                 // ... or the pipe into ffmpeg
static pid_t        av_pipepid = 0;
static bool         av_pipeerr = false;
static uint64_t     av_audio_frames = 0;
static int          av_audio_rate = 0;
static int          av_audio_ch = 0;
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

void av_reportf( const char* fmt, ... ) {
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
        av_reportf( "screenshot saved: %s", name );
    } else {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "screenshot %s: can't write the file", name );
    }
}

// -- formats and ffmpeg -------------------------------------------------------------------------------------

typedef struct _av_fmtinfo_t {
    const char* name;
    const char* ext;
    const char* alt;            // another extension / name, or 0
    const char* args[6];        // ffmpeg's output options (codec ...), ending with 0
} av_fmtinfo_t;

static const av_fmtinfo_t av_formats[AVF_N] = {
    { "WAV",  ".wav",  0,      { "-c:a", "pcm_s16le", 0 } },
    { "FLAC", ".flac", 0,      { "-c:a", "flac", 0 } },
    { "OGG",  ".ogg",  "oga",  { "-c:a", "libvorbis", "-q:a", "6", 0 } },
    { "MP3",  ".mp3",  0,      { "-c:a", "libmp3lame", "-q:a", "2", 0 } },
    { "OPUS", ".opus", 0,      { "-c:a", "libopus", "-b:a", "160k", "-ar", "48000" } },  // (Opus knows 48 kHz, not 44.1)
    { "M4A",  ".m4a",  "aac",  { "-c:a", "aac", "-b:a", "192k", 0 } },
};

int av_format_find( const char* name ) {
    if ( name == 0 ) {
        return -1;
    }
    if ( name[0] == '.' ) {
        ++name;
    }
    for ( int i=0; i < AVF_N; ++i ) {
        if ( strcasecmp( name, av_formats[i].name ) == 0 || strcasecmp( name, av_formats[i].ext + 1 ) == 0 ||
             ( av_formats[i].alt != 0 && strcasecmp( name, av_formats[i].alt ) == 0 ) ) {
            return i;
        }
    }
    return -1;
}

const char* av_format_ext( int f ) {
    return f >= 0 && f < AVF_N ? av_formats[f].ext : ".wav";
}

const char* av_format_name( int f ) {
    return f >= 0 && f < AVF_N ? av_formats[f].name : "WAV";
}

bool av_ffmpeg_path( char* buf, size_t size ) {
    buf[0] = '\0';
    const char* env = getenv( "ENGINE1999_FFMPEG" );
    if ( env != 0 && env[0] != '\0' ) {
        if ( strcmp( env, "none" ) == 0 || strcmp( env, "0" ) == 0 ) {
            return false;
        }
        if ( strchr( env, '/' ) != 0 ) {
            if ( access( env, X_OK ) != 0 ) {
                return false;
            }
            snprintf( buf, size, "%s", env );
            return true;
        }
    }
    const char* prog = env != 0 && env[0] != '\0' ? env : "ffmpeg";
    const char* path = getenv( "PATH" );
    if ( path == 0 || path[0] == '\0' ) {
        path = "/usr/local/bin:/usr/bin:/bin";
    }
    while ( *path != '\0' ) {
        const char* e = strchr( path, ':' );
        size_t n = e != 0 ? (size_t)( e - path ) : strlen( path );
        char cand[1200];
        if ( n > 0 && n + strlen( prog ) + 2 < sizeof(cand) ) {
            memcpy( cand, path, n );
            cand[n] = '/';
            strcpy( cand + n + 1, prog );
            if ( access( cand, X_OK ) == 0 ) {
                snprintf( buf, size, "%s", cand );
                return true;
            }
        }
        path += n;
        if ( *path == ':' ) {
            ++path;
        }
    }
    return false;
}

// starts ffmpeg with argv, its standard input a new pipe (returned in *pfd, close-on-exec on our side), its standard output /dev/null, in a
// process group of its own (so a Ctrl+C at the terminal does not stop it) and with the default signal handling; false if it cannot start
static bool av_spawn( char* const* argv, int* pfd, pid_t* ppid ) {
    int fds[2];
    if ( pipe( fds ) != 0 ) {
        return false;
    }
    fcntl( fds[0], F_SETFD, FD_CLOEXEC );           // (the child gets the read end as its fd 0 by dup2(), which clears the flag there)
    fcntl( fds[1], F_SETFD, FD_CLOEXEC );
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init( &fa );
    posix_spawnattr_init( &at );
    posix_spawn_file_actions_adddup2( &fa, fds[0], 0 );
    posix_spawn_file_actions_addopen( &fa, 1, "/dev/null", O_WRONLY, 0 );
    sigset_t none, dflt;
    sigemptyset( &none );
    sigemptyset( &dflt );
    sigaddset( &dflt, SIGPIPE ); sigaddset( &dflt, SIGTERM ); sigaddset( &dflt, SIGINT ); sigaddset( &dflt, SIGHUP );
    posix_spawnattr_setsigmask( &at, &none );
    posix_spawnattr_setsigdefault( &at, &dflt );
    posix_spawnattr_setpgroup( &at, 0 );
    posix_spawnattr_setflags( &at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP );
    pid_t pid = 0;
    int rc = posix_spawn( &pid, argv[0], &fa, &at, argv, environ );
    posix_spawn_file_actions_destroy( &fa );
    posix_spawnattr_destroy( &at );
    close( fds[0] );
    if ( rc != 0 ) {
        close( fds[1] );
        return false;
    }
    *pfd = fds[1];
    *ppid = pid;
    return true;
}

// waits for the child; true when it ended with status 0
static bool av_reap( pid_t pid ) {
    int st = 0;
    pid_t r;
    do {
        r = waitpid( pid, &st, 0 );
    } while ( r < 0 && errno == EINTR );
    if ( r < 0 ) {
        return errno == ECHILD;                     // (somebody else reaped it: SIGCHLD ignored)
    }
    return WIFEXITED( st ) && WEXITSTATUS( st ) == 0;
}

static bool av_write_fd( int fd, const void* data, size_t len ) {
    const uint8_t* p = (const uint8_t*) data;
    while ( len > 0 ) {
        ssize_t n = write( fd, p, len );
        if ( n < 0 ) {
            if ( errno == EINTR ) {
                continue;
            }
            return false;                           // (EPIPE: ffmpeg is gone; SIGPIPE is blocked in this thread)
        }
        p += n; len -= (size_t) n;
    }
    return true;
}

static bool av_little_endian( void ) {
    uint16_t one = 1;
    return *(const uint8_t*) &one == 1;
}

// -- the audio stream (AV thread) ------------------------------------------------------------------------------

static void av_audio_close( void ) {
    if ( !av_audio_open ) {
        return;
    }
    av_audio_open = false;
    uint64_t frames = av_audio_frames;
    int rate = av_audio_rate;
    bool ok;
    if ( av_pipefd >= 0 ) {
        close( av_pipefd );
        av_pipefd = -1;
        ok = av_reap( av_pipepid ) && !av_pipeerr;
        av_pipepid = 0;
    } else {
        ok = wav_close( &av_wav );
    }
    if ( ok ) {
        av_inc( AVC_STREAMS, 1 );
        av_reportf( "audio capture saved: %s (%.1f s)", av_audio_name, rate > 0 ? (double) frames / (double) rate : 0.0 );
    } else {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "audio capture %s: can't write the file%s", av_audio_name, av_pipeerr || frames == 0 ? "" : " (ffmpeg failed)" );
    }
}

// the name with the extension ext instead of its own (or added)
static void av_set_ext( char* name, size_t size, const char* ext ) {
    char* dot = strrchr( name, '.' );
    char* slash = strrchr( name, '/' );
    if ( dot != 0 && dot != name && ( slash == 0 || dot > slash + 1 ) ) {
        *dot = '\0';
    }
    if ( strlen( name ) + strlen( ext ) < size ) {
        strcat( name, ext );
    }
}

static void av_audio_start( const avmsg_t* m ) {
    av_audio_close();
    int fmt = m->format >= 0 && m->format < AVF_N ? m->format : AVF_WAV;
    if ( m->name != 0 && m->name[0] != '\0' ) {
        snprintf( av_audio_name, sizeof(av_audio_name), "%s", m->name );
    } else {
        av_autoname( av_audio_name, sizeof(av_audio_name), "audio", av_format_ext( fmt ), time( 0 ) );
    }
    av_audio_frames = 0;
    av_audio_rate = m->rate;
    av_audio_ch = m->channels;
    av_pipeerr = false;
    if ( m->rate < 1 || m->channels < 1 || m->channels > 8 ) {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "audio capture %s: no audio format", av_audio_name );
        return;
    }
    if ( fmt != AVF_WAV ) {
        char ff[1200];
        if ( av_ffmpeg_path( ff, sizeof(ff) ) ) {
            char rate[16], ch[8];
            snprintf( rate, sizeof(rate), "%d", m->rate );
            snprintf( ch, sizeof(ch), "%d", m->channels );
            char* argv[32];
            int n = 0;
            argv[n++] = ff; argv[n++] = "-hide_banner"; argv[n++] = "-loglevel"; argv[n++] = "error"; argv[n++] = "-y";
            argv[n++] = "-f"; argv[n++] = av_little_endian() ? "f32le" : "f32be"; argv[n++] = "-ar"; argv[n++] = rate; argv[n++] = "-ac"; argv[n++] = ch;
            argv[n++] = "-i"; argv[n++] = "pipe:0";
            for ( int i=0; i < 6 && av_formats[fmt].args[i] != 0; ++i ) {
                argv[n++] = (char*) av_formats[fmt].args[i];
            }
            argv[n++] = av_audio_name;
            argv[n] = 0;
            if ( av_spawn( argv, &av_pipefd, &av_pipepid ) ) {
                av_audio_open = true;
                av_reportf( "audio capture: %s (%s through ffmpeg)", av_audio_name, av_formats[fmt].name );
                return;
            }
            av_reportf( "audio capture: ffmpeg (%s) did not start; writing WAV instead", ff );
        } else {
            av_reportf( "audio capture: no ffmpeg (not in PATH, or ENGINE1999_FFMPEG=none); writing WAV instead of %s", av_formats[fmt].name );
        }
        av_set_ext( av_audio_name, sizeof(av_audio_name), ".wav" );
    }
    if ( !wav_open( &av_wav, av_audio_name, m->rate, m->channels ) ) {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "audio capture %s: can't make the file", av_audio_name );
        return;
    }
    av_audio_open = true;
    av_reportf( "audio capture: %s (WAV)", av_audio_name );
}

static void av_audio_block( const avmsg_t* m ) {
    int ch = av_pipefd >= 0 ? 0 : av_wav.channels;
    if ( !av_audio_open || m->data == 0 ) {
        av_inc( AVC_DROPPED, 1 );
        return;
    }
    if ( av_pipefd >= 0 ) {
        if ( av_pipeerr ) {
            return;
        }
        if ( !av_write_fd( av_pipefd, m->data, m->len ) ) {
            av_pipeerr = true;
            av_reportf( "audio capture %s: ffmpeg stopped taking the sound", av_audio_name );
            return;
        }
        ch = av_audio_ch;
        av_audio_frames += m->len / ( sizeof(float) * (size_t) ch );
        av_inc( AVC_AUDIOFRAMES, m->len / ( sizeof(float) * (size_t) ch ) );
        return;
    }
    size_t fbytes = sizeof(float) * (size_t) ch;
    if ( m->len % fbytes != 0 ) {
        av_inc( AVC_DROPPED, 1 );
        return;
    }
    size_t frames = m->len / fbytes;
    if ( !wav_write( &av_wav, (const float*) m->data, frames ) ) {
        return;                                     // (wav_close() reports it)
    }
    av_audio_frames += frames;
    av_inc( AVC_AUDIOFRAMES, frames );
}

static void av_video_close( void ) {
    if ( !av_video_open ) {
        return;
    }
    av_video_open = false;
    av_inc( AVC_STREAMS, 1 );
    av_reportf( "video capture saved: %s-000001.bmp ... (%" PRIu64 " frames)", av_video_base, av_video_n );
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
        av_reportf( "video capture %s: can't write the file; the capture stops", name );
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
    sigset_t pipeset;                               // a write into a pipe whose reader (ffmpeg) is gone gives EPIPE here instead of ending the program
    sigemptyset( &pipeset );
    sigaddset( &pipeset, SIGPIPE );
    pthread_sigmask( SIG_BLOCK, &pipeset, 0 );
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
        // the thread is gone: this thread is the consumer now (messages posted between its last look and the stop); a write into the
        // pipe of an ffmpeg that is gone must not end the program here either: SIGPIPE is blocked meanwhile and a pending one taken away
        sigset_t pipeset, old;
        sigemptyset( &pipeset );
        sigaddset( &pipeset, SIGPIPE );
        pthread_sigmask( SIG_BLOCK, &pipeset, &old );
        av_handle_list( avq_take( &av_q ) );
        av_audio_close();
        av_video_close();
        struct timespec zero = { 0, 0 };
        while ( sigtimedwait( &pipeset, 0, &zero ) == SIGPIPE ) {
        }
        pthread_sigmask( SIG_SETMASK, &old, 0 );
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
