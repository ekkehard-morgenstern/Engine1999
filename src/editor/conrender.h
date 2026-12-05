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

#ifndef CONRENDER_H
#define CONRENDER_H   1

#include "stdtypes.h"

/*
The console host's render thread (roadmap item 83 step 4, owner's design point 5 of 2026-11-08): while engine1999c runs in screen mode, a thread of
its own draws the text screen that the terminal shows (txtscr_render_cells(): the Engine's 8 x 12 font, the start palette) into pictures, as the
window's capture and compose threads make its pictures, and hands them on:
  - to a program's SCREENSHOT (it serves the request slot of shot.h; the picture is as big as the screen: columns * 8 x rows * 12 pixels, at most
    SHOT_MAXW x SHOT_MAXH);
  - to a video capture (avcap.h: it is the video source; a frame when one is due and the picture changed since the last one).
It never writes the screens and takes no lock: it reads them as the screen thread of the window does (a picture may be torn while the program
writes; the cells are fixed arrays of the largest size, so nothing it reads is ever freed). The program thread is never stopped for it.
*/

bool conrender_start( void );       // the thread runs (screen mode begins); false if it could not start
void conrender_stop( void );        // ends a video capture, then the thread (screen mode ends)
bool conrender_running( void );

#endif
