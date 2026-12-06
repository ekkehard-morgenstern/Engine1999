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

#include "picdiff.h"

static int pd_abs( int v ) {
    return v < 0 ? -v : v;
}

void picdiff_compare( const uint32_t* a, const uint32_t* b, int w, int h, int tol, picdiff_t* res, uint32_t* diff ) {
    res->bad = 0;
    res->maxdiff = 0;
    res->x0 = w; res->y0 = h; res->x1 = -1; res->y1 = -1;
    for ( int y=0; y < h; ++y ) {
        for ( int x=0; x < w; ++x ) {
            size_t i = (size_t) y * (size_t) w + (size_t) x;
            uint32_t p = a[i], q = b[i];
            int d = pd_abs( (int)( ( p >> 16 ) & 255U ) - (int)( ( q >> 16 ) & 255U ) );
            int e = pd_abs( (int)( ( p >> 8 ) & 255U ) - (int)( ( q >> 8 ) & 255U ) );
            int f = pd_abs( (int)( p & 255U ) - (int)( q & 255U ) );
            if ( e > d ) d = e;
            if ( f > d ) d = f;
            if ( d > res->maxdiff ) res->maxdiff = d;
            bool bad = d > tol;
            if ( bad ) {
                ++res->bad;
                if ( x < res->x0 ) res->x0 = x;
                if ( x > res->x1 ) res->x1 = x;
                if ( y < res->y0 ) res->y0 = y;
                if ( y > res->y1 ) res->y1 = y;
            }
            if ( diff != 0 ) {
                uint32_t g = ( ( ( p >> 16 ) & 255U ) * 30U + ( ( p >> 8 ) & 255U ) * 59U + ( p & 255U ) * 11U ) / 100U / 3U;    // a dim grey
                diff[i] = bad ? UINT32_C(0xFFFF0000) : UINT32_C(0xFF000000) | g << 16 | g << 8 | g;
            }
        }
    }
}
