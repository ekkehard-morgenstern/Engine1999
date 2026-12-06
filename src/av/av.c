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
#include <sys/resource.h>
#include <dirent.h>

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

// the AV thread's own (the streams: below)
static wav_t        av_wav;                         // the audio stream's WAV file

uint64_t av_count( av_counter_t c ) {
    return (unsigned) c < AVC_N ? __atomic_load_n( &av_counters[c], __ATOMIC_ACQUIRE ) : 0;
}

static void av_inc( av_counter_t c, uint64_t n ) {
    __atomic_add_fetch( &av_counters[c], n, __ATOMIC_ACQ_REL );
}

static uint64_t     av_stats[AVST_N];               // atomic words (av_stat_add(); the maxima are taken back to 0 by the log)

void av_stat_add( av_stat_t k, uint64_t n ) {
    if ( (unsigned) k < AVST_N ) {
        __atomic_add_fetch( &av_stats[k], n, __ATOMIC_RELAXED );
    }
}

void av_stat_max( av_stat_t k, uint64_t v ) {
    if ( (unsigned) k >= AVST_N ) {
        return;
    }
    uint64_t o = __atomic_load_n( &av_stats[k], __ATOMIC_RELAXED );
    while ( v > o && !__atomic_compare_exchange_n( &av_stats[k], &o, v, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED ) ) {
    }
}

uint64_t av_stat( av_stat_t k ) {
    return (unsigned) k < AVST_N ? __atomic_load_n( &av_stats[k], __ATOMIC_RELAXED ) : 0;
}

static uint64_t     av_lag = AV_MAXLAG_DEFAULT;    // atomic word (av_set_maxlag())

void av_set_maxlag( uint64_t ns ) {
    __atomic_store_n( &av_lag, ns, __ATOMIC_RELEASE );
}

uint64_t av_maxlag( void ) {
    return __atomic_load_n( &av_lag, __ATOMIC_ACQUIRE );
}

bool av_late( uint64_t t ) {
    uint64_t lag = av_maxlag();
    return lag > 0 && avq_now() > t + lag;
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

// starts ffmpeg with argv; its standard input (and with nin 2 its file descriptor 3) are new pipes whose writing ends go to fds[] (close-on-exec
// on our side), its standard output /dev/null; in a process group of its own (so a Ctrl+C at the terminal does not stop it) and with the
// default signal handling; false if it cannot start
static bool av_spawn( char* const* argv, int* fds, int nin, pid_t* ppid ) {
    int p[2][2] = { { -1, -1 }, { -1, -1 } };
    for ( int i=0; i < nin; ++i ) {
        if ( pipe( p[i] ) != 0 ) {
            for ( int j=0; j < i; ++j ) {
                close( p[j][0] ); close( p[j][1] );
            }
            return false;
        }
        // (the child gets the reading ends as its fd 0 / 3 by dup2(), which clears the flag there; a reading end that is 0 or 3 already
        // would keep it, so it is moved above them)
        if ( p[i][0] <= 3 ) {
            int r = fcntl( p[i][0], F_DUPFD, 10 );
            if ( r >= 0 ) {
                close( p[i][0] );
                p[i][0] = r;
            }
        }
        fcntl( p[i][0], F_SETFD, FD_CLOEXEC );
        fcntl( p[i][1], F_SETFD, FD_CLOEXEC );
    }
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init( &fa );
    posix_spawnattr_init( &at );
    posix_spawn_file_actions_adddup2( &fa, p[0][0], 0 );
    if ( nin > 1 ) {
        posix_spawn_file_actions_adddup2( &fa, p[1][0], 3 );
    }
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
    for ( int i=0; i < nin; ++i ) {
        close( p[i][0] );
        if ( rc != 0 ) {
            close( p[i][1] );
        } else {
            fds[i] = p[i][1];
        }
    }
    if ( rc != 0 ) {
        return false;
    }
    setpriority( PRIO_PROCESS, (id_t) pid, 10 );   // (the encoder yields to the Engine's threads: the game keeps its frame rate, the encoder catches up later)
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

// -- the feeders: one thread per pipe into ffmpeg -------------------------------------------------------------
// A write into a pipe blocks while ffmpeg is busy; the AV thread must never wait for that (a movie's ffmpeg reads its two pipes when it wants:
// one blocked writer would stall the other pipe and ffmpeg could wait for it forever). So each pipe has a thread of its own with its own queue
// (an avq_t: the AV thread pushes, the feeder takes); the AV thread hands it the messages to write and the feeder frees them. Pooled messages go
// back to their pool from there, so a feeder that falls behind empties the producers' pools and the producers drop (they never wait).

typedef struct _av_feeder_t {
    int         fd;             // the pipe's writing end (the feeder closes it when it ends)
    avq_t       q;
    pthread_t   th;
    bool        on;             // (AV thread) the feeder runs
    int         stop;           // atomic: no more messages come
    int         err;            // atomic: a write failed (ffmpeg is gone)
    uint64_t    ord;            // (AV thread) the order of the messages handed over (their t in the feeder's queue)
    bool        video;          // (set before the start) it feeds the picture: counted for the capture log (AVST_FEDDONE)
} av_feeder_t;

static void* av_feeder_main( void* arg ) {
    av_feeder_t* f = (av_feeder_t*) arg;
    sigset_t pipeset;
    sigemptyset( &pipeset );
    sigaddset( &pipeset, SIGPIPE );
    pthread_sigmask( SIG_BLOCK, &pipeset, 0 );
    for (;;) {
        int stop = __atomic_load_n( &f->stop, __ATOMIC_ACQUIRE );      // (read before the take: everything handed over before the stop is in the list)
        avmsg_t* l = avq_take( &f->q );
        if ( l == 0 ) {
            if ( stop ) {
                break;
            }
            struct timespec ts = { 0, 2000000L };
            nanosleep( &ts, 0 );
            continue;
        }
        while ( l != 0 ) {
            avmsg_t* n = l->next;
            int reps = l->repeat > 0 ? l->repeat : 1;
            for ( int r=0; r < reps && !__atomic_load_n( &f->err, __ATOMIC_ACQUIRE ); ++r ) {
                if ( !av_write_fd( f->fd, l->data, l->len ) ) {
                    __atomic_store_n( &f->err, 1, __ATOMIC_RELEASE );
                }
            }
            if ( f->video ) {
                av_stat_add( AVST_FEDDONE, 1 );
            }
            avmsg_free( l );
            l = n;
        }
    }
    close( f->fd );
    return 0;
}

static bool av_feeder_start( av_feeder_t* f, int fd, bool video ) {
    memset( f, 0, sizeof(*f) );
    f->fd = fd;
    f->video = video;
    avq_init( &f->q );
    if ( pthread_create( &f->th, 0, av_feeder_main, f ) != 0 ) {
        close( fd );
        return false;
    }
    f->on = true;
    return true;
}

// hands m to the feeder (which frees it); m is freed here if the feeder does not run
static void av_feeder_give( av_feeder_t* f, avmsg_t* m ) {
    if ( !f->on ) {
        avmsg_free( m );
        return;
    }
    m->t = ++f->ord;
    avq_push( &f->q, m );
}

static bool av_feeder_failed( av_feeder_t* f ) {
    return f->on && __atomic_load_n( &f->err, __ATOMIC_ACQUIRE ) != 0;
}

// the feeder writes what it has, closes its pipe and ends; false if a write failed
static bool av_feeder_end( av_feeder_t* f ) {
    if ( !f->on ) {
        return true;
    }
    __atomic_store_n( &f->stop, 1, __ATOMIC_RELEASE );
    pthread_join( f->th, 0 );
    f->on = false;
    return __atomic_load_n( &f->err, __ATOMIC_ACQUIRE ) == 0;
}

// -- the audio stream (AV thread) ------------------------------------------------------------------------------
// An audio stream goes into a WAV file, into the feeder of its own ffmpeg, or (in a movie) into the movie's second feeder. Its time is kept true:
// blocks that were lost (the producer's pool was empty) are filled with silence, and a movie's sound starts with the silence from the opening
// of the movie until its first block is heard (the block's time plus the device's delay), so picture and sound stay together.

enum { AS_NONE = 0, AS_WAV, AS_PIPE };

static int          av_asink = AS_NONE;
static av_feeder_t  av_afeed;
static pid_t        av_apid = 0;                    // the audio stream's own ffmpeg (0: none, or the movie's)
static bool         av_audio_open = false;
static bool         av_audio_movie = false;         // a part of the movie (av_video_close() ends it)
static bool         av_audio_err = false;
static int          av_audio_rate = 0;
static int          av_audio_ch = 0;
static uint64_t     av_audio_delay = 0;             // ns
static uint64_t     av_audio_t0 = 0;                // movie: the time of the opening (0: no padding at the start)
static uint64_t     av_audio_t1 = 0;                // the time of the first block (0: none yet)
static uint64_t     av_audio_frames = 0;            // frames in the file (silence included)
static uint64_t     av_audio_first = 0;             // av_audio_frames at the first block (the silence before it)
static uint64_t     av_audio_pad = 0;               // frames of silence filled in for lost blocks
static char         av_audio_name[1100];

#define AV_MAXPAD   ( 600U )                        // seconds: a longer gap is not filled (a clock jump, a suspended machine)

// writes frames of silence into the stream
static void av_audio_silence( uint64_t frames ) {
    while ( frames > 0 ) {
        size_t n = frames > (uint64_t) av_audio_rate ? (size_t) av_audio_rate : (size_t) frames;     // (at most 1 s a block)
        size_t len = n * (size_t) av_audio_ch * sizeof(float);
        if ( av_asink == AS_WAV ) {
            float zero[1024];
            memset( zero, 0, sizeof(zero) );
            size_t per = sizeof(zero) / ( sizeof(float) * (size_t) av_audio_ch ), left = n;
            while ( left > 0 ) {
                size_t k = left < per ? left : per;
                if ( !wav_write( &av_wav, zero, k ) ) {
                    return;
                }
                left -= k;
            }
        } else if ( av_asink == AS_PIPE ) {
            avmsg_t* m = avmsg_new( AVM_AUDIO );
            if ( m == 0 || ( m->data = calloc( 1U, len ) ) == 0 ) {
                avmsg_free( m );
                return;
            }
            m->len = len;
            av_feeder_give( &av_afeed, m );
        }
        av_audio_frames += n;
        frames -= n;
    }
}

static uint64_t av_ns_to_frames( uint64_t ns, int rate ) {
    return ns / UINT64_C(1000000000) * (uint64_t) rate + ns % UINT64_C(1000000000) * (uint64_t) rate / UINT64_C(1000000000);
}

// closes the stream's file; true when it was written
static bool av_audio_finish( void ) {
    bool ok;
    if ( av_asink == AS_PIPE ) {
        ok = av_feeder_end( &av_afeed ) && !av_audio_err;
        if ( av_apid > 0 ) {
            ok = av_reap( av_apid ) && ok;
            av_apid = 0;
        }
    } else if ( av_asink == AS_WAV ) {
        ok = wav_close( &av_wav );
    } else {
        ok = false;
    }
    av_asink = AS_NONE;
    av_audio_open = false;
    return ok;
}

static void av_audio_close( void ) {
    if ( !av_audio_open || av_audio_movie ) {
        return;                                     // (a movie's sound ends with its picture: av_video_close())
    }
    uint64_t frames = av_audio_frames, pad = av_audio_pad;
    int rate = av_audio_rate;
    bool piped = av_asink == AS_PIPE;
    if ( av_audio_finish() ) {
        av_inc( AVC_STREAMS, 1 );
        char extra[100] = "";
        if ( pad > 0 && rate > 0 ) {
            snprintf( extra, sizeof(extra), "; %.1f s of lost sound filled with silence", (double) pad / (double) rate );
        }
        av_reportf( "audio capture saved: %s (%.1f s%s)", av_audio_name, rate > 0 ? (double) frames / (double) rate : 0.0, extra );
    } else {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "audio capture %s: can't write the file%s", av_audio_name, piped ? " (ffmpeg failed)" : "" );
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

// the state of a new stream (the sink is set by the caller)
static void av_audio_reset( const avmsg_t* m, bool movie ) {
    av_audio_frames = 0; av_audio_first = 0; av_audio_pad = 0; av_audio_t1 = 0;
    av_audio_t0 = movie ? m->t : 0;
    av_audio_rate = m->rate;
    av_audio_ch = m->channels;
    av_audio_delay = m->delay;
    av_audio_err = false;
    av_audio_movie = movie;
}

static void av_audio_args( char** argv, int* pn, char* rate, size_t rsz, char* ch, size_t csz, const avmsg_t* m, const char* pipename ) {
    int n = *pn;
    snprintf( rate, rsz, "%d", m->rate );
    snprintf( ch, csz, "%d", m->channels );
    argv[n++] = "-thread_queue_size"; argv[n++] = "64";
    argv[n++] = "-f"; argv[n++] = av_little_endian() ? "f32le" : "f32be"; argv[n++] = "-ar"; argv[n++] = rate; argv[n++] = "-ac"; argv[n++] = ch;
    argv[n++] = "-i"; argv[n++] = (char*) pipename;
    *pn = n;
}

static void av_audio_start( const avmsg_t* m ) {
    av_audio_close();
    if ( av_audio_open ) {
        av_inc( AVC_DROPPED, 1 );
        av_reportf( "audio capture: a movie capture is running" );
        return;
    }
    int fmt = m->format >= 0 && m->format < AVF_N ? m->format : AVF_WAV;
    if ( m->name != 0 && m->name[0] != '\0' ) {
        snprintf( av_audio_name, sizeof(av_audio_name), "%s", m->name );
    } else {
        av_autoname( av_audio_name, sizeof(av_audio_name), "audio", av_format_ext( fmt ), time( 0 ) );
    }
    av_audio_reset( m, false );
    if ( m->rate < 1 || m->channels < 1 || m->channels > 8 ) {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "audio capture %s: no audio format", av_audio_name );
        return;
    }
    if ( fmt != AVF_WAV ) {
        char ff[1200];
        if ( av_ffmpeg_path( ff, sizeof(ff) ) ) {
            char rate[16], ch[8];
            char* argv[40];
            int n = 0, fd = -1;
            argv[n++] = ff; argv[n++] = "-hide_banner"; argv[n++] = "-loglevel"; argv[n++] = "error"; argv[n++] = "-y";
            av_audio_args( argv, &n, rate, sizeof(rate), ch, sizeof(ch), m, "pipe:0" );
            for ( int i=0; i < 6 && av_formats[fmt].args[i] != 0; ++i ) {
                argv[n++] = (char*) av_formats[fmt].args[i];
            }
            argv[n++] = av_audio_name;
            argv[n] = 0;
            if ( av_spawn( argv, &fd, 1, &av_apid ) ) {
                if ( av_feeder_start( &av_afeed, fd, false ) ) {
                    av_asink = AS_PIPE;
                    av_audio_open = true;
                    av_reportf( "audio capture: %s (%s through ffmpeg)", av_audio_name, av_formats[fmt].name );
                    return;
                }
                av_reap( av_apid );
                av_apid = 0;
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
    av_asink = AS_WAV;
    av_audio_open = true;
    av_reportf( "audio capture: %s (WAV)", av_audio_name );
}

// takes m (true) or leaves it to the caller (false: it frees it)
static bool av_audio_block( avmsg_t* m ) {
    size_t fbytes = sizeof(float) * (size_t)( av_audio_ch > 0 ? av_audio_ch : 1 );
    if ( !av_audio_open || m->data == 0 || m->len % fbytes != 0 ) {
        av_inc( AVC_DROPPED, 1 );
        return false;
    }
    size_t frames = m->len / fbytes;
    uint64_t rate = (uint64_t) av_audio_rate;
    uint64_t mt = ( m->mt != 0 ? m->mt : m->t ) + av_audio_delay;          // when it sounds
    // the time: a movie's sound starts with its picture (silence before the first block, or the part of it before the opening left out),
    // and lost blocks are filled with silence
    if ( av_audio_t1 == 0 ) {
        if ( av_audio_t0 != 0 && mt < av_audio_t0 ) {
            size_t cut = (size_t) av_ns_to_frames( av_audio_t0 - mt, av_audio_rate );
            if ( cut >= frames ) {
                return false;                       // (all of it before the opening)
            }
            memmove( m->data, (uint8_t*) m->data + cut * fbytes, ( frames - cut ) * fbytes );
            frames -= cut;
            m->len = frames * fbytes;
            mt = av_audio_t0;
        }
        av_audio_t1 = mt != 0 ? mt : 1U;
        if ( av_audio_t0 != 0 && mt > av_audio_t0 ) {
            uint64_t ns = mt - av_audio_t0;
            if ( ns < (uint64_t) AV_MAXPAD * UINT64_C(1000000000) ) {
                av_audio_silence( av_ns_to_frames( ns, av_audio_rate ) );
            }
        }
        av_audio_first = av_audio_frames;
    } else {
        if ( m->lost > 0 && m->lost < (uint64_t) AV_MAXPAD * rate ) {     // (lost right before it, as the producer counted: exactly as much silence)
            av_audio_pad += m->lost;
            av_audio_silence( m->lost );
        }
    }
    if ( av_audio_t1 != 0 && mt > av_audio_t1 && av_audio_frames != av_audio_first ) {
        uint64_t have = av_audio_frames - av_audio_first;                   // frames since the first block
        uint64_t due = av_ns_to_frames( mt - av_audio_t1, av_audio_rate );  // where this block belongs
        uint64_t slack = rate / 10U > 3U * frames ? rate / 10U : 3U * frames;  // (the callback's own jitter: 0.1 s or three blocks)
        if ( due > have + slack && due - have < (uint64_t) AV_MAXPAD * rate ) {
            av_audio_pad += due - have;
            av_audio_silence( due - have );
        }
    }
    if ( av_late( m->t ) ) {                        // (too late: as much silence instead, the stream keeps its time)
        av_inc( AVC_DROPPED, 1 );
        av_audio_pad += frames;
        av_audio_silence( frames );
        return false;
    }
    if ( av_asink == AS_PIPE ) {
        if ( av_feeder_failed( &av_afeed ) ) {
            if ( !av_audio_err ) {
                av_audio_err = true;
                av_reportf( "%s capture %s: ffmpeg stopped taking the sound", av_audio_movie ? "movie" : "audio", av_audio_name );
            }
            return false;
        }
        av_audio_frames += frames;
        av_inc( AVC_AUDIOFRAMES, frames );
        av_feeder_give( &av_afeed, m );
        return true;
    }
    if ( av_asink == AS_WAV && wav_write( &av_wav, (const float*) m->data, frames ) ) {
        av_audio_frames += frames;
        av_inc( AVC_AUDIOFRAMES, frames );
    }
    return false;                                   // (a failed write: wav_close() reports it)
}

// -- the video stream (AV thread) ------------------------------------------------------------------------------
// The frames come when the screen had something new (at most fps a second); the file has a constant frame rate: frame k shows the picture of
// the time t0 + k / fps (t0: the opening), so a frame is held (written several times) until the next one comes, and of two frames in the same
// slot only the later one is kept. The last frame is held until the closing. A stream with fps 0 writes every frame once, as it comes.

enum { VS_NONE = 0, VS_BMP, VS_PIPE };

typedef struct _av_vfmtinfo_t {
    const char* name;
    const char* ext;
    const char* vargs[18];      // ffmpeg's video options
    const char* aargs[8];       // ... and those of a movie's sound
} av_vfmtinfo_t;

static const av_vfmtinfo_t av_vformats[AVV_N] = {
    { "MP4",  ".mp4",  { "-c:v", "libx264", "-preset", "superfast", "-crf", "18", "-pix_fmt", "yuv420p", "-threads", "2", "-movflags", "+faststart", 0 },
                       { "-c:a", "aac", "-b:a", "192k", 0 } },
    { "MKV",  ".mkv",  { "-c:v", "libx264", "-preset", "superfast", "-crf", "18", "-pix_fmt", "yuv420p", "-threads", "2", 0 },
                       { "-c:a", "flac", 0 } },
    { "WEBM", ".webm", { "-c:v", "libvpx-vp9", "-deadline", "realtime", "-cpu-used", "8", "-row-mt", "1", "-b:v", "0", "-crf", "30", "-threads", "2", 0 },
                       { "-c:a", "libopus", "-b:a", "160k", "-ar", "48000", 0 } },
    { "BMP",  ".bmp",  { 0 }, { 0 } },
};

int av_vformat_find( const char* name ) {
    if ( name == 0 ) {
        return -1;
    }
    if ( name[0] == '.' ) {
        ++name;
    }
    for ( int i=0; i < AVV_N; ++i ) {
        if ( strcasecmp( name, av_vformats[i].name ) == 0 ) {
            return i;
        }
    }
    return -1;
}

const char* av_vformat_ext( int f ) {
    return f >= 0 && f < AVV_N ? av_vformats[f].ext : ".mp4";
}

const char* av_vformat_name( int f ) {
    return f >= 0 && f < AVV_N ? av_vformats[f].name : "MP4";
}

static int          av_vsink = VS_NONE;
static av_feeder_t  av_vfeed;
static pid_t        av_vpid = 0;
static bool         av_video_open = false;
static bool         av_video_err = false;
static bool         av_video_movie = false;
static char         av_video_name[1100];            // the file (VS_PIPE) or the base of the files (VS_BMP)
static int          av_video_w = 0, av_video_h = 0, av_video_fps = 0;
static uint64_t     av_video_t0 = 0;
static uint64_t     av_video_slot = 0;              // the next slot that has no frame yet
static uint64_t     av_video_n = 0;                 // frames in the file
static uint64_t     av_video_lost = 0;              // frames dropped: too late here, and on their way (AVM_VIDEO_CLOSE)
static uint64_t     av_vwall = 0;                   // the wall time a frame was last handled (av_video_flush(): only a stream that has been idle)
static bool         av_vpend_part = false;          // the held frame was already written for some slots (av_video_flush())
static avmsg_t*     av_vpend = 0;                   // the newest frame: written once the next one (or the closing) tells how long it stays

// slots of the stream whose time is before t
static uint64_t av_video_slots_before( uint64_t t ) {
    if ( t <= av_video_t0 ) {
        return 0;
    }
    uint64_t d = t - av_video_t0, f = (uint64_t) av_video_fps, s = UINT64_C(1000000000);
    uint64_t whole = d / s * f, part = d % s * f;
    return whole + part / s + ( part % s != 0 ? 1U : 0U );
}

// writes the frame count times (0: it is dropped); takes m
static void av_video_emit( avmsg_t* m, uint64_t count ) {
    if ( count == 0 || av_video_err ) {
        avmsg_free( m );
        return;
    }
    if ( av_vsink == VS_PIPE ) {
        if ( av_feeder_failed( &av_vfeed ) ) {
            av_video_err = true;
            av_reportf( "%s capture %s: ffmpeg stopped taking the picture", av_video_movie ? "movie" : "video", av_video_name );
            avmsg_free( m );
            return;
        }
        m->repeat = count > 100000U ? 100000 : (int) count;
        av_video_n += (uint64_t) m->repeat;
        av_inc( AVC_VIDEOFRAMES, (uint64_t) m->repeat );
        av_stat_add( AVST_FEDGIVEN, 1 );
        av_feeder_give( &av_vfeed, m );
        return;
    }
    for ( uint64_t i=0; i < count && i < 100000U; ++i ) {
        char name[1200];
        snprintf( name, sizeof(name), "%s-%06" PRIu64 ".bmp", av_video_name, av_video_n + 1 );
        if ( !av_write_bmp( name, m ) ) {
            av_inc( AVC_ERRORS, 1 );
            av_reportf( "video capture %s: can't write the file; the capture stops", name );
            av_video_err = true;
            break;
        }
        ++av_video_n;
        av_inc( AVC_VIDEOFRAMES, 1 );
    }
    avmsg_free( m );
}

// The ffmpeg filter that puts a w x h picture in the middle of the smallest 16:9 frame with even sizes around it (black bars above and below,
// or at the sides for a picture taller than 16:9): "pad=W:H:x:y:black".
static void av_video_frame16x9( int w, int h, char* buf, size_t size ) {
    int fw = w, fh = h;
    if ( (int64_t) w * 9 >= (int64_t) h * 16 ) {
        fh = (int)( ( (int64_t) w * 9 + 15 ) / 16 );
    } else {
        fw = (int)( ( (int64_t) h * 16 + 8 ) / 9 );
    }
    fw += fw & 1; fh += fh & 1;
    if ( fw < w ) fw = w + ( w & 1 );
    if ( fh < h ) fh = h + ( h & 1 );
    snprintf( buf, size, "pad=%d:%d:%d:%d:black", fw, fh, ( ( fw - w ) / 2 ) & ~1, ( ( fh - h ) / 2 ) & ~1 );
}

// -- the capture log (ENGINE1999_AVLOG, av.h) ------------------------------------------------------------------
// The AV thread's own: opened when a video capture opens, a line a second while it runs (av_main()), the totals when it ends.

static FILE*        av_log = 0;
static uint64_t     av_log_t0 = 0, av_log_next = 0;
static uint64_t     av_log_base[AVST_N];            // the counters at the start of the capture
static uint64_t     av_log_prev[AVST_N];            // ... at the last line

static const char*  av_log_names[AVST_N] = {
    "screen", "conv", "due", "same", "copied", "copyfail", "retry", "snappool", "super", "complate", "vpool", "avlate", "sameslot", "held",
    "copyus", "compus", "lagus", "fedgiven", "feddone"
};

// The CPU time of a process's threads and their time waiting for a core (Linux: /proc/<pid>/task/*/schedstat, ns), summed; false without it.
// The log shows both for ffmpeg and the Engine: an encoder that is behind with little waiting is waiting for its input, with much waiting
// it does not get a core (nice 10 against the game's threads).
static bool av_schedstat( pid_t pid, uint64_t* run, uint64_t* wait ) {
    char dn[64];
    if ( pid > 0 ) {
        snprintf( dn, sizeof(dn), "/proc/%d/task", (int) pid );
    } else {
        snprintf( dn, sizeof(dn), "/proc/self/task" );
    }
    *run = 0; *wait = 0;
    DIR* d = opendir( dn );
    if ( d == 0 ) {
        return false;
    }
    struct dirent* e;
    while ( ( e = readdir( d ) ) != 0 ) {
        if ( e->d_name[0] < '0' || e->d_name[0] > '9' ) {
            continue;
        }
        char fn[128];
        snprintf( fn, sizeof(fn), "%s/%.20s/schedstat", dn, e->d_name );
        FILE* f = fopen( fn, "r" );
        if ( f == 0 ) {
            continue;
        }
        unsigned long long r = 0, w = 0;
        if ( fscanf( f, "%llu %llu", &r, &w ) == 2 ) {
            *run += r; *wait += w;
        }
        fclose( f );
    }
    closedir( d );
    return true;
}

static uint64_t     av_log_sched0[4], av_log_sched[4];    // ffmpeg's run / wait, the Engine's run / wait at the start and at the last line (ns)

static void av_log_sched_read( uint64_t v[4] ) {
    v[0] = v[1] = 0;
    if ( av_vpid > 0 ) {
        av_schedstat( av_vpid, &v[0], &v[1] );
    }
    av_schedstat( 0, &v[2], &v[3] );
}

// the four times since the last line (total: since the start) in ms; a thread that ended takes its time with it, so never below 0
static void av_log_sched_put( bool total ) {
    uint64_t v[4];
    av_log_sched_read( v );
    for ( int i=0; i < 4; ++i ) {
        uint64_t from = total ? av_log_sched0[i] : av_log_sched[i];
        fprintf( av_log, " %8" PRIu64, ( v[i] > from ? v[i] - from : 0U ) / UINT64_C(1000000) );
        av_log_sched[i] = v[i];
    }
}

static bool av_stat_is_max( int k ) {
    return k == AVST_COPYUS || k == AVST_COMPUS || k == AVST_LAGUS;
}

static void av_log_open( void ) {
    const char* fn = getenv( "ENGINE1999_AVLOG" );
    if ( av_log != 0 || fn == 0 || fn[0] == '\0' ) {
        return;
    }
    av_log = fopen( fn, "a" );
    if ( av_log == 0 ) {
        return;
    }
    av_log_t0 = avq_now();
    av_log_next = av_log_t0 + UINT64_C(1000000000);
    for ( int k=0; k < AVST_N; ++k ) {
        av_log_base[k] = av_log_prev[k] = av_stat( (av_stat_t) k );
        if ( av_stat_is_max( k ) ) {
            __atomic_store_n( &av_stats[k], 0, __ATOMIC_RELAXED );
            av_log_base[k] = av_log_prev[k] = 0;   // (for a maximum: the largest of the capture so far)
        }
    }
    av_log_sched_read( av_log_sched0 );
    memcpy( av_log_sched, av_log_sched0, sizeof(av_log_sched) );
    fprintf( av_log, "# capture %s (%d x %d, %d fps); per second: the counters of av.h (AVST_*), the maxima in microseconds; backlog: frames the encoder has not taken;"
                     " ffcpu / ffwait: ms ffmpeg ran / waited for a core, cpu / wait: the same for the Engine\n# %6s",
             av_video_name, av_video_w, av_video_h, av_video_fps, "t" );
    for ( int k=0; k < AVST_FEDGIVEN; ++k ) {
        fprintf( av_log, " %8s", av_log_names[k] );
    }
    fprintf( av_log, " %8s %8s %8s %8s %8s\n", "backlog", "ffcpu", "ffwait", "cpu", "wait" );
    fflush( av_log );
}

// a line: the counts since the last line (total: since the start, and the log is closed)
static void av_log_line( bool total ) {
    if ( av_log == 0 ) {
        return;
    }
    uint64_t now = avq_now();
    fprintf( av_log, "%s%6.1f", total ? "= " : "  ", (double)( now - av_log_t0 ) / 1e9 );
    for ( int k=0; k < AVST_N; ++k ) {
        uint64_t v = av_stat( (av_stat_t) k );
        if ( k < AVST_FEDGIVEN ) {
            if ( av_stat_is_max( k ) ) {
                uint64_t all = v > av_log_prev[k] ? v : av_log_prev[k];
                fprintf( av_log, " %8" PRIu64, total ? all : v );                  // (total: the largest of the capture)
                __atomic_store_n( &av_stats[k], 0, __ATOMIC_RELAXED );
                av_log_prev[k] = all;
            } else {
                fprintf( av_log, " %8" PRIu64, v - ( total ? av_log_base[k] : av_log_prev[k] ) );
                av_log_prev[k] = v;
            }
        }
    }
    uint64_t given = av_stat( AVST_FEDGIVEN ), done = av_stat( AVST_FEDDONE );
    fprintf( av_log, " %8" PRIu64, given > done ? given - done : 0U );
    av_log_sched_put( total );
    fputc( '\n', av_log );
    fflush( av_log );
    av_log_next += UINT64_C(1000000000);
    if ( av_log_next <= now ) {
        av_log_next = now + UINT64_C(1000000000);
    }
    if ( total ) {
        fclose( av_log );
        av_log = 0;
    }
}

static void av_video_close_at( uint64_t t ) {
    if ( !av_video_open ) {
        return;
    }
    if ( av_vpend != 0 ) {
        uint64_t count = 1;
        if ( av_video_fps > 0 ) {
            uint64_t n = av_video_slots_before( t );
            count = n > av_video_slot ? n - av_video_slot : ( av_vpend_part ? 0U : 1U );     // (the last frame is in the file at least once)
        }
        av_video_emit( av_vpend, count );
        av_vpend = 0;
        av_vpend_part = false;
    }
    av_video_open = false;
    av_log_line( true );
    bool movie = av_video_movie, bmp = av_vsink == VS_BMP, ok;
    uint64_t afr = av_audio_frames, apad = av_audio_pad;
    int arate = av_audio_rate;
    av_video_movie = false;
    if ( av_vsink == VS_PIPE ) {
        ok = av_feeder_end( &av_vfeed ) && !av_video_err;
        if ( movie ) {
            av_audio_movie = false;
            ok = av_audio_finish() && ok;           // (both feeders end before ffmpeg is waited for: it reads its inputs to their ends)
        }
        ok = av_reap( av_vpid ) && ok;
        av_vpid = 0;
    } else {
        ok = !av_video_err;
        if ( movie ) {
            av_audio_movie = false;
            ok = av_audio_finish() && ok;
        }
    }
    av_vsink = VS_NONE;
    const char* what = movie ? "movie" : "video";
    if ( !ok ) {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "%s capture %s: can't write the file%s", what, av_video_name, bmp ? "" : " (ffmpeg failed)" );
        return;
    }
    av_inc( AVC_STREAMS, movie ? 2 : 1 );
    char extra[1300] = "";
    if ( movie && bmp ) {
        snprintf( extra, sizeof(extra), "; sound %s (%.1f s)", av_audio_name, arate > 0 ? (double) afr / (double) arate : 0.0 );
    }
    if ( movie && apad > 0 && arate > 0 ) {
        size_t l = strlen( extra );
        snprintf( extra + l, sizeof(extra) - l, "; %.1f s of lost sound filled with silence", (double) apad / (double) arate );
    }
    double secs = av_video_fps > 0 ? (double) av_video_n / (double) av_video_fps : 0.0;
    char lost[60] = "";
    if ( av_video_lost > 0 ) {
        snprintf( lost, sizeof(lost), ", %" PRIu64 " dropped", av_video_lost );
    }
    av_reportf( "%s capture saved: %s%s (%.1f s, %" PRIu64 " frames%s%s)", what, av_video_name, bmp ? "-000001.bmp ..." : "", secs, av_video_n, lost, extra );
}

static void av_video_close( void ) {
    av_video_close_at( avq_now() );
}

// the base of a BMP sequence: the name without its extension
static void av_strip_ext( char* name ) {
    char* dot = strrchr( name, '.' );
    char* slash = strrchr( name, '/' );
    if ( dot != 0 && dot != name && ( slash == 0 || dot > slash + 1 ) ) {
        *dot = '\0';
    }
}

static void av_video_start( const avmsg_t* m ) {
    av_video_close_at( m->t );
    bool movie = m->rate > 0 && m->channels > 0;
    if ( movie ) {
        av_audio_close();                           // (one audio stream at a time: the movie's is it now)
    }
    int fmt = m->format >= 0 && m->format < AVV_N ? m->format : AVV_MP4;
    if ( m->name != 0 && m->name[0] != '\0' ) {
        snprintf( av_video_name, sizeof(av_video_name), "%s", m->name );
    } else {
        av_autoname( av_video_name, sizeof(av_video_name), movie ? "movie" : "video", av_vformat_ext( fmt ), time( 0 ) );
    }
    av_video_w = m->w; av_video_h = m->h;
    av_video_fps = m->fps > 0 ? m->fps : 0;
    av_video_t0 = m->t;
    av_video_slot = 0; av_video_n = 0; av_video_lost = 0;
    av_video_err = false;
    av_video_movie = movie;
    const char* what = movie ? "movie" : "video";
    if ( m->w < 1 || m->h < 1 || m->w > BMP_MAXDIM || m->h > BMP_MAXDIM || ( movie && m->channels > 8 ) ) {
        av_inc( AVC_ERRORS, 1 );
        av_reportf( "%s capture %s: no picture size", what, av_video_name );
        av_video_movie = false;
        return;
    }
    if ( movie ) {
        av_audio_reset( m, true );
        snprintf( av_audio_name, sizeof(av_audio_name), "%s", av_video_name );
    }
    if ( fmt != AVV_BMP ) {
        char ff[1200];
        if ( av_video_fps > 0 && av_ffmpeg_path( ff, sizeof(ff) ) ) {
            char size[40], fps[16], rate[16], ch[8];
            snprintf( size, sizeof(size), "%dx%d", m->w, m->h );
            snprintf( fps, sizeof(fps), "%d", av_video_fps );
            char* argv[64];
            int n = 0, fds[2] = { -1, -1 };
            argv[n++] = ff; argv[n++] = "-hide_banner"; argv[n++] = "-loglevel"; argv[n++] = "error"; argv[n++] = "-y";
            argv[n++] = "-thread_queue_size"; argv[n++] = "64";
            argv[n++] = "-f"; argv[n++] = "rawvideo"; argv[n++] = "-pix_fmt"; argv[n++] = av_little_endian() ? "bgra" : "argb";
            argv[n++] = "-s"; argv[n++] = size; argv[n++] = "-r"; argv[n++] = fps; argv[n++] = "-i"; argv[n++] = "pipe:0";
            if ( movie ) {
                av_audio_args( argv, &n, rate, sizeof(rate), ch, sizeof(ch), m, "pipe:3" );
            }
            // the picture's own size in a 16:9 frame (owner, 2026-12-06: twice the size with sharp pixels cost ffmpeg up to two cores in the
            // outdoor scenes of 1987, so it fell behind and frames were dropped; 16:9 with black bars can go to YouTube as it is: the window's
            // 640 x 300 becomes 360p, 640 x 360 with 30 rows above and below); 4:2:0 needs even sizes
            char pad[96];
            av_video_frame16x9( m->w, m->h, pad, sizeof(pad) );
            argv[n++] = "-vf"; argv[n++] = pad;
            for ( int i=0; av_vformats[fmt].vargs[i] != 0; ++i ) {
                argv[n++] = (char*) av_vformats[fmt].vargs[i];
            }
            if ( movie ) {
                for ( int i=0; av_vformats[fmt].aargs[i] != 0; ++i ) {
                    argv[n++] = (char*) av_vformats[fmt].aargs[i];
                }
            }
            argv[n++] = av_video_name;
            argv[n] = 0;
            if ( av_spawn( argv, fds, movie ? 2 : 1, &av_vpid ) ) {
                bool vok = av_feeder_start( &av_vfeed, fds[0], true );
                bool aok = !movie || av_feeder_start( &av_afeed, fds[1], false );
                if ( !vok && movie && aok ) {
                    av_feeder_end( &av_afeed );
                }
                if ( vok && !aok ) {
                    av_feeder_end( &av_vfeed );
                }
                if ( vok && aok ) {
                    av_vsink = VS_PIPE;
                    av_video_open = true;
                    av_log_open();
                    if ( movie ) {
                        av_asink = AS_PIPE;
                        av_apid = 0;                // (the movie's ffmpeg is av_vpid)
                        av_audio_open = true;
                    }
                    av_reportf( "%s capture: %s (%s through ffmpeg)", what, av_video_name, av_vformats[fmt].name );
                    return;
                }
                av_reap( av_vpid );
                av_vpid = 0;
                av_reportf( "%s capture: ffmpeg (%s) did not start; writing BMP files instead", what, ff );
            } else {
                av_reportf( "%s capture: ffmpeg (%s) did not start; writing BMP files instead", what, ff );
            }
        } else if ( av_video_fps > 0 ) {
            av_reportf( "%s capture: no ffmpeg (not in PATH, or ENGINE1999_FFMPEG=none); writing BMP files instead of %s", what,
                        av_vformats[fmt].name );
        }
    }
    // the BMP sequence <base>-000001.bmp ..., a movie's sound in <base>.wav
    av_strip_ext( av_video_name );
    if ( movie ) {
        snprintf( av_audio_name, sizeof(av_audio_name), "%s", av_video_name );
        av_set_ext( av_audio_name, sizeof(av_audio_name), ".wav" );
        if ( !wav_open( &av_wav, av_audio_name, m->rate, m->channels ) ) {
            av_inc( AVC_ERRORS, 1 );
            av_reportf( "movie capture %s: can't make the file", av_audio_name );
            av_video_movie = false;
            return;
        }
        av_asink = AS_WAV;
        av_audio_open = true;
    }
    av_vsink = VS_BMP;
    av_video_open = true;
    av_log_open();
    if ( fmt == AVV_BMP || av_video_fps <= 0 ) {
        av_reportf( "%s capture: %s-000001.bmp ... (BMP)", what, av_video_name );
    }
}

// takes m (true) or leaves it to the caller (false)
static bool av_video_frame( avmsg_t* m ) {
    if ( !av_video_open || !av_pixels_ok( m ) || m->w != av_video_w || m->h != av_video_h ) {
        av_inc( AVC_DROPPED, 1 );
        return false;
    }
    if ( av_video_fps <= 0 ) {
        av_video_emit( m, 1 );
        return true;
    }
    uint64_t now = avq_now();
    av_vwall = now;
    av_stat_max( AVST_LAGUS, now > m->t ? ( now - m->t ) / 1000U : 0U );
    if ( av_late( m->t ) ) {                        // (too late: the held frame stays longer)
        ++av_video_lost;
        av_stat_add( AVST_AVLATE, 1 );
        av_inc( AVC_DROPPED, 1 );
        return false;
    }
    uint64_t n = av_video_slots_before( m->t );     // (slots before this frame: the held one shows in them)
    if ( av_vpend != 0 ) {                          // (the first frame also takes the slots before it: nothing else was there)
        uint64_t count = n > av_video_slot ? n - av_video_slot : 0U;
        if ( count == 0 && av_vpend_part ) {        // (the held frame was written for these slots already: this one is too late for them)
            ++av_video_lost;
            av_stat_add( AVST_SAMESLOT, 1 );
            return false;                           // (the held frame stays)
        }
        if ( count == 0 ) {                         // (this frame falls into the held one's slot: the held one is never seen)
            ++av_video_lost;
            av_stat_add( AVST_SAMESLOT, 1 );
        } else if ( av_video_slot > 0 ) {
            av_stat_add( AVST_HELD, count - ( av_vpend_part ? 0U : 1U ) );
        }
        av_video_emit( av_vpend, count );
        av_video_slot = n > av_video_slot ? n : av_video_slot;
    }
    av_vpend_part = false;
    av_vpend = m;
    return true;
}

// A held frame must not wait for the next one without limit: while the picture stays the same no frame comes, ffmpeg gets nothing, its muxer
// holds back the sound until the picture's time has caught up, the sound's pipe fills and the producer's pool runs empty: sound lost, filled with
// silence (found with a title screen of a game held for 10 s). So the AV thread writes the held frame for the slots that have passed (a copy;
// the original stays, for the slots to come) every quarter second at least.
#define AV_FLUSH_IDLE   ( UINT64_C(500000000) )     // ns: no frame came for that long (frames in a burst, or posted with old times, are left alone)
#define AV_FLUSH_AGE    ( UINT64_C(300000000) )     // ns: only slots that long gone (frames posted late still arrive in order)

static void av_video_flush( void ) {
    if ( av_vpend == 0 || av_vsink != VS_PIPE || av_video_fps <= 0 || av_video_err ) {
        return;
    }
    uint64_t now = avq_now();
    if ( now < av_vwall + AV_FLUSH_IDLE || now < av_video_t0 + AV_FLUSH_AGE ) {
        return;
    }
    uint64_t n = av_video_slots_before( now - AV_FLUSH_AGE );
    uint64_t min = (uint64_t) av_video_fps / 4U;
    if ( min < 1U ) {
        min = 1U;
    }
    if ( n < av_video_slot + min ) {
        return;
    }
    avmsg_t* c = avmsg_new( AVM_VIDEO );
    if ( c == 0 ) {
        return;
    }
    c->data = malloc( av_vpend->len );
    if ( c->data == 0 ) {
        avmsg_free( c );
        return;
    }
    memcpy( c->data, av_vpend->data, av_vpend->len );
    c->len = av_vpend->len; c->w = av_vpend->w; c->h = av_vpend->h; c->t = av_vpend->t;
    av_stat_add( AVST_HELD, n - av_video_slot );
    av_video_emit( c, n - av_video_slot );
    av_video_slot = n;
    av_vpend_part = true;
}

static bool av_handle( avmsg_t* m ) {
    switch ( m->kind ) {
        case AVM_SHOT:          av_do_shot( m ); return false;
        case AVM_AUDIO_OPEN:    av_audio_start( m ); return false;
        case AVM_AUDIO:         return av_audio_block( m );
        case AVM_AUDIO_CLOSE:   av_audio_close(); return false;
        case AVM_VIDEO_OPEN:    av_video_start( m ); return false;
        case AVM_VIDEO:         return av_video_frame( m );
        case AVM_VIDEO_CLOSE:   av_video_lost += av_video_open ? m->lost : 0U; av_video_close_at( m->t ); return false;
        case AVM_SYNC:          __atomic_store_n( &av_synced, m->seq + 1U, __ATOMIC_RELEASE ); return false;
        default:                av_inc( AVC_DROPPED, 1 ); return false;
    }
}

// handles a sorted list and frees what was not handed on
static void av_handle_list( avmsg_t* l ) {
    while ( l != 0 ) {
        avmsg_t* n = l->next;
        l->next = 0;
        if ( !av_handle( l ) ) {
            avmsg_free( l );
        }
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
        if ( av_log != 0 && av_video_open && avq_now() >= av_log_next ) {
            av_log_line( false );
        }
        if ( l != 0 ) {
            av_handle_list( l );
            continue;
        }
        if ( av_video_open ) {
            av_video_flush();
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
        av_video_close();                           // (a movie's sound too)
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
