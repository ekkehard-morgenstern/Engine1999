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

// Automated test of the AV capture core (roadmap item 83, step 1): the lock-free queue (avq), the WAV writer (wav), the 24 bit BMP encoder
// and the AV thread (av): screenshots, an audio and a video stream as files, flushing, shutting down and starting again.
// The files go to a fresh folder in $TMPDIR (or /tmp), which is removed at the end.

#include "stdtypes.h"
#include "avq.h"
#include "av.h"
#include "wav.h"
#include "bmp.h"
#include "avcap.h"
#include "avcomp.h"
#include "shot.h"
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>

static int total = 0, failures = 0;

static void check( bool cond, const char* name ) {
    ++total;
    if ( !cond ) {
        printf( "FAIL  %s\n", name );
        ++failures;
    }
}

static uint32_t rd32( const uint8_t* p ) { return (uint32_t) p[0] | ( (uint32_t) p[1] << 8 ) | ( (uint32_t) p[2] << 16 ) | ( (uint32_t) p[3] << 24 ); }
static uint32_t rd16( const uint8_t* p ) { return (uint32_t) p[0] | ( (uint32_t) p[1] << 8 ); }

// -- the queue ------------------------------------------------------------------------------------------------

static void test_sort( void ) {
    avq_t q; avq_init( &q );
    check( avq_take( &q ) == 0, "an empty queue gives nothing" );
    // timestamps 5, 3, 3, 9, 1 posted in this order: 1, 3 (first), 3 (second), 5, 9
    static const uint64_t ts[5] = { 5, 3, 3, 9, 1 };
    avmsg_t* m[5];
    for ( int i=0; i < 5; ++i ) {
        m[i] = avmsg_new( AVM_SYNC );
        m[i]->t = ts[i];
        m[i]->w = i;
        avq_push( &q, m[i] );
    }
    avmsg_t* l = avq_take( &q );
    int order[5], n = 0;
    for ( avmsg_t* p = l; p != 0 && n < 6; p = p->next ) order[n++] = p->w;
    check( n == 5, "five messages come out" );
    check( n == 5 && order[0] == 4 && order[1] == 1 && order[2] == 2 && order[3] == 0 && order[4] == 3, "sorted by time, equal times in posting order" );
    check( avq_take( &q ) == 0, "the queue is empty after a take" );
    avmsg_freelist( l );
}

#define NPROD   8
#define PERPROD 20000

static avq_t qmany;
static int   prodgo = 0;

static void* producer( void* arg ) {
    int id = (int)(intptr_t) arg;
    while ( !__atomic_load_n( &prodgo, __ATOMIC_ACQUIRE ) ) { }
    for ( int i=0; i < PERPROD; ++i ) {
        avmsg_t* m = avmsg_new( AVM_SYNC );
        m->w = id; m->h = i;
        avq_push( &qmany, m );
    }
    return 0;
}

static void test_many( void ) {
    avq_init( &qmany );
    pthread_t th[NPROD];
    for ( int i=0; i < NPROD; ++i ) pthread_create( &th[i], 0, producer, (void*)(intptr_t) i );
    __atomic_store_n( &prodgo, 1, __ATOMIC_RELEASE );
    int next[NPROD]; memset( next, 0, sizeof(next) );
    int got = 0, misorder = 0, unsorted = 0, turns = 0;
    uint64_t done = 0;
    for (;;) {
        avmsg_t* l = avq_take( &qmany );
        if ( l != 0 ) ++turns;
        uint64_t lastt = 0;
        for ( avmsg_t* p = l; p != 0; p = p->next ) {
            if ( p->t < lastt ) ++unsorted;
            lastt = p->t;
            if ( p->w < 0 || p->w >= NPROD || p->h != next[p->w] ) ++misorder;
            else ++next[p->w];
            ++got;
        }
        avmsg_freelist( l );
        if ( got >= NPROD * PERPROD ) break;
        if ( l == 0 && ++done > 200000000ULL ) break;
    }
    for ( int i=0; i < NPROD; ++i ) pthread_join( th[i], 0 );
    avmsg_t* rest = avq_take( &qmany );
    check( got == NPROD * PERPROD && rest == 0, "8 producers x 20000 messages: nothing lost, nothing twice" );
    check( misorder == 0, "each producer's messages come in its order" );
    check( unsorted == 0, "each turn is sorted by time" );
    check( turns > 1, "the consumer took the messages in several turns while they were posted" );
    avmsg_freelist( rest );
}

// -- WAV and BMP -----------------------------------------------------------------------------------------------

static void test_wav( void ) {
    uint8_t h[WAV_HEADER];
    wav_header( h, 48000, 2, 4000 );
    check( memcmp( h, "RIFF", 4 ) == 0 && rd32( h + 4 ) == 4036 && memcmp( h + 8, "WAVEfmt ", 8 ) == 0, "WAV header: RIFF size, WAVE, fmt" );
    check( rd16( h + 20 ) == 1 && rd16( h + 22 ) == 2 && rd32( h + 24 ) == 48000 && rd32( h + 28 ) == 192000 && rd16( h + 32 ) == 4 && rd16( h + 34 ) == 16,
           "WAV header: PCM, 2 channels, 48 kHz, 16 bit" );
    check( memcmp( h + 36, "data", 4 ) == 0 && rd32( h + 40 ) == 4000, "WAV header: data size" );
    float in[6] = { 0.0f, 1.0f, -1.0f, 2.0f, -3.0f, 0.5f };
    uint8_t out[12];
    wav_pcm16( in, 6, out );
    check( (int16_t) rd16( out ) == 0 && (int16_t) rd16( out + 2 ) == 32767 && (int16_t) rd16( out + 4 ) == -32767, "PCM: 0, 1, -1" );
    check( (int16_t) rd16( out + 6 ) == 32767 && (int16_t) rd16( out + 8 ) == -32767, "PCM: clipped above 1 and below -1" );
    check( (int16_t) rd16( out + 10 ) == 16384, "PCM: 0.5 rounds to 16384" );
}

static void test_bmp24( void ) {
    uint32_t px[3*2] = { 0xFF102030U, 0xFF405060U, 0xFF708090U, 0xFFA0B0C0U, 0xFFD0E0F0U, 0x00010203U };
    uint8_t* d = 0; size_t len = 0;
    check( bmp_encode24( 3, 2, px, &d, &len ), "bmp_encode24 of 3 x 2" );
    check( len == 54 + 2 * 12, "rows padded to 12 bytes" );
    bmp_image_t img; const char* err = 0;
    memset( &img, 0, sizeof(img) );
    bool ok = d != 0 && bmp_decode( d, len, &img, &err );
    check( ok && img.w == 3 && img.h == 2, "the decoder reads it back (3 x 2)" );
    bool same = ok;
    for ( int i=0; ok && i < 6; ++i ) if ( ( img.argb[i] & 0xFFFFFFU ) != ( px[i] & 0xFFFFFFU ) ) same = false;
    check( same, "the same colors, top row first" );
    if ( ok ) bmp_free( &img );
    free( d );
    check( !bmp_encode24( 0, 5, px, &d, &len ), "a picture without width is refused" );
}

// -- the AV thread -----------------------------------------------------------------------------------------------

static char tdir[512];
static int  nreport = 0;
static char lastreport[1400];

static void report( void* ud, const char* line ) {
    (void) ud;
    __atomic_add_fetch( &nreport, 1, __ATOMIC_ACQ_REL );
    snprintf( lastreport, sizeof(lastreport), "%s", line );
}

static long fsize( const char* name ) {
    struct stat st;
    return stat( name, &st ) == 0 ? (long) st.st_size : -1L;
}

static uint8_t* slurp( const char* name, size_t* plen ) {
    FILE* f = fopen( name, "rb" );
    if ( f == 0 ) return 0;
    fseek( f, 0L, SEEK_END ); long n = ftell( f ); fseek( f, 0L, SEEK_SET );
    uint8_t* d = (uint8_t*) malloc( n > 0 ? (size_t) n : 1U );
    size_t got = fread( d, 1U, (size_t) n, f );
    fclose( f );
    *plen = got;
    return d;
}

static void test_thread( void ) {
    char name[700];
    av_set_report( report, 0 );
    check( !av_running(), "no AV thread before the first message" );
    check( av_flush( 100 ), "flushing without a thread is a no-op" );

    // a screenshot with a name
    uint32_t* px = (uint32_t*) malloc( sizeof(uint32_t) * 64 * 48 );
    for ( int i=0; i < 64 * 48; ++i ) px[i] = 0xFF000000U | (uint32_t)( i * 2654435761U >> 8 );
    snprintf( name, sizeof(name), "%s/one.bmp", tdir );
    check( av_post_shot( px, 64, 48, name ), "posting a screenshot starts the thread" );
    check( av_running(), "the thread runs" );
    check( av_flush( 3000 ), "flush returns once the shot is handled" );
    check( fsize( name ) == 54 + 64 * 3 * 48, "the shot is a 24 bit BMP of 64 x 48" );
    check( av_count( AVC_SHOTS ) == 1, "one shot counted" );
    check( strstr( lastreport, "screenshot saved:" ) != 0 && strstr( lastreport, "one.bmp" ) != 0, "the report line names the file" );

    // an audio stream: 1 s of a 440 Hz sine in 10 blocks, stereo
    avmsg_t* m = avmsg_new( AVM_AUDIO_OPEN );
    snprintf( name, sizeof(name), "%s/sound.wav", tdir );
    m->name = strdup( name ); m->rate = 8000; m->channels = 2;
    av_post( m );
    int k = 0;
    for ( int b=0; b < 10; ++b ) {
        m = avmsg_new( AVM_AUDIO );
        m->len = sizeof(float) * 800 * 2;
        float* s = (float*) malloc( m->len );
        for ( int i=0; i < 800; ++i, ++k ) {
            s[2*i] = 0.5f * sinf( 2.0f * 3.14159265f * 440.0f * (float) k / 8000.0f );
            s[2*i+1] = -s[2*i];
        }
        m->data = s;
        av_post( m );
    }
    av_post( avmsg_new( AVM_AUDIO_CLOSE ) );
    m = avmsg_new( AVM_AUDIO );                     // after the close: dropped
    m->len = sizeof(float) * 2; m->data = calloc( 2, sizeof(float) );
    av_post( m );
    check( av_flush( 3000 ), "flush after the audio stream" );
    size_t len = 0;
    uint8_t* d = slurp( name, &len );
    check( d != 0 && len == WAV_HEADER + 8000U * 4U, "the WAV file has 8000 stereo frames" );
    check( d != 0 && len >= WAV_HEADER && rd32( d + 40 ) == 32000 && rd32( d + 4 ) == 32036, "its header has the sizes" );
    if ( d != 0 && len == WAV_HEADER + 32000U ) {
        // frame 20: sample 0.5 * sin( 2 pi 440 * 20 / 8000 )
        float want = 0.5f * sinf( 2.0f * 3.14159265f * 440.0f * 20.0f / 8000.0f );
        int l = (int16_t) rd16( d + WAV_HEADER + 80 ), r = (int16_t) rd16( d + WAV_HEADER + 82 );
        check( abs( l - (int) lrintf( want * 32767.0f ) ) <= 1 && l == -r, "the samples are the ones posted (left and right)" );
    }
    free( d );
    check( av_count( AVC_AUDIOFRAMES ) == 8000, "8000 audio frames counted" );
    check( av_count( AVC_DROPPED ) == 1, "the block after the close is dropped" );

    // a video stream without timing (fps 0): 5 frames of 32 x 16 written as they come, the name's extension is dropped
    m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/clip.mp4", tdir );
    m->name = strdup( name ); m->w = 32; m->h = 16; m->fps = 0; m->format = AVV_BMP;
    av_post( m );
    uint32_t fr[32 * 16];
    for ( int f=0; f < 5; ++f ) {
        for ( int i=0; i < 32 * 16; ++i ) fr[i] = 0xFF000000U | (uint32_t)( f * 40 );
        av_post_frame( fr, 32, 16 );
    }
    av_post_frame( fr, 16, 16 );                    // another size: dropped
    av_post( avmsg_new( AVM_VIDEO_CLOSE ) );
    check( av_flush( 3000 ), "flush after the video stream" );
    char fn[800];
    int nfiles = 0;
    for ( int f=1; f <= 6; ++f ) {
        snprintf( fn, sizeof(fn), "%s/clip-%06d.bmp", tdir, f );
        if ( fsize( fn ) == 54 + 32 * 3 * 16 ) ++nfiles;
    }
    check( nfiles == 5, "five frames as clip-000001.bmp .. clip-000005.bmp" );
    check( av_count( AVC_VIDEOFRAMES ) == 5 && av_count( AVC_DROPPED ) == 2, "5 frames counted, the odd one dropped" );
    check( av_count( AVC_STREAMS ) == 2, "two streams closed" );

    // shutdown closes an open stream and handles what is queued; a new message starts the thread again
    m = avmsg_new( AVM_AUDIO_OPEN );
    snprintf( name, sizeof(name), "%s/left.wav", tdir );
    m->name = strdup( name ); m->rate = 8000; m->channels = 1;
    av_post( m );
    m = avmsg_new( AVM_AUDIO );
    m->len = sizeof(float) * 100; m->data = calloc( 100, sizeof(float) );
    av_post( m );
    av_shutdown();
    check( !av_running(), "shut down" );
    check( fsize( name ) == WAV_HEADER + 200, "shutdown wrote the open stream with its block" );
    check( av_count( AVC_STREAMS ) == 3, "... and closed it" );
    snprintf( name, sizeof(name), "%s/two.bmp", tdir );
    check( av_post_shot( px, 64, 48, name ) && av_flush( 3000 ), "a shot after the shutdown starts the thread again" );
    check( fsize( name ) > 0, "... and is written" );

    // a file that cannot be written is reported and counted
    snprintf( name, sizeof(name), "%s/no/such/folder/x.bmp", tdir );
    av_post_shot( px, 64, 48, name );
    av_flush( 3000 );
    check( av_count( AVC_ERRORS ) == 1 && strstr( lastreport, "can't write" ) != 0, "a failed write is reported" );

    // many producers through the thread: 4 threads x 50 shots of 8 x 8
    av_shutdown();
    free( px );
}

static void* shooter( void* arg ) {
    int id = (int)(intptr_t) arg;
    uint32_t px[64];
    char name[700];
    for ( int i=0; i < 64; ++i ) px[i] = 0xFF000000U | (uint32_t) id;
    for ( int i=0; i < 50; ++i ) {
        snprintf( name, sizeof(name), "%s/s%d-%d.bmp", tdir, id, i );
        av_post_shot( px, 8, 8, name );
    }
    return 0;
}

static void test_shooters( void ) {
    uint64_t before = av_count( AVC_SHOTS );
    pthread_t th[4];
    for ( int i=0; i < 4; ++i ) pthread_create( &th[i], 0, shooter, (void*)(intptr_t) i );
    for ( int i=0; i < 4; ++i ) pthread_join( th[i], 0 );
    check( av_flush( 5000 ), "flush after 200 shots from 4 threads" );
    check( av_count( AVC_SHOTS ) - before == 200, "all 200 shots are written" );
    av_shutdown();
}

// -- step 2: the pool, formats, ffmpeg, avcap -----------------------------------------------------------------

static avpool_t pool2;
static avmsg_t* volatile handed[4096];
static int nhanded = 0;

static void* returner( void* arg ) {
    (void) arg;
    // gives back what the taker hands over (through the slot array), as the AV thread does with avmsg_free()
    int done = 0;
    while ( done < 20000 ) {
        int n = __atomic_load_n( &nhanded, __ATOMIC_ACQUIRE );
        for ( int i=0; i < 4096 && done < 20000; ++i ) {
            avmsg_t* m = __atomic_exchange_n( &handed[i], (avmsg_t*) 0, __ATOMIC_ACQ_REL );
            if ( m != 0 ) {
                avmsg_free( m );
                ++done;
            }
        }
        (void) n;
    }
    return 0;
}

static void test_pool( void ) {
    check( avpool_fill( &pool2, 16, 64 ), "a pool of 16 messages with 64 byte buffers" );
    check( pool2.count == 16 && pool2.cap == 64, "... counted" );
    pthread_t th;
    pthread_create( &th, 0, returner, 0 );
    int taken = 0, empty = 0, bad = 0;
    while ( taken < 20000 ) {
        avmsg_t* m = avpool_get( &pool2, AVM_AUDIO );
        if ( m == 0 ) { ++empty; continue; }
        if ( m->pool != &pool2 || m->cap != 64 || m->data == 0 || m->len != 0 || m->kind != AVM_AUDIO ) ++bad;
        memset( m->data, 0xAB, 64 );
        m->len = 64;
        for ( int i = taken % 4096; ; i = ( i + 1 ) % 4096 ) {
            avmsg_t* none = 0;
            if ( __atomic_compare_exchange_n( &handed[i], &none, m, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) ) break;
        }
        __atomic_add_fetch( &nhanded, 1, __ATOMIC_ACQ_REL );
        ++taken;
    }
    pthread_join( th, 0 );
    int back = 0;
    avmsg_t* got[20];
    for ( avmsg_t* m; back < 20 && ( m = avpool_get( &pool2, AVM_AUDIO ) ) != 0; ) got[back++] = m;
    check( bad == 0, "every pooled message comes out clean (its buffer, len 0, the kind)" );
    check( back == 16, "20000 rounds through another thread: all 16 messages are back in the pool" );
    for ( int i=0; i < back; ++i ) avmsg_free( got[i] );
    (void) empty;
}

static void test_formats( void ) {
    check( av_format_find( "wav" ) == AVF_WAV && av_format_find( "MP3" ) == AVF_MP3 && av_format_find( ".flac" ) == AVF_FLAC, "format names and extensions" );
    check( av_format_find( "aac" ) == AVF_M4A && av_format_find( "oga" ) == AVF_OGG && av_format_find( "xyz" ) == -1, "other names; unknown ones" );
    check( strcmp( av_format_ext( AVF_OPUS ), ".opus" ) == 0 && strcmp( av_format_name( AVF_M4A ), "M4A" ) == 0, "extension and name of a format" );
    char buf[1200];
    setenv( "ENGINE1999_FFMPEG", "none", 1 );
    check( !av_ffmpeg_path( buf, sizeof(buf) ) && buf[0] == '\0', "ENGINE1999_FFMPEG=none: no ffmpeg" );
    setenv( "ENGINE1999_FFMPEG", "/no/such/ffmpeg", 1 );
    check( !av_ffmpeg_path( buf, sizeof(buf) ), "a path to nothing: no ffmpeg" );
    unsetenv( "ENGINE1999_FFMPEG" );
}

static void post_sine( int rate, int ch, int frames, int blocks ) {
    int k = 0;
    for ( int b=0; b < blocks; ++b ) {
        avmsg_t* m = avmsg_new( AVM_AUDIO );
        m->len = sizeof(float) * (size_t) frames * (size_t) ch;
        float* s = (float*) malloc( m->len );
        for ( int i=0; i < frames; ++i, ++k )
            for ( int c=0; c < ch; ++c ) s[i*ch+c] = 0.5f * sinf( 2.0f * 3.14159265f * 440.0f * (float) k / (float) rate );
        m->data = s;
        av_post( m );
    }
}

static void test_ffmpeg( void ) {
    char name[700], buf[1200];
    // no ffmpeg: an MP3 capture becomes a WAV file
    setenv( "ENGINE1999_FFMPEG", "none", 1 );
    avmsg_t* m = avmsg_new( AVM_AUDIO_OPEN );
    snprintf( name, sizeof(name), "%s/nofm.mp3", tdir );
    m->name = strdup( name ); m->rate = 8000; m->channels = 1; m->format = AVF_MP3;
    av_post( m );
    post_sine( 8000, 1, 800, 5 );
    av_post( avmsg_new( AVM_AUDIO_CLOSE ) );
    check( av_flush( 3000 ), "flush after the capture without ffmpeg" );
    snprintf( name, sizeof(name), "%s/nofm.wav", tdir );
    check( fsize( name ) == WAV_HEADER + 8000, "without ffmpeg the MP3 capture is written as nofm.wav" );
    check( strstr( lastreport, "nofm.wav" ) != 0, "... and the report names it" );
    unsetenv( "ENGINE1999_FFMPEG" );
    if ( !av_ffmpeg_path( buf, sizeof(buf) ) ) {
        printf( "avtest1: no ffmpeg here, the pipe is not tested\n" );
        return;
    }
    // through ffmpeg: FLAC
    uint64_t before = av_count( AVC_AUDIOFRAMES );
    m = avmsg_new( AVM_AUDIO_OPEN );
    snprintf( name, sizeof(name), "%s/piped.flac", tdir );
    m->name = strdup( name ); m->rate = 44100; m->channels = 2; m->format = AVF_FLAC;
    av_post( m );
    post_sine( 44100, 2, 4410, 10 );
    av_post( avmsg_new( AVM_AUDIO_CLOSE ) );
    check( av_flush( 20000 ), "flush after the FLAC capture (ffmpeg ends)" );
    size_t len = 0;
    uint8_t* d = slurp( name, &len );
    check( d != 0 && len > 1000 && memcmp( d, "fLaC", 4 ) == 0, "ffmpeg wrote a FLAC file" );
    free( d );
    check( av_count( AVC_AUDIOFRAMES ) - before == 44100, "1 s of stereo frames went through the pipe" );
    check( strstr( lastreport, "piped.flac" ) != 0 && strstr( lastreport, "saved" ) != 0, "the report says it is saved" );
    // an ffmpeg that fails (a folder that does not exist): reported, the program goes on (no SIGPIPE)
    uint64_t errs = av_count( AVC_ERRORS );
    m = avmsg_new( AVM_AUDIO_OPEN );
    snprintf( name, sizeof(name), "%s/no/such/folder/x.flac", tdir );
    m->name = strdup( name ); m->rate = 44100; m->channels = 2; m->format = AVF_FLAC;
    av_post( m );
    post_sine( 44100, 2, 4410, 40 );
    av_post( avmsg_new( AVM_AUDIO_CLOSE ) );
    check( av_flush( 20000 ), "flush after a failing ffmpeg" );
    check( av_count( AVC_ERRORS ) == errs + 1, "the failed capture is counted as an error" );
}

static void test_avcap( void ) {
    const char* err = 0;
    char used[1200], name[700];
    avcap_set_audio_source( 0, 0, 0 );
    check( !avcap_audio_begin( 0, 0, 0, &err ) && err != 0 && strcmp( err, "No audio device" ) == 0, "no audio device: no capture" );
    check( !avcap_set_audio_format( "xyz", &err ) && avcap_audio_format() == AVF_WAV, "an unknown format is refused" );
    avcap_set_audio_source( 8000, 2, 512 );
    snprintf( name, sizeof(name), "%s/cap", tdir );
    check( avcap_audio_begin( name, used, sizeof(used), &err ), "begin a capture" );
    check( strstr( used, "/cap.wav" ) != 0 && used[0] == '/', "a name without an extension gets .wav, and an absolute path" );
    check( avcap_audio_active(), "the capture is on" );
    check( !avcap_audio_begin( name, 0, 0, &err ) && strcmp( err, "An audio capture is running" ) == 0, "a second one is refused" );
    float blk[3000 * 2];
    for ( int i=0; i < 3000 * 2; ++i ) blk[i] = ( i & 1 ) ? -0.25f : 0.25f;
    for ( int b=0; b < 4; ++b ) avcap_audio_feed( blk, 3000, 0 );      // (blocks bigger than a pooled buffer of 512 frames are split)
    check( avcap_audio_end(), "end the capture" );
    check( !avcap_audio_end(), "ending again: none is running" );
    avcap_audio_feed( blk, 100, 0 );                                    // (off: ignored)
    check( av_flush( 3000 ), "flush after avcap" );
    check( fsize( used ) == WAV_HEADER + 12000 * 4, "12000 frames in cap.wav" );
    check( avcap_audio_lost() == 0, "nothing lost" );
    // the extension decides the format; WAV here so that no ffmpeg is needed
    snprintf( name, sizeof(name), "%s/cap2.WAV", tdir );
    check( avcap_set_audio_format( "mp3", &err ) && avcap_audio_format() == AVF_MP3, "AUDIO FORMAT mp3" );
    check( avcap_audio_begin( name, used, sizeof(used), &err ) && strstr( used, "cap2.WAV" ) != 0, "a name with a format's extension keeps it" );
    avcap_audio_feed( blk, 1000, 0 );
    avcap_audio_end();
    av_flush( 3000 );
    check( fsize( used ) == WAV_HEADER + 4000, "... and is written in that format (WAV)" );
    avcap_set_audio_format( "wav", &err );
    avcap_set_audio_source( 0, 0, 0 );
}

// -- step 3: video, movies -------------------------------------------------------------------------------------

#define MS  UINT64_C(1000000)

static void post_frame_at( uint32_t blue, int w, int h, uint64_t t ) {
    avmsg_t* m = avmsg_new( AVM_VIDEO );
    m->w = w; m->h = h; m->t = t;
    m->len = sizeof(uint32_t) * (size_t) w * (size_t) h;
    uint32_t* px = (uint32_t*) malloc( m->len );
    for ( int i=0; i < w * h; ++i ) px[i] = 0xFF000000U | blue;
    m->data = px;
    av_post( m );
}

static void post_block_at( int rate, int frames, uint64_t t ) {
    avmsg_t* m = avmsg_new( AVM_AUDIO );
    m->t = t;
    m->len = sizeof(float) * (size_t) frames;
    float* s = (float*) malloc( m->len );
    for ( int i=0; i < frames; ++i ) s[i] = 0.5f * sinf( 2.0f * 3.14159265f * 440.0f * (float) i / (float) rate );
    m->data = s;
    av_post( m );
}

static void post_close_at( avmsg_kind_t kind, uint64_t t ) {
    avmsg_t* m = avmsg_new( kind );
    m->t = t;
    av_post( m );
}

// the blue of the first pixel of a 24 bit BMP, -1 if none
static int bmp_blue( const char* name ) {
    size_t len = 0;
    uint8_t* d = slurp( name, &len );
    int b = d != 0 && len > 54 ? d[54] : -1;
    free( d );
    return b;
}

// a line of ffprobe's output for the file (the duration and the kinds of streams), "" without ffprobe
static void probe( const char* name, char* out, size_t size ) {
    char cmd[1200];
    out[0] = '\0';
    snprintf( cmd, sizeof(cmd), "ffprobe -v error -show_entries format=duration:stream=codec_type,codec_name,width,height -of compact=p=0:nk=1 '%s' 2>/dev/null", name );
    FILE* p = popen( cmd, "r" );
    if ( p == 0 ) return;
    size_t n = fread( out, 1, size - 1, p );
    out[n] = '\0';
    for ( size_t i=0; i < n; ++i ) if ( out[i] == '\n' ) out[i] = ' ';
    pclose( p );
}

static void test_video( void ) {
    char name[700], fn[800], buf[1200];
    check( av_vformat_find( "mp4" ) == AVV_MP4 && av_vformat_find( ".MKV" ) == AVV_MKV && av_vformat_find( "WebM" ) == AVV_WEBM &&
           av_vformat_find( "bmp" ) == AVV_BMP && av_vformat_find( "avi" ) == -1, "video format names" );
    check( strcmp( av_vformat_ext( AVV_WEBM ), ".webm" ) == 0 && strcmp( av_vformat_name( AVV_MKV ), "MKV" ) == 0, "extension and name of a video format" );

    // a constant frame rate from the frames' times (30 fps: slots at 0, 33, 67, 100, 133, 167 ms)
    uint64_t t0 = avq_now() - 5000U * MS;           // (times in the past: later messages of the test sort after them)
    avmsg_t* m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/cfr.bmp", tdir );
    m->name = strdup( name ); m->w = 8; m->h = 4; m->fps = 30; m->format = AVV_BMP; m->t = t0;
    av_post( m );
    post_frame_at( 10, 8, 4, t0 + 5U * MS );       // A: slot 0 (the first frame also takes the slots before it)
    post_frame_at( 20, 8, 4, t0 + 10U * MS );      // B: slots 1, 2
    post_frame_at( 30, 8, 4, t0 + 100U * MS );     // C: slot 3
    post_frame_at( 40, 8, 4, t0 + 110U * MS );     // D: no slot of its own (E comes before slot 4): left out
    post_frame_at( 50, 8, 4, t0 + 120U * MS );     // E: slots 4, 5 (held until the closing)
    post_close_at( AVM_VIDEO_CLOSE, t0 + 200U * MS );
    check( av_flush( 3000 ), "flush after the timed video stream" );
    static const int want[7] = { 10, 20, 20, 30, 50, 50, -1 };
    int good = 0;
    for ( int f=0; f < 7; ++f ) {
        snprintf( fn, sizeof(fn), "%s/cfr-%06d.bmp", tdir, f + 1 );
        if ( bmp_blue( fn ) == want[f] ) ++good;
    }
    check( good == 7, "frames repeated and left out by their times: A B B C E E (6 files)" );
    check( strstr( lastreport, "video capture saved" ) != 0 && strstr( lastreport, "6 frames" ) != 0, "the report counts 6 frames" );

    // a movie as BMP + WAV: silence before the first block (its time 0.5 s, delay 0.1 s) and in the place of lost blocks
    t0 = avq_now() - 5000U * MS;
    m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/mov.bmp", tdir );
    m->name = strdup( name ); m->w = 8; m->h = 4; m->fps = 10; m->format = AVV_BMP; m->t = t0;
    m->rate = 8000; m->channels = 1; m->delay = 100U * MS;
    av_post( m );
    post_frame_at( 70, 8, 4, t0 + 1U * MS );
    post_block_at( 8000, 800, t0 + 400U * MS );    // heard at 0.5 s: 4000 frames of silence first
    post_block_at( 8000, 800, t0 + 1400U * MS );   // 1 s after the first one, 0.1 s of sound came: 7200 frames filled in
    post_close_at( AVM_VIDEO_CLOSE, t0 + 2000U * MS );
    check( av_flush( 3000 ), "flush after the BMP movie" );
    snprintf( fn, sizeof(fn), "%s/mov.wav", tdir );
    check( fsize( fn ) == WAV_HEADER + 2 * ( 4000 + 800 + 7200 + 800 ), "the movie's sound: 0.5 s silence, 0.1 s, 0.9 s silence, 0.1 s" );
    snprintf( fn, sizeof(fn), "%s/mov-000020.bmp", tdir );
    check( bmp_blue( fn ) == 70, "20 frames at 10 fps for 2 s" );
    snprintf( fn, sizeof(fn), "%s/mov-000021.bmp", tdir );
    check( fsize( fn ) < 0, "... and no more" );
    check( strstr( lastreport, "movie capture saved" ) != 0 && strstr( lastreport, "mov.wav" ) != 0 && strstr( lastreport, "filled with silence" ) != 0,
           "the report names the sound file and the filled gap" );

    // a block whose sound begins before the movie's opening (the audio clock may lag the wall clock): the part before it is left out; it is
    // posted after the opening (its t), so it is not dropped although its time (mt) is earlier
    t0 = avq_now() - 5000U * MS;
    m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/trim.bmp", tdir );
    m->name = strdup( name ); m->w = 8; m->h = 4; m->fps = 10; m->format = AVV_BMP; m->t = t0;
    m->rate = 8000; m->channels = 1;
    av_post( m );
    m = avmsg_new( AVM_AUDIO );
    m->t = t0 + 10U * MS; m->mt = t0 - 50U * MS;
    m->len = sizeof(float) * 800; m->data = calloc( 800, sizeof(float) );
    ((float*) m->data)[400] = 0.5f;                 // (the first sample that stays)
    av_post( m );
    post_close_at( AVM_VIDEO_CLOSE, t0 + 100U * MS );
    check( av_flush( 3000 ), "flush after the trimmed movie" );
    snprintf( fn, sizeof(fn), "%s/trim.wav", tdir );
    size_t tlen = 0;
    uint8_t* td = slurp( fn, &tlen );
    check( tlen == WAV_HEADER + 2 * 400 && td != 0 && (int16_t) rd16( td + WAV_HEADER ) > 16000, "the 50 ms before the opening are left out" );
    free( td );

    // without ffmpeg an MP4 video becomes a BMP sequence
    setenv( "ENGINE1999_FFMPEG", "none", 1 );
    t0 = avq_now() - 5000U * MS;
    m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/noff.mp4", tdir );
    m->name = strdup( name ); m->w = 8; m->h = 4; m->fps = 30; m->format = AVV_MP4; m->t = t0;
    av_post( m );
    post_frame_at( 90, 8, 4, t0 + 1U * MS );
    post_close_at( AVM_VIDEO_CLOSE, t0 + 30U * MS );
    check( av_flush( 3000 ), "flush after the video without ffmpeg" );
    snprintf( fn, sizeof(fn), "%s/noff-000001.bmp", tdir );
    check( bmp_blue( fn ) == 90, "without ffmpeg the MP4 is written as noff-000001.bmp ..." );
    unsetenv( "ENGINE1999_FFMPEG" );

    if ( !av_ffmpeg_path( buf, sizeof(buf) ) ) {
        printf( "avtest1: no ffmpeg here, video through ffmpeg is not tested\n" );
        return;
    }
    // movies through ffmpeg: 2 s, picture and sound in one file (MP4: H.264 + AAC, MKV: H.264 + FLAC)
    static const int fmts[2] = { AVV_MP4, AVV_MKV };
    for ( int k=0; k < 2; ++k ) {
        t0 = avq_now() - 5000U * MS;
        m = avmsg_new( AVM_VIDEO_OPEN );
        snprintf( name, sizeof(name), "%s/movie%s", tdir, av_vformat_ext( fmts[k] ) );
        int vw = k == 0 ? 64 : 63, vh = k == 0 ? 32 : 31;     // (both go into a 16:9 frame of 64 x 36; the MKV's picture has odd sizes)
        m->name = strdup( name ); m->w = vw; m->h = vh; m->fps = 30; m->format = fmts[k]; m->t = t0;
        m->rate = 8000; m->channels = 1; m->delay = 0;
        av_post( m );
        for ( int f=0; f < 20; ++f ) post_frame_at( (uint32_t)( f * 12 ), vw, vh, t0 + (uint64_t) f * 100U * MS );
        for ( int b=0; b < 20; ++b ) post_block_at( 8000, 800, t0 + (uint64_t) b * 100U * MS );
        post_close_at( AVM_VIDEO_CLOSE, t0 + 2000U * MS );
        check( av_flush( 30000 ), "flush after a movie through ffmpeg" );
        check( fsize( name ) > 1000, k == 0 ? "ffmpeg wrote movie.mp4" : "ffmpeg wrote movie.mkv" );
        check( strstr( lastreport, "movie capture saved" ) != 0 && strstr( lastreport, "60 frames" ) != 0, "... 60 frames (2 s at 30 fps)" );
        probe( name, buf, sizeof(buf) );
        if ( buf[0] == '\0' ) {
            printf( "avtest1: no ffprobe here, the movie's streams are not looked at\n" );
            continue;
        }
        // (lines: "h264|video|64|36", "aac|audio", then the duration; the newlines are spaces now)
        size_t bl = strlen( buf );
        while ( bl > 0 && buf[bl-1] == ' ' ) buf[--bl] = '\0';
        char* sp = strrchr( buf, ' ' );
        double dur = atof( sp != 0 ? sp + 1 : buf );
        check( strstr( buf, "h264|video|64|36" ) != 0, k == 0 ? "an H.264 picture in a 16:9 frame (black bars)" : "a picture of odd sizes in an even 16:9 frame" );
        check( strstr( buf, k == 0 ? "aac|audio" : "flac|audio" ) != 0, k == 0 ? "AAC sound in the MP4" : "FLAC sound in the MKV" );
        check( dur > 1.9 && dur < 2.2, "about 2 s long" );
        if ( !( dur > 1.9 && dur < 2.2 ) || strstr( buf, "h264|video|128|64" ) == 0 ) printf( "  ffprobe: %s\n", buf );
    }
}

// a picture that stays the same: the held frame goes to ffmpeg while no new one comes (else ffmpeg starves and a movie's sound is lost)
static void test_hold_flush( void ) {
    char buf[1200], name[700];
    if ( !av_ffmpeg_path( buf, sizeof(buf) ) ) {
        return;
    }
    snprintf( name, sizeof(name), "%s/hold.mp4", tdir );
    uint64_t t0 = avq_now();
    avmsg_t* m = avmsg_new( AVM_VIDEO_OPEN );
    m->name = strdup( name ); m->w = 64; m->h = 32; m->fps = 30; m->format = AVV_MP4; m->t = t0;
    av_post( m );
    uint64_t given0 = av_stat( AVST_FEDGIVEN );
    post_frame_at( 50, 64, 32, t0 + 10U * MS );
    struct timespec ts = { 1, 400000000L };
    nanosleep( &ts, 0 );
    check( av_stat( AVST_FEDGIVEN ) >= given0 + 2U, "a held frame is written while no new one comes (1.4 s of a still picture)" );
    post_close_at( AVM_VIDEO_CLOSE, avq_now() );
    check( av_flush( 30000 ), "flush after the still picture" );
    check( fsize( name ) > 500, "ffmpeg wrote hold.mp4" );
}

static void test_avcap_video( void ) {
    const char* err = 0;
    char used[1200], name[700];
    bool first = false;
    setenv( "ENGINE1999_FFMPEG", "none", 1 );
    avcap_set_video_source( 0, 0 );
    check( !avcap_video_begin( 0, false, 0, 0, &err ) && strcmp( err, "No video source" ) == 0, "no picture: no video capture" );
    check( !avcap_video_due( &first ), "no capture: no frame due" );
    check( !avcap_set_video_format( "avi", &err ) && avcap_video_format() == AVV_MP4, "an unknown video format is refused; MP4 at the start" );
    avcap_set_video_source( 16, 8 );
    avcap_set_audio_source( 0, 0, 0 );
    snprintf( name, sizeof(name), "%s/vcap", tdir );
    check( !avcap_video_begin( name, true, 0, 0, &err ) && strcmp( err, "No audio device" ) == 0, "a movie needs the audio device" );
    check( avcap_set_video_format( "bmp", &err ), "VIDEO FORMAT bmp" );
    check( avcap_video_begin( name, false, used, sizeof(used), &err ) && strstr( used, "/vcap.bmp" ) != 0, "begin a video capture (the format's extension added)" );
    check( !avcap_video_begin( name, false, 0, 0, &err ) && strcmp( err, "A video capture is running" ) == 0, "a second one is refused" );
    check( avcap_video_due( &first ) && first, "the first frame is due at once" );
    check( !avcap_video_due( &first ), "the next one not before 1/30 s" );
    avmsg_t* m = avcap_video_take();
    check( m != 0 && m->w == 16 && m->h == 8 && m->len == 16 * 8 * 4 && m->kind == AVM_VIDEO, "a pooled frame of the source's size" );
    if ( m != 0 ) {
        for ( int i=0; i < 16 * 8; ++i ) ((uint32_t*) m->data)[i] = 0xFF000077U;
        avcap_video_post( m );
    }
    struct timespec ts = { 0, 40000000L };
    nanosleep( &ts, 0 );
    check( avcap_video_due( &first ) && !first, "40 ms later the next frame is due" );
    check( avcap_video_end() && !avcap_video_active(), "end the video capture" );
    check( av_flush( 3000 ), "flush after the avcap video" );
    snprintf( name, sizeof(name), "%s/vcap-000001.bmp", tdir );
    check( bmp_blue( name ) == 0x77, "the frame is in vcap-000001.bmp" );
    // a movie: the audio capture runs with it, ending the audio part ends both
    avcap_set_audio_source( 8000, 1, 400 );
    snprintf( name, sizeof(name), "%s/mcap.bmp", tdir );
    check( avcap_video_begin( name, true, used, sizeof(used), &err ), "begin a movie" );
    check( avcap_movie_active() && avcap_audio_active(), "the movie and its sound are on" );
    check( !avcap_audio_begin( 0, 0, 0, &err ) && strcmp( err, "An audio capture is running" ) == 0, "no audio capture beside a movie" );
    float blk[400];
    for ( int i=0; i < 400; ++i ) blk[i] = 0.25f;
    avcap_audio_feed( blk, 400, 0 );
    check( avcap_audio_end() && !avcap_video_active() && !avcap_audio_active(), "END AUDIO CAPTURE ends the movie" );
    check( av_flush( 3000 ), "flush after the avcap movie" );
    snprintf( name, sizeof(name), "%s/mcap.wav", tdir );
    check( fsize( name ) >= WAV_HEADER + 800, "the movie's sound is in mcap.wav" );
    // an audio capture and a video capture side by side (two files)
    snprintf( name, sizeof(name), "%s/side.wav", tdir );
    check( avcap_audio_begin( name, 0, 0, &err ), "an audio capture ..." );
    snprintf( name, sizeof(name), "%s/side", tdir );
    check( avcap_video_begin( name, false, 0, 0, &err ), "... and a video capture beside it" );
    check( avcap_video_end() && avcap_audio_active() && avcap_audio_end(), "each ends on its own" );
    av_flush( 3000 );
    // the source grows (the console's terminal): a capture keeps the size it began with, a new one with bigger frames gets a bigger pool
    avcap_set_video_source( 16, 8 );
    snprintf( name, sizeof(name), "%s/grow1", tdir );
    check( avcap_video_begin( name, false, 0, 0, &err ), "a capture of 16 x 8" );
    avcap_set_video_source( 64, 32 );
    avcap_video_due( &first );
    m = avcap_video_take();
    check( m != 0 && m->w == 16 && m->h == 8, "the source grew: the running capture keeps 16 x 8" );
    avmsg_t* held = m;                              // (a frame of the old pool, still on its way when the pool is replaced)
    avcap_video_end();
    snprintf( name, sizeof(name), "%s/grow2", tdir );
    check( avcap_video_begin( name, false, 0, 0, &err ), "a capture of 64 x 32" );
    m = avcap_video_take();
    check( m != 0 && m->w == 64 && m->h == 32 && m->cap >= 64U * 32U * 4U, "its frames come from a bigger pool" );
    if ( m != 0 ) avmsg_free( m );
    if ( held != 0 ) avmsg_free( held );            // (the old pool is retired: the frame is freed, not kept; ASan sees a leak otherwise)
    avcap_video_end();
    av_flush( 3000 );
    avcap_set_video_format( "mp4", &err );
    avcap_set_audio_source( 0, 0, 0 );
    avcap_set_video_source( 0, 0 );
    unsetenv( "ENGINE1999_FFMPEG" );
}

// late messages (owner's design, 2026-12-05): a frame or a block of sound that comes more than the allowed lag after its time is dropped; the
// picture before it is held, the sound is replaced by silence of its length; the report tells how many frames were dropped
static void test_late( void ) {
    char name[700], fn[800];
    check( av_maxlag() == 0, "the lag check is off for the tests with times in the past" );
    av_set_maxlag( 200U * MS );
    uint64_t now = avq_now(), t0 = now - 1000U * MS;
    check( av_late( now - 300U * MS ) && !av_late( now - 50U * MS ), "av_late(): 300 ms ago is late, 50 ms ago is not" );
    avmsg_t* m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/late.bmp", tdir );
    m->name = strdup( name ); m->w = 8; m->h = 4; m->fps = 10; m->format = AVV_BMP; m->t = t0;
    m->rate = 8000; m->channels = 1;
    av_post( m );
    post_frame_at( 11, 8, 4, t0 + 5U * MS );       // late: dropped
    post_block_at( 8000, 800, t0 + 10U * MS );     // late: 800 frames of silence
    post_frame_at( 22, 8, 4, now );                 // in time
    post_block_at( 8000, 800, now );
    m = avmsg_new( AVM_VIDEO_CLOSE );
    m->t = now + 100U * MS; m->lost = 2;            // (2 more dropped on the way)
    av_post( m );
    { struct timespec ts = { 0, 150000000L }; nanosleep( &ts, 0 ); }   // (the flush's own message must sort after the closing's time)
    check( av_flush( 3000 ), "flush after the late messages" );
    snprintf( fn, sizeof(fn), "%s/late-000001.bmp", tdir );
    check( bmp_blue( fn ) == 22, "the late frame is not in the file, the one in time takes its slots" );
    check( strstr( lastreport, "3 dropped" ) != 0, "the report counts the dropped frames (1 late + 2 on the way)" );
    if ( strstr( lastreport, "3 dropped" ) == 0 ) printf( "  report: %s\n", lastreport );
    check( strstr( lastreport, "filled with silence" ) != 0, "... and the late sound filled with silence" );
    snprintf( fn, sizeof(fn), "%s/late.wav", tdir );
    size_t len = 0;
    uint8_t* d = slurp( fn, &len );
    bool quiet = d != 0 && len >= WAV_HEADER + 2U * 880U, loud = false;
    for ( size_t i=0; quiet && i < 880; ++i ) {
        if ( rd16( d + WAV_HEADER + 2U * i ) != 0 ) quiet = false;
    }
    for ( size_t i=WAV_HEADER; d != 0 && i + 1 < len; i += 2 ) {
        if ( rd16( d + i ) != 0 ) loud = true;
    }
    check( quiet && loud, "the late block is silence, the block in time is sound" );
    check( len > WAV_HEADER + 2U * 8000U, "the sound keeps its time (about 1.1 s)" );
    free( d );
    av_set_maxlag( 0 );

    // sound the producer lost (its pool was empty) is filled in exactly, also when it is too short for the gap of the times (0.1 s)
    t0 = avq_now() - 5000U * MS;
    m = avmsg_new( AVM_AUDIO_OPEN );
    snprintf( name, sizeof(name), "%s/lost.wav", tdir );
    m->name = strdup( name ); m->rate = 8000; m->channels = 1; m->t = t0;
    av_post( m );
    post_block_at( 8000, 800, t0 + 10U * MS );
    m = avmsg_new( AVM_AUDIO );
    m->t = t0 + 160U * MS; m->lost = 400;           // (0.05 s lost before it: under the slack of the times)
    m->len = sizeof(float) * 800; m->data = calloc( 800, sizeof(float) );
    av_post( m );
    post_close_at( AVM_AUDIO_CLOSE, t0 + 300U * MS );
    check( av_flush( 3000 ), "flush after the lost sound" );
    snprintf( fn, sizeof(fn), "%s/lost.wav", tdir );
    check( fsize( fn ) == WAV_HEADER + 2 * ( 800 + 400 + 800 ), "the 400 lost frames are filled with silence" );
    check( strstr( lastreport, "audio capture saved" ) != 0 && strstr( lastreport, "filled with silence" ) != 0, "the audio report tells the filled sound" );
}

// a snapshot of one palette layer (all pixels index 1) and the backdrop
static avmsg_t* snap_msg( int purpose, uint32_t color, uint64_t t ) {
    size_t npix = (size_t) SHOT_WIDTH * SHOT_HEIGHT, off = 256;
    avmsg_t* m = avmsg_new( AVM_LAYERS );
    m->len = off + 1024U + npix;
    m->data = calloc( 1U, m->len );
    m->t = t;
    avsnap_t* sn = (avsnap_t*) m->data;
    sn->purpose = purpose; sn->n = 1; sn->backdrop = 0xFF000000U;
    sn->lay[0].enabled = true; sn->lay[0].pal = off; sn->lay[0].mem = off + 1024U;
    ((uint32_t*)( (uint8_t*) m->data + off ))[1] = color;
    memset( (uint8_t*) m->data + off + 1024U, 1, npix );
    return m;
}

static uint32_t grabbed[SHOT_WIDTH * SHOT_HEIGHT];
static int grabbed_ok = 0;
static void* grabber( void* arg ) {
    (void) arg;
    int w = 0, h = 0;
    __atomic_store_n( &grabbed_ok, shot_grab_size( grabbed, SHOT_WIDTH * SHOT_HEIGHT, &w, &h ) && w == SHOT_WIDTH && h == SHOT_HEIGHT ? 1 : 2, __ATOMIC_RELEASE );
    return 0;
}

// the compose thread: SCREENSHOT is served, a video snapshot becomes a frame, a late one is dropped
static void test_compose( void ) {
    const char* err = 0;
    char name[700];
    check( avcomp_start() && avcomp_start(), "the compose thread starts (a second start does nothing)" );
    pthread_t th;
    pthread_create( &th, 0, grabber, 0 );
    for ( int i=0; i < 500 && !shot_wanted(); ++i ) { struct timespec ts = { 0, 1000000L }; nanosleep( &ts, 0 ); }
    check( shot_wanted() && !avcomp_shot_busy(), "a SCREENSHOT request waits" );
    check( avcomp_post( snap_msg( AVSNAP_SHOT, 0xFF00FF00U, avq_now() ) ) && avcomp_shot_busy(), "its snapshot is on the way" );
    pthread_join( th, 0 );
    check( grabbed_ok == 1 && grabbed[0] == 0xFF00FF00U && grabbed[SHOT_WIDTH * SHOT_HEIGHT - 1] == 0xFF00FF00U, "the composed picture is served" );
    for ( int i=0; i < 200 && avcomp_shot_busy(); ++i ) { struct timespec ts = { 0, 1000000L }; nanosleep( &ts, 0 ); }
    check( !avcomp_shot_busy(), "... and the request is done" );

    setenv( "ENGINE1999_FFMPEG", "none", 1 );
    avcap_set_video_source( SHOT_WIDTH, SHOT_HEIGHT );
    avcap_set_video_format( "bmp", &err );
    snprintf( name, sizeof(name), "%s/comp", tdir );
    check( avcap_video_begin( name, false, 0, 0, &err ), "a video capture of the composed picture" );
    av_set_maxlag( 200U * MS );
    uint64_t lost = avcap_video_lost();
    avcomp_post( snap_msg( AVSNAP_VIDEO, 0xFF000033U, avq_now() - 1000U * MS ) );   // late: dropped
    for ( int i=0; i < 500 && avcap_video_lost() == lost; ++i ) { struct timespec ts = { 0, 1000000L }; nanosleep( &ts, 0 ); }
    check( avcap_video_lost() == lost + 1, "a late snapshot is dropped and counted" );
    avcomp_post( snap_msg( AVSNAP_VIDEO, 0xFF000044U, avq_now() ) );
    struct timespec ts = { 0, 100000000L };
    nanosleep( &ts, 0 );
    avcap_video_end();
    check( av_flush( 3000 ), "flush after the composed video" );
    snprintf( name, sizeof(name), "%s/comp-000001.bmp", tdir );
    check( bmp_blue( name ) == 0x44, "the snapshot in time is the first frame" );
    check( strstr( lastreport, "1 dropped" ) != 0, "the report counts the dropped snapshot" );
    av_set_maxlag( 0 );
    avcomp_stop();
    check( !avcomp_post( snap_msg( AVSNAP_VIDEO, 0, avq_now() ) ), "after the stop nothing is taken" );
    avcap_set_video_format( "mp4", &err );
    avcap_set_video_source( 0, 0 );
    unsetenv( "ENGINE1999_FFMPEG" );
}

static void cleanup( void ) {
    DIR* d = opendir( tdir );
    if ( d != 0 ) {
        struct dirent* e;
        char fn[800];
        while ( ( e = readdir( d ) ) != 0 ) {
            if ( e->d_name[0] == '.' ) continue;
            snprintf( fn, sizeof(fn), "%s/%s", tdir, e->d_name );
            unlink( fn );
        }
        closedir( d );
    }
    rmdir( tdir );
}

// the AV thread's slots: a frame that the next one follows in the same slot is dropped and counted; the capture log (ENGINE1999_AVLOG) has a
// head line and the totals, with that drop and the slot held for the frame before
static void test_avlog( void ) {
    char name[700], fn[800];
    snprintf( fn, sizeof(fn), "%s/av.log", tdir );
    setenv( "ENGINE1999_AVLOG", fn, 1 );
    uint64_t t0 = avq_now() - 5000U * MS;
    avmsg_t* m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/slots.bmp", tdir );
    m->name = strdup( name ); m->w = 8; m->h = 4; m->fps = 10; m->format = AVV_BMP; m->t = t0;
    av_post( m );
    post_frame_at( 1, 8, 4, t0 + 5U * MS );         // slot 0
    post_frame_at( 2, 8, 4, t0 + 20U * MS );        // slot 1 ...
    post_frame_at( 3, 8, 4, t0 + 30U * MS );        // ... the same slot: frame 2 is never seen
    post_frame_at( 4, 8, 4, t0 + 250U * MS );       // slot 3: frame 3 is held in slot 2
    post_close_at( AVM_VIDEO_CLOSE, t0 + 400U * MS );
    check( av_flush( 3000 ), "flush after the slots" );
    unsetenv( "ENGINE1999_AVLOG" );
    snprintf( name, sizeof(name), "%s/slots-000002.bmp", tdir );
    int b2 = bmp_blue( name );
    snprintf( name, sizeof(name), "%s/slots-000003.bmp", tdir );
    int b3 = bmp_blue( name );
    snprintf( name, sizeof(name), "%s/slots-000005.bmp", tdir );
    check( b2 == 3 && b3 == 3 && fsize( name ) < 0, "frame 2 is dropped, frame 3 fills two slots, 4 frames in all" );
    check( strstr( lastreport, "4 frames, 1 dropped" ) != 0, "the report counts the frame dropped in its slot" );
    if ( strstr( lastreport, "4 frames, 1 dropped" ) == 0 ) printf( "  report: %s\n", lastreport );
    size_t len = 0;
    uint8_t* raw = slurp( fn, &len );
    char* d = raw != 0 ? calloc( len + 1, 1 ) : 0;  // (slurp() gives bytes: a string here)
    if ( d != 0 ) memcpy( d, raw, len );
    free( raw );
    bool head = d != 0 && strstr( d, "# capture " ) != 0 && strstr( d, "slots" ) != 0 && strstr( d, "sameslot" ) != 0;
    check( head, "the capture log has its head line" );
    const char* tot = d != 0 ? strstr( d, "\n= " ) : 0;
    long v[40];
    int n = 0;
    if ( tot != 0 ) {
        char line[600];
        snprintf( line, sizeof(line), "%s", tot + 3 );
        char* nl = strchr( line, '\n' );
        if ( nl != 0 ) *nl = '\0';
        for ( char* tok = strtok( line, " " ); tok != 0 && n < 40; tok = strtok( 0, " " ) ) {
            v[n++] = strtol( tok, 0, 10 );
        }
    }
    // (v[0] the time, then the counters in the order of av_stat_t, then the backlog)
    check( n == 1 + AVST_FEDGIVEN + 1 + 4, "the totals line has every column" );
    check( n > 1 + AVST_HELD && v[1 + AVST_SAMESLOT] == 1 && v[1 + AVST_HELD] == 1, "the totals count the frame dropped in its slot and the held slot" );
    free( d );
}

// the folder for scratch files: $TMPDIR if it is an absolute path, else the tmp/ folder of the current folder (never /tmp: owner's rule, CLAUDE.md)
static const char* test_tmproot( char* buf, size_t size ) {
    const char* t = getenv( "TMPDIR" );
    if ( t != 0 && t[0] == '/' ) {
        return t;
    }
    if ( getcwd( buf, size - 5U ) == 0 ) {
        return "tmp";
    }
    strcat( buf, "/tmp" );
    return buf;
}

int main( void ) {
    char troot[PATH_MAX];
    const char* tmp = test_tmproot( troot, sizeof(troot) );
    snprintf( tdir, sizeof(tdir), "%s/avtest1-XXXXXX", tmp );
    if ( mkdtemp( tdir ) == 0 ) {
        printf( "avtest1: can't make a folder in %s\n", tmp );
        return 1;
    }
    av_set_maxlag( 0 );                             // (most tests post messages with times in the past; test_late() switches it on)
    test_sort();
    test_many();
    test_wav();
    test_bmp24();
    test_thread();
    test_shooters();
    test_pool();
    test_formats();
    av_set_report( report, 0 );
    test_ffmpeg();
    test_avcap();
    test_video();
    test_hold_flush();
    test_avcap_video();
    test_late();
    test_compose();
    test_avlog();
    av_shutdown();
    cleanup();
    printf( "avtest1: %d checks, %d failure(s)\n", total, failures );
    return failures;
}
