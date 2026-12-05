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

#ifndef SHOT_H
#define SHOT_H   1

#include "stdtypes.h"

/*
Screenshots (roadmap item 82; no SDL, no VM, no I/O except shot_write_file()). The screen thread owns the layer memories, so the picture is always composed
there: shot_compose() draws the layers (8 bit pictures with an ARGB palette each) over the backdrop, in priority order, with the same alpha blending as the
renderer, into a 640 x 300 buffer of opaque ARGB pixels. Two ways to get a picture out of the layers, both without locks:

  - A program's SCREENSHOT [file$]: the program thread calls shot_grab() (it asks by an atomic word and waits, at most about 1 s, until the
    picture was composed into the slot's buffer and says so) and writes the BMP itself with the I/O layer (policy, drivers), so a file name
    outside the program's folder is asked about in the program's thread as everywhere else. In the window the capture thread copies the layers
    when it sees the request and the compose thread (avcomp.h) composes and serves them; the screen thread does nothing for it.
  - The screenshot key (PrtScr): the screen thread counts the press; the capture and the compose thread make the picture and post it to the AV
    thread (av.h), which writes shot-YYYYMMDD-HHMMSS-n.bmp in the current directory.
The console host's render thread (conrender.h) serves the same requests with the picture of its text screen (its size follows the terminal).

The picture is the composed layers, not the window (no scaling, no letterbox bars, the mouse pointer sprite is in it when it is shown).
*/

#define SHOT_WIDTH      640
#define SHOT_HEIGHT 300

typedef struct _shot_layer_t {
    const uint8_t*  mem;                // SHOT_WIDTH * SHOT_HEIGHT palette indices
    const uint32_t* pal;                // 256 ARGB entries
    bool            enabled;
    uint8_t         priority;           // drawn in ascending order (every number 0..n-1 once)
    const uint32_t* argb;               // or (when not 0, then mem and pal are not used): a 32 bit layer, SHOT_WIDTH * SHOT_HEIGHT ARGB pixels
} shot_layer_t;

// draws n layers over the backdrop (ARGB, opaque) into out (SHOT_WIDTH * SHOT_HEIGHT opaque ARGB pixels)
void shot_compose( const shot_layer_t* lay, int n, uint32_t backdrop, uint32_t* out );

// "shot-YYYYMMDD-HHMMSS-n.bmp" for the time t (local time); n is a running number (1, 2, ...) that keeps two shots in one second apart
void shot_autoname( char* buf, size_t size, time_t t, unsigned n );
unsigned shot_nextnumber( void );       // 1, 2, 3 ... (atomic)

// 24 bit BMP of the pixels (the alpha is ignored); *pout is malloc()ed
bool shot_encode( const uint32_t* argb, uint8_t** pout, size_t* plen );
// writes the BMP of the pixels to the file (plain stdio, the current directory unless the name has a path); false with *err
bool shot_write_file( const char* name, const uint32_t* argb, const char** err );

// -- program thread <-> screen thread --------------------------------------------------------------------------
// the program thread: asks for a picture and waits for it (false after about 1 s: nobody serves requests, e.g. no screen thread); out gets SHOT_WIDTH * SHOT_HEIGHT pixels
bool shot_grab( uint32_t* out );
// the same for a picture of any size up to cap pixels (the console host's screen follows the terminal): *pw x *ph pixels; false if none came or it did not fit
bool shot_grab_size( uint32_t* out, size_t cap, int* pw, int* ph );
#define SHOT_MAXW   1600            // the largest picture a host serves (the console host: 200 x 100 cells of 8 x 12)
#define SHOT_MAXH   1200
// the screen thread (or the console's render thread), once per frame, with the picture composed from the current layers: serves a request of the
// program thread; returns true when it did (the caller composes only when shot_wanted() says so)
bool shot_wanted( void );
void shot_serve( const uint32_t* composed );                            // SHOT_WIDTH x SHOT_HEIGHT
bool shot_serve_size( const uint32_t* composed, int w, int h );
#endif
