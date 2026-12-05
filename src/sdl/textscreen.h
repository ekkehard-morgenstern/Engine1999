#pragma once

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

#ifndef TEXTSCREEN_H
#define TEXTSCREEN_H        1

#ifndef STDTYPES_H
#include "stdtypes.h"
#endif

#define TXTSCR_WIDTH    80      // the size of the screens of the window (and the default of txtscr_init())
#define TXTSCR_HEIGHT   25
#define TXTSCR_MAXW     400     // the largest screen the console host can follow
#define TXTSCR_MAXH     200
#define TXTSCR_NSCREENS 3       // screen 0: BASIC, screen 1: full-screen editor, screen 2: machine monitor

#define TXTSCR_FGCOL    1
#define TXTSCR_BGCOL    0

#define TXTSCR_MAKECELL(c,b,f) ( \
( ((uint32_t)(b)) << UINT8_C(16) ) | \
( ((uint32_t)(f)) << UINT8_C(8)  ) | \
(  (uint32_t)(c)                 ) )

#define TXTSCR_CELL_BG(n) \
    ( (uint8_t)( ( (n) >> UINT8_C(16) ) & UINT32_C(0XFF) ) )

#define TXTSCR_CELL_FG(n) \
    ( (uint8_t)( ( (n) >> UINT8_C(8) ) & UINT32_C(0XFF) ) )

#define TXTSCR_CELL_CHR(n) \
    ( (uint8_t)( (n) & UINT32_C(0XFF) ) )

// Cell flags (bits 24..31; the getters below don't return them, txtscr_getflags() does):
//   TXTSCR_EMPTY  the cell was not written since the screen was cleared / the row was scrolled in (it looks like a space in the blank colors)
//   TXTSCR_WRAP   on the last cell of a row: the text continues in the first cell of the next row
#define TXTSCR_EMPTY    UINT32_C(0X01000000)
#define TXTSCR_WRAP     UINT32_C(0X02000000)
#define TXTSCR_FLAGS    UINT32_C(0XFF000000)

typedef uint32_t textcell_t;

bool txtscr_enablecursor( bool enable );
bool txtscr_blinkcursor( void );
void txtscr_getsize( int* outsx, int* outsy );        // size of the viewport
void txtscr_getscreensize( int* outw, int* outh );     // size of the screens (TXTSCR_WIDTH x TXTSCR_HEIGHT unless txtscr_resize() changed it)
void txtscr_setresizereserve( int rows );              // the selected screen: a resize keeps its cursor row above the last 'rows' rows (the monitor's help bar)
int txtscr_resizeshift( void );                        // how many rows the contents of the selected screen moved up at the last resize (the cursor row stays on the screen)
void txtscr_resize( int w, int h );                    // console host: the screens follow the terminal (see textscreen.c); not used by the window
void txtscr_getcursor( int* outx, int* outy );

void txtscr_init( void );

// Two screens (cells, pen/paper, cursor, viewport each) exist; the selected one is drawn and written to.
// The viewport is the rectangle in which output, the cursor and scrolling live: coordinates of txtscr_write(),
// txtscr_print(), txtscr_locate() and the cursor are relative to it, text that runs over its right edge continues in the
// next viewport row, and scrolling moves only the viewport. The default is the whole screen. Setting a viewport
// puts the cursor at its top left corner.
bool txtscr_select( int n );
int txtscr_selected( void );
bool txtscr_setviewport( int x, int y, int w, int h );      // false if it doesn't lie on the screen
void txtscr_resetviewport( void );
void txtscr_getviewport( int* outx, int* outy, int* outw, int* outh );
void txtscr_setcolors( int bg, int fg );    // paper and pen of the selected screen (what -1 means in txtscr_write/print)
void txtscr_getcolors( int* outbg, int* outfg );
void txtscr_setblank( int bg, int fg );     // colors scrolling and txtscr_clear() fill with (default: TXTSCR_BGCOL/FGCOL)
textcell_t txtscr_getcell( int y, int x );  // relative to the viewport; 0 outside of it
textcell_t txtscr_getrawcell( int y, int x ); // relative to the screen (for painters); 0 outside
uint32_t txtscr_getflags( int y, int x );   // TXTSCR_EMPTY / TXTSCR_WRAP of a cell, relative to the viewport; 0 outside of it
bool txtscr_isempty( int y, int x );
bool txtscr_iswrapped( int y, int x );
void txtscr_setwrap( int y, int x, bool wrap );     // sets / clears WRAP of a cell (viewport relative)
void txtscr_setempty( int y, int x );               // the cell becomes a blank (empty) cell
void txtscr_getabscursor( int* outx, int* outy );    // the cursor relative to the screen
void txtscr_clear( void );                  // fills the viewport with blanks, cursor to its top left

// Overlays of the selected screen: drawn by the renderers, not stored in the cells (so they are never saved, read back or printed).
// The status line replaces the bottom row of the screen; the highlight draws the screen rows first..last (absolute) with a brighter paper.
void txtscr_setstatus( const char* text, int paper, int pen );       // text 0 = off
bool txtscr_getstatus( char* out, size_t outsize );                  // is it on? (copies the text)
void txtscr_sethighlight( int firstrow, int lastrow );               // firstrow < 0 = off
bool txtscr_gethighlight( int* outfirst, int* outlast );
void txtscr_sethighlightmap( const uint8_t map[256] );               // paper -> brighter paper (0 = computed from the engine's start palette, 30 % toward white)
textcell_t txtscr_getdisplaycell( int y, int x );                    // a cell as drawn, overlays applied (absolute; flags removed; 0 outside)

void txtscr_render( uint8_t* target );
void txtscr_render_cells( uint8_t* target, int w, int h );     // the console's render thread: w x h cells of the selected screen, bounded (see textscreen.c)

// areas of the viewport (coordinates relative to it, corners in any order, clipped); -1 leaves a part of a cell as it is
void txtscr_fill( int x1, int y1, int x2, int y2, int ch, int fg, int bg );
void txtscr_copy( int x1, int y1, int x2, int y2, int tx, int ty );        // the area to tx,ty; may overlap
void txtscr_invert( int x1, int y1, int x2, int y2 );                       // pen and paper of the cells swapped
// the whole selected screen (not the viewport) as 4 bytes per cell (character, pen, paper, 0); returns the size needed
size_t txtscr_save( uint8_t* out, size_t outsize );
bool txtscr_restore( const uint8_t* data, size_t size );
// redefines a character of the font (12 rows, bit 7 = left); the font is shared by all screens
void txtscr_defchar( int code, const uint8_t rows[12] );
void txtscr_resetcolors( void );                                            // pen, paper and the blank colors of the selected screen back to the defaults (the contents stay)
void txtscr_resetfont( void );                                              // all characters back to the built-in font
const uint8_t* txtscr_builtin_font( void );                                 // the built-in font (256 * 12 bytes), never changed by txtscr_defchar()
const uint8_t* txtscr_font( void );                                         // 256 * 12 bytes

int txtscr_write( int y, int x, int bg, int fg, const char* text, int len );
void txtscr_locate( int x, int y );
void txtscr_scrolldown( void );
void txtscr_backspace( void );
void txtscr_rubout( void );
void txtscr_scrollup( void );
void txtscr_print( int y, int x, int bg, int fg, const char* text );
void txtscr_print_n( int y, int x, int bg, int fg, const char* text, size_t len );     // zero bytes are characters
void txtscr_printf( int y, int x, int bg, int fg, const char* fmt, ... );

#endif
