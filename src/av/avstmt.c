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
