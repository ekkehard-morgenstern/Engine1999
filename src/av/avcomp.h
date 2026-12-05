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

#pragma once

#ifndef AVCOMP_H
#define AVCOMP_H    1

#include "stdtypes.h"
#include "avq.h"

/*
The compose thread of the captures (owner's design, 2026-12-05). The thread that shows the picture (the window's screen thread) does no work
for a capture: a capture thread of the host copies the layers as they are (a snapshot: an AVM_LAYERS message), and this thread composes the
snapshots into pictures and hands them on:
  - AVSNAP_VIDEO: a frame of the running video capture (avcap_video_take(), avcap_video_post(), to the AV thread). A snapshot that a newer one
    already follows in the queue, or that came too late (av_late()), is dropped and counted (avcap_video_dropped()).
  - AVSNAP_SHOTKEY: the screenshot key: the picture goes to the AV thread, which saves it under a generated name.
  - AVSNAP_SHOT: the SCREENSHOT statement: the picture is served to the program's thread (shot_serve_size()). avcomp_shot_busy() is true from
    the avcomp_post() of such a snapshot until it was served, so the capture thread posts one per request.
Screenshots are never dropped. The snapshots come in through a lock-free queue sorted by their times (avq.h); the thread polls it every 2 ms.
The pictures are SHOT_WIDTH x SHOT_HEIGHT (shot.h).

The snapshot (the data of an AVM_LAYERS message): an avsnap_t, followed by the layers' contents at the byte offsets it gives.
*/

#define AVSNAP_MAXLAYERS    8

enum { AVSNAP_VIDEO = 0, AVSNAP_SHOTKEY, AVSNAP_SHOT };

typedef struct _avsnap_layer_t {
    size_t  mem;            // byte offset of SHOT_WIDTH * SHOT_HEIGHT palette indices (0: none)
    size_t  pal;            // ... of 256 ARGB entries
    size_t  argb;           // ... of SHOT_WIDTH * SHOT_HEIGHT ARGB pixels (a 32 bit layer; 0: none)
    bool    enabled;
} avsnap_layer_t;

typedef struct _avsnap_t {
    int             purpose;                // AVSNAP_*
    int             n;                      // layers, from the back to the front
    uint32_t        backdrop;               // ARGB
    avsnap_layer_t  lay[AVSNAP_MAXLAYERS];
} avsnap_t;

bool avcomp_start( void );          // starts the thread (a second call does nothing); false if it can't
void avcomp_stop( void );           // composes what is queued (the video snapshots are dropped), ends the thread
bool avcomp_post( avmsg_t* m );     // any thread: hands over an AVM_LAYERS message (false, m freed: the thread does not run)
bool avcomp_shot_busy( void );      // an AVSNAP_SHOT snapshot was posted and is not served yet

#endif
