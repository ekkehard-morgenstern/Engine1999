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

#include "sdldump.h"
#include "sdlscreen.h"
#include "textscreen.h"

typedef struct {
    char*   p;
    size_t  n, cap;
    bool    bad;
} dumpbuf_t;

static void db_printf( dumpbuf_t* b, const char* fmt, ... ) {
    va_list ap;
    va_start( ap, fmt );
    char tmp[256];
    int k = vsnprintf( tmp, sizeof(tmp), fmt, ap );
    va_end( ap );
    if ( b->bad || k < 0 || (size_t) k >= sizeof(tmp) ) {
        b->bad = true;
        return;
    }
    if ( b->n + (size_t) k + 1U > b->cap ) {
        size_t nc = b->cap ? b->cap * 2U : 4096U;
        while ( nc < b->n + (size_t) k + 1U ) nc *= 2U;
        char* np = (char*) realloc( b->p, nc );
        if ( np == 0 ) {
            b->bad = true;
            return;
        }
        b->p = np;
        b->cap = nc;
    }
    memcpy( b->p + b->n, tmp, (size_t) k + 1U );
    b->n += (size_t) k;
}

char* sdldump_gfx( size_t* len ) {
    static const char* const names[] = { "background", "tiles", "text", "graphics", "sprites" };
    dumpbuf_t b = { 0, 0, 0, false };
    int tw = 0, th = 0, cx = 0, cy = 0, vx = 0, vy = 0, vw = 0, vh = 0, bg = 0, fg = 0;
    txtscr_getscreensize( &tw, &th );
    sdlscr_text_getcursor( &cx, &cy );
    sdlscr_text_getviewport( &vx, &vy, &vw, &vh );
    sdlscr_text_getcolors( &bg, &fg );
    db_printf( &b, "{\n  \"frame\": %llu,\n", (unsigned long long) sdlscr_getframecnt() );
    db_printf( &b, "  \"screen\": { \"width\": %d, \"height\": %d },\n", SDL_SCREENWIDTH, SDL_SCREENHEIGHT );
    db_printf( &b, "  \"text\": { \"columns\": %d, \"rows\": %d, \"selected\": %d, \"cursor\": { \"x\": %d, \"y\": %d },\n", tw, th, sdlscr_text_selected(), cx, cy );
    db_printf( &b, "    \"viewport\": { \"x\": %d, \"y\": %d, \"width\": %d, \"height\": %d }, \"paper\": %d, \"pen\": %d },\n", vx, vy, vw, vh, bg, fg );
    db_printf( &b, "  \"graphics\": { \"target\": %d, \"mode\": %d },\n", sdlscr_gfx_target(), sdlscr_gfx_getmode() );
    db_printf( &b, "  \"layers\": [\n" );
    for ( int l=0; l < 5; ++l ) {
        db_printf( &b, "    { \"index\": %d, \"name\": \"%s\", \"enabled\": %s, \"priority\": %d,\n      \"palette\": [", l, names[l], sdlscr_layer_enabled( l ) ? "true" : "false", sdlscr_layer_getpriority( l ) );
        for ( int i=0; i < 256; ++i ) {
            db_printf( &b, "%s%s\"#%08X\"", i ? "," : "", i % 8 == 0 ? "\n        " : " ", (unsigned) sdlscr_palette_get( l, i ) );
        }
        db_printf( &b, "\n      ] }%s\n", l < 4 ? "," : "" );
    }
    db_printf( &b, "  ],\n  \"sprites\": [" );
    int ns = 0;
    for ( int i=0; i < 256; ++i ) {
        int x = 0, y = 0;
        if ( !sdlscr_sprite_active( i ) || !sdlscr_sprite_getpos( i, &x, &y ) ) continue;
        db_printf( &b, "%s\n    { \"n\": %d, \"x\": %d, \"y\": %d, \"image\": %d }", ns ? "," : "", i, x, y, sdlscr_sprite_getimage( i ) );
        ++ns;
    }
    db_printf( &b, "%s]\n}\n", ns ? "\n  " : "" );
    if ( b.bad ) {
        free( b.p );
        return 0;
    }
    *len = b.n;
    return b.p;
}
