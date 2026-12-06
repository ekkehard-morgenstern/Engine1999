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

#include "avstmt.h"
#include "avcap.h"
#include "shot.h"
#include "bmp.h"
#include "iodev.h"
#include "gfxops.h"
#include "textscreen.h"
#include "keyseq.h"
#include <spawn.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>

extern char** environ;

// -- pictures in other formats, made by ImageMagick's convert ----------------------------------------------------

// the extension of a file name if it names a format that convert makes (lower case, without the dot); false for ".bmp", no extension and other words
static bool avstmt_image_ext( const char* name, char* ext, size_t cap ) {
    static const char* const known[] = { "png", "jpg", "jpeg", "gif", "tif", "tiff", "webp", "ppm", "pgm", "pnm", "tga", "ico", "jp2", "avif", 0 };
    const char* base = strrchr( name, '/' );
    base = base ? base + 1 : name;
    const char* colon = strrchr( base, ':' );
    if ( colon ) base = colon + 1;
    const char* dot = strrchr( base, '.' );
    if ( dot == 0 || strlen( dot + 1 ) >= cap ) {
        return false;
    }
    size_t i = 0;
    for ( const char* p = dot + 1; *p; ++p ) {
        ext[i++] = (char)( *p >= 'A' && *p <= 'Z' ? *p + 32 : *p );
    }
    ext[i] = '\0';
    for ( int k = 0; known[k]; ++k ) {
        if ( strcmp( ext, known[k] ) == 0 ) {
            return true;
        }
    }
    return false;
}

// runs argv (no shell) with the standard streams on /dev/null and waits up to 60 s; 1 = ended with status 0, 0 = failed or killed, -1 = can't start
static int avstmt_run( char* const* argv ) {
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init( &fa );
    posix_spawn_file_actions_addopen( &fa, 0, "/dev/null", O_RDONLY, 0 );
    posix_spawn_file_actions_addopen( &fa, 1, "/dev/null", O_WRONLY, 0 );
    posix_spawn_file_actions_addopen( &fa, 2, "/dev/null", O_WRONLY, 0 );
    pid_t pid = 0;
    int rc = posix_spawnp( &pid, argv[0], &fa, 0, argv, environ );
    posix_spawn_file_actions_destroy( &fa );
    if ( rc != 0 ) {
        return -1;
    }
    for ( int i=0; i < 6000; ++i ) {                // (10 ms steps)
        int st = 0;
        pid_t r = waitpid( pid, &st, WNOHANG );
        if ( r == pid ) {
            return WIFEXITED( st ) && WEXITSTATUS( st ) == 0 ? 1 : 0;
        }
        if ( r < 0 ) {
            return errno == ECHILD ? 1 : 0;         // (somebody else reaped it: SIGCHLD ignored; the caller looks for the file)
        }
        struct timespec ts = { 0, 10000000L };
        nanosleep( &ts, 0 );
    }
    kill( pid, SIGKILL );
    waitpid( pid, 0, 0 );
    return 0;
}

// writes the picture to the file ospath (a plain file name, no driver) in the format its extension says: a 24 bit BMP by ourselves; PNG, JPEG, GIF, ...
// (avstmt_image_ext) by writing a BMP beside it ("name.e99tmp.bmp"), having ImageMagick's convert make the file from it and erasing the BMP. The program
// is "convert" (ENGINE1999_CONVERT names another one, "none" switches this off), or "magick" if there is no "convert".
bool avstmt_write_picture( const uint32_t* pix, int w, int h, const char* ospath, const char** err ) {
    static char errbuf[200];
    char ext[8];
    bool conv = avstmt_image_ext( ospath, ext, sizeof(ext) );
    uint8_t* data = 0; size_t len = 0;
    if ( !bmp_encode24( w, h, pix, &data, &len ) ) {
        *err = "Out of memory";
        return false;
    }
    bool ok = false;
    char tmp[1200];
    const char* target = ospath;
    if ( conv ) {
        if ( strchr( ospath, '%' ) != 0 || strlen( ospath ) + 16 > sizeof(tmp) ) {
            free( data );
            *err = "Illegal argument (file name)";
            return false;
        }
        snprintf( tmp, sizeof(tmp), "%s.e99tmp.bmp", ospath );
        target = tmp;
    }
    FILE* f = fopen( target, "wb" );
    if ( f == 0 ) {
        snprintf( errbuf, sizeof(errbuf), "Can't write the file (%s)", strerror( errno ) );
        *err = errbuf;
    } else {
        ok = fwrite( data, 1, len, f ) == len;
        if ( fclose( f ) != 0 ) {
            ok = false;
        }
        if ( !ok ) {
            *err = "Can't write the file";
        }
    }
    free( data );
    if ( !ok || !conv ) {
        if ( !ok && f != 0 ) {
            unlink( target );
        }
        return ok;
    }
    char in[1220], out[1220];
    snprintf( in, sizeof(in), "bmp:%s", tmp );
    snprintf( out, sizeof(out), "%s:%s", ext, ospath );       // (the format in front: a file name can't be taken for an option or a coder)
    const char* env = getenv( "ENGINE1999_CONVERT" );
    const char* progs[3] = { "convert", "magick", 0 };
    if ( env != 0 && env[0] != '\0' ) {
        progs[0] = env; progs[1] = 0;
    }
    int r = -1;
    if ( progs[0] != 0 && strcmp( progs[0], "none" ) != 0 ) {
        for ( int i=0; progs[i] != 0 && r < 0; ++i ) {
            char* argv[4] = { (char*) progs[i], in, out, 0 };
            r = avstmt_run( argv );
        }
    }
    unlink( tmp );
    if ( r < 0 ) {
        *err = "Can't make the picture: ImageMagick's convert is not installed (or ENGINE1999_CONVERT=none); use a .bmp file";
        return false;
    }
    if ( r == 0 || access( ospath, F_OK ) != 0 ) {
        *err = "Can't make the picture: convert failed";
        return false;
    }
    return true;
}

bool avstmt_screenshot( const char* s, size_t slen, const char* defdrv, const char** err ) {
    static char errbuf[200];
    char name[1100];
    if ( slen == 0 ) {
        shot_autoname( name, sizeof(name), time( 0 ), shot_nextnumber() );
    } else {
        if ( strlen( s ) != slen || slen + 5 > sizeof(name) ) {
            *err = "Illegal argument (file name)";
            return false;
        }
        memcpy( name, s, slen + 1 );
        const char* base = strrchr( name, '/' );            // (no extension: ".bmp")
        base = base ? base + 1 : name;
        const char* colon = strrchr( base, ':' );
        if ( colon ) base = colon + 1;
        if ( strchr( base, '.' ) == 0 && *base != 0 ) {
            strcat( name, ".bmp" );
        }
    }
    char ext[8];
    const char* ospath = 0;
    if ( avstmt_image_ext( name, ext, sizeof(ext) ) ) {         // PNG, JPEG, ...: through convert (the file driver only, checked like a write)
        iodrv_t* drv = 0;
        if ( !iodev_resolve( name, defdrv, &drv, &ospath, err ) ) {
            return false;
        }
        if ( drv == 0 || strcmp( drv->name, "file" ) != 0 ) {
            *err = "Not supported by device";
            return false;
        }
        if ( !iodev_allowed( "write", drv, ospath ) ) {
            *err = "Permission denied";
            return false;
        }
    }
    size_t cap = (size_t) SHOT_MAXW * (size_t) SHOT_MAXH;
    uint32_t* pix = (uint32_t*) malloc( sizeof(uint32_t) * cap );
    if ( pix == 0 ) {
        *err = "Out of memory";
        return false;
    }
    uint8_t* data = 0; size_t len = 0;
    const char* ioerr = 0;
    int w = 0, h = 0;
    bool ok = shot_grab_size( pix, cap, &w, &h );
    if ( !ok ) {
        *err = "Screenshot failed (no picture)";
    } else if ( ospath != 0 ) {
        const char* werr = 0;
        ok = avstmt_write_picture( pix, w, h, ospath, &werr );
        if ( !ok ) {
            snprintf( errbuf, sizeof(errbuf), "%s", werr ? werr : "Can't write the file" );
            *err = errbuf;
        }
    } else if ( !bmp_encode24( w, h, pix, &data, &len ) ) {
        *err = "Out of memory";
        ok = false;
    } else if ( !iodev_write_all( name, defdrv, data, len, &ioerr ) ) {
        snprintf( errbuf, sizeof(errbuf), "%s", ioerr ? ioerr : "Can't write the file" );
        *err = errbuf;
        ok = false;
    }
    free( data );
    free( pix );
    return ok;
}

bool avstmt_read_picture( const char* ospath, uint32_t** pix, int* w, int* h, const char** err ) {
    static char errbuf[200];
    char tmp[1200];
    tmp[0] = '\0';
    const char* path = ospath;
    FILE* f = fopen( ospath, "rb" );
    if ( f == 0 ) {
        snprintf( errbuf, sizeof(errbuf), "Can't read the file (%s)", strerror( errno ) );
        *err = errbuf;
        return false;
    }
    int m0 = fgetc( f ), m1 = fgetc( f );
    fclose( f );
    if ( !( m0 == 'B' && m1 == 'M' ) ) {                     // not a BMP: convert makes one (in the temporary folder)
        const char* td = getenv( "TMPDIR" );
        snprintf( tmp, sizeof(tmp), "%s/e99read-XXXXXX", td != 0 && td[0] != '\0' ? td : "/tmp" );
        int fd = mkstemp( tmp );
        if ( fd < 0 ) {
            *err = "Can't make a temporary file";
            return false;
        }
        close( fd );
        char in[1220], out[1220];
        snprintf( in, sizeof(in), "%s", ospath[0] == '-' ? "./" : "" );
        snprintf( in + strlen( in ), sizeof(in) - strlen( in ), "%s", ospath );
        snprintf( out, sizeof(out), "bmp:%s", tmp );
        const char* env = getenv( "ENGINE1999_CONVERT" );
        const char* progs[3] = { "convert", "magick", 0 };
        if ( env != 0 && env[0] != '\0' ) {
            progs[0] = env; progs[1] = 0;
        }
        int r = -1;
        if ( strcmp( progs[0], "none" ) != 0 ) {
            for ( int i=0; progs[i] != 0 && r < 0; ++i ) {
                char* argv[4] = { (char*) progs[i], in, out, 0 };
                r = avstmt_run( argv );
            }
        }
        if ( r != 1 ) {
            unlink( tmp );
            *err = r < 0 ? "Can't read the picture: ImageMagick's convert is not installed (or ENGINE1999_CONVERT=none); use a .bmp file" : "Can't read the picture (convert failed)";
            return false;
        }
        path = tmp;
    }
    uint8_t* data = 0; size_t len = 0;
    bool ok = false;
    f = fopen( path, "rb" );
    if ( f != 0 ) {
        fseek( f, 0, SEEK_END );
        long n = ftell( f );
        rewind( f );
        if ( n > 0 && n < 256L * 1024L * 1024L && ( data = (uint8_t*) malloc( (size_t) n ) ) != 0 ) {
            len = fread( data, 1, (size_t) n, f );
            ok = len == (size_t) n;
        }
        fclose( f );
    }
    if ( tmp[0] != '\0' ) {
        unlink( tmp );
    }
    if ( !ok ) {
        free( data );
        *err = "Can't read the file";
        return false;
    }
    bmp_image_t img;
    const char* berr = 0;
    ok = bmp_decode( data, len, &img, &berr );
    free( data );
    if ( !ok ) {
        snprintf( errbuf, sizeof(errbuf), "%s", berr ? berr : "Bad picture file" );
        *err = errbuf;
        return false;
    }
    free( img.idx );
    *pix = img.argb;
    *w = img.w;
    *h = img.h;
    return true;
}

bool avstmt_dump_write( const char* s, size_t slen, const char* defdrv, const void* data, size_t len, const char** err ) {
    static char errbuf[200];
    if ( slen == 0 || strlen( s ) != slen ) {
        *err = "Illegal argument (file name)";
        return false;
    }
    const char* ioerr = 0;
    if ( !iodev_write_all( s, defdrv, data, len, &ioerr ) ) {
        snprintf( errbuf, sizeof(errbuf), "%s", ioerr ? ioerr : "Can't write the file" );
        *err = errbuf;
        return false;
    }
    return true;
}

bool avstmt_dump_text( const char* s, size_t slen, const char* defdrv, const char** err ) {
    int w = 0, h = 0;
    txtscr_getscreensize( &w, &h );
    if ( w < 1 || h < 1 ) {
        *err = "No text screen";
        return false;
    }
    char* row = (char*) malloc( (size_t) w + 1U );
    char* out = (char*) malloc( (size_t) h * ( (size_t) w * 4U + 1U ) + 1U );       // (a Latin-9 byte is at most 3 bytes of UTF-8)
    if ( row == 0 || out == 0 ) {
        free( row ); free( out );
        *err = "Out of memory";
        return false;
    }
    size_t n = 0;
    for ( int y=0; y < h; ++y ) {
        for ( int x=0; x < w; ++x ) {
            unsigned c = TXTSCR_CELL_CHR( txtscr_getdisplaycell( y, x ) );
            row[x] = (char)( c < 32 || c == 127 ? ' ' : c );
        }
        int e = w;
        while ( e > 0 && row[e-1] == ' ' ) --e;
        n += keyseq_latin9_to_utf8( row, (size_t) e, out + n );
        out[n++] = '\n';
    }
    bool ok = avstmt_dump_write( s, slen, defdrv, out, n, err );
    free( row ); free( out );
    return ok;
}

bool avstmt_capture( int op, int kind, const char* s, size_t slen, const char* defdrv, const char** err ) {
    static char errbuf[200];
    switch ( op ) {
        case GFXOP_CAPFORMAT:
            if ( strlen( s ) != slen ) {
                *err = "Illegal argument";
                return false;
            }
            return kind == 2 ? avcap_set_video_format( s, err ) : avcap_set_audio_format( s, err );
        case GFXOP_CAPEND:                      // (a movie ends when either of its parts is named; ending none is no error)
            if ( kind & 2 ) {
                avcap_video_end();
            }
            if ( kind & 1 ) {
                avcap_audio_end();
            }
            return true;
        case GFXOP_CAPBEGIN:
            break;
        default:
            *err = "Unknown statement";
            return false;
    }
    if ( kind < 1 || kind > 3 ) {
        *err = "Illegal argument";
        return false;
    }
    const char* path = 0;
    if ( slen > 0 ) {
        iodrv_t* drv = 0;
        if ( strlen( s ) != slen ) {
            *err = "Illegal argument (file name)";
            return false;
        }
        if ( !iodev_resolve( s, defdrv, &drv, &path, err ) ) {
            return false;
        }
        if ( drv == 0 || strcmp( drv->name, "file" ) != 0 ) {
            *err = "Not supported by device";
            return false;
        }
        if ( !iodev_allowed( "write", drv, path ) ) {
            *err = "Permission denied";
            return false;
        }
    }
    const char* cerr = 0;
    bool ok = kind == 1 ? avcap_audio_begin( path, 0, 0U, &cerr ) : avcap_video_begin( path, kind == 3, 0, 0U, &cerr );
    if ( !ok ) {
        snprintf( errbuf, sizeof(errbuf), "%s", cerr != 0 ? cerr : "Can't begin the capture" );
        *err = errbuf;
        return false;
    }
    return true;
}
