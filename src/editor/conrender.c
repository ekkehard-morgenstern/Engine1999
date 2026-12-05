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

#include "conrender.h"
#include "textscreen.h"
#include "conscr.h"
#include "shot.h"
#include "avcap.h"
#include "avq.h"
#include <pthread.h>

#define CR_MAXCOLS  ( SHOT_MAXW / 8 )
#define CR_MAXROWS  ( SHOT_MAXH / 12 )

static int          cr_state = 0;           // atomic: 0 off, 1 running, 2 stopping
static pthread_t    cr_th;
// the thread's own
static uint8_t*     cr_cells = 0;           // the drawn screen: palette entries, SHOT_MAXW * SHOT_MAXH at most
static uint8_t*     cr_last = 0;            // the picture of the last frame of a capture
static uint32_t*    cr_argb = 0;            // a screenshot's pixels
static int          cr_lastw = 0, cr_lasth = 0;
static uint32_t     cr_pal[256];

// the screen's size in cells now (bounded)
static void cr_size( int* cols, int* rows ) {
    txtscr_getscreensize( cols, rows );
    if ( *cols < 1 ) *cols = 1;
    if ( *rows < 1 ) *rows = 1;
    if ( *cols > CR_MAXCOLS ) *cols = CR_MAXCOLS;
    if ( *rows > CR_MAXROWS ) *rows = CR_MAXROWS;
}

// the w x h picture of palette entries into an ow x oh picture of ARGB pixels (cut off or filled with black)
static void cr_topixels( const uint8_t* src, int w, int h, uint32_t* out, int ow, int oh ) {
    for ( int y=0; y < oh; ++y ) {
        uint32_t* d = out + (size_t) y * (size_t) ow;
        if ( y >= h ) {
            for ( int x=0; x < ow; ++x ) d[x] = UINT32_C(0xFF000000);
            continue;
        }
        const uint8_t* s = src + (size_t) y * (size_t) w;
        int n = w < ow ? w : ow;
        for ( int x=0; x < n; ++x ) d[x] = cr_pal[ s[x] ];
        for ( int x=n; x < ow; ++x ) d[x] = UINT32_C(0xFF000000);
    }
}

static void* cr_main( void* arg ) {
    (void) arg;
    while ( __atomic_load_n( &cr_state, __ATOMIC_ACQUIRE ) == 1 ) {
        int cols = 0, rows = 0;
        cr_size( &cols, &rows );
        int pw = cols * 8, ph = rows * 12;
        avcap_set_video_source( pw, ph );                   // (the size of the next capture; a running one keeps its own)
        if ( shot_wanted() ) {
            txtscr_render_cells( cr_cells, cols, rows );
            cr_topixels( cr_cells, pw, ph, cr_argb, pw, ph );
            shot_serve_size( cr_argb, pw, ph );
        }
        bool first = false;
        if ( avcap_video_due( &first ) ) {
            txtscr_render_cells( cr_cells, cols, rows );
            size_t n = (size_t) pw * (size_t) ph;
            if ( first || pw != cr_lastw || ph != cr_lasth || memcmp( cr_cells, cr_last, n ) != 0 ) {
                avmsg_t* m = avcap_video_take();
                if ( m != 0 ) {
                    cr_topixels( cr_cells, pw, ph, (uint32_t*) m->data, m->w, m->h );
                    avcap_video_post( m );
                    memcpy( cr_last, cr_cells, n );
                    cr_lastw = pw; cr_lasth = ph;
                }
            }
        }
        struct timespec ts = { 0, 4000000L };               // 4 ms: well inside a frame of 1/30 s
        nanosleep( &ts, 0 );
    }
    return 0;
}

bool conrender_running( void ) {
    return __atomic_load_n( &cr_state, __ATOMIC_ACQUIRE ) == 1;
}

bool conrender_start( void ) {
    if ( __atomic_load_n( &cr_state, __ATOMIC_ACQUIRE ) != 0 ) {
        return true;
    }
    size_t n = (size_t) SHOT_MAXW * (size_t) SHOT_MAXH;
    if ( cr_cells == 0 ) {                  // (made once, kept: a later screen mode uses them again)
        cr_cells = (uint8_t*) calloc( n, 1U );
        cr_last = (uint8_t*) calloc( n, 1U );
        cr_argb = (uint32_t*) calloc( n, sizeof(uint32_t) );
        if ( cr_cells == 0 || cr_last == 0 || cr_argb == 0 ) {
            free( cr_cells ); free( cr_last ); free( cr_argb );
            cr_cells = cr_last = 0; cr_argb = 0;
            return false;
        }
    }
    for ( int i=0; i < 256; ++i ) {
        cr_pal[i] = conscr_visible( i );       // (the colors the terminal shows: translucent entries over the window's start backdrop)
    }
    cr_lastw = cr_lasth = 0;
    __atomic_store_n( &cr_state, 1, __ATOMIC_RELEASE );
    if ( pthread_create( &cr_th, 0, cr_main, 0 ) != 0 ) {
        __atomic_store_n( &cr_state, 0, __ATOMIC_RELEASE );
        return false;
    }
    return true;
}

void conrender_stop( void ) {
    if ( __atomic_load_n( &cr_state, __ATOMIC_ACQUIRE ) != 1 ) {
        return;
    }
    avcap_video_end();                      // (no more frames: a video capture ends with the screen mode)
    __atomic_store_n( &cr_state, 2, __ATOMIC_RELEASE );
    pthread_join( cr_th, 0 );
    avcap_set_video_source( 0, 0 );
    __atomic_store_n( &cr_state, 0, __ATOMIC_RELEASE );
}
