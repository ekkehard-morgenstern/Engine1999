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

    // a video stream: 5 frames of 32 x 16, the name's extension is dropped
    m = avmsg_new( AVM_VIDEO_OPEN );
    snprintf( name, sizeof(name), "%s/clip.mp4", tdir );
    m->name = strdup( name ); m->w = 32; m->h = 16; m->fps = 30;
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
    for ( int b=0; b < 4; ++b ) avcap_audio_feed( blk, 3000 );      // (blocks bigger than a pooled buffer of 512 frames are split)
    check( avcap_audio_end(), "end the capture" );
    check( !avcap_audio_end(), "ending again: none is running" );
    avcap_audio_feed( blk, 100 );                                    // (off: ignored)
    check( av_flush( 3000 ), "flush after avcap" );
    check( fsize( used ) == WAV_HEADER + 12000 * 4, "12000 frames in cap.wav" );
    check( avcap_audio_lost() == 0, "nothing lost" );
    // the extension decides the format; WAV here so that no ffmpeg is needed
    snprintf( name, sizeof(name), "%s/cap2.WAV", tdir );
    check( avcap_set_audio_format( "mp3", &err ) && avcap_audio_format() == AVF_MP3, "AUDIO FORMAT mp3" );
    check( avcap_audio_begin( name, used, sizeof(used), &err ) && strstr( used, "cap2.WAV" ) != 0, "a name with a format's extension keeps it" );
    avcap_audio_feed( blk, 1000 );
    avcap_audio_end();
    av_flush( 3000 );
    check( fsize( used ) == WAV_HEADER + 4000, "... and is written in that format (WAV)" );
    avcap_set_audio_format( "wav", &err );
    avcap_set_audio_source( 0, 0, 0 );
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

int main( void ) {
    const char* tmp = getenv( "TMPDIR" );
    snprintf( tdir, sizeof(tdir), "%s/avtest1-XXXXXX", tmp != 0 && tmp[0] != '\0' ? tmp : "/tmp" );
    if ( mkdtemp( tdir ) == 0 ) {
        printf( "avtest1: can't make a folder in %s\n", tmp != 0 ? tmp : "/tmp" );
        return 1;
    }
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
    av_shutdown();
    cleanup();
    printf( "avtest1: %d checks, %d failure(s)\n", total, failures );
    return failures;
}
