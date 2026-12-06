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

#ifndef PICDIFF_H
#define PICDIFF_H   1

#include "stdtypes.h"

/*
Comparing two pictures (roadmap item 105, "Useful tools for Claude Code"): turns a visual regression into a check. A pixel differs when any of its red, green
or blue parts differs by more than the tolerance (0 .. 255). No SDL, no I/O: the script runner (sdlscript.c: "compare", "pixel") and the tests use it.
*/

typedef struct {
    long    bad;            // pixels that differ by more than the tolerance
    int     maxdiff;        // the largest difference of a colour part anywhere (0 .. 255)
    int     x0, y0, x1, y1; // the bounding box of the differing pixels (x1 < x0: none)
} picdiff_t;

// both pictures are w x h, 0xAARRGGBB (alpha is ignored); diff, if not 0, receives a picture of the same size: unchanged pixels dimmed, differing ones red
void picdiff_compare( const uint32_t* a, const uint32_t* b, int w, int h, int tol, picdiff_t* res, uint32_t* diff );

#endif
