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

#ifndef FIXCLOCK_H
#define FIXCLOCK_H   1

#include "stdtypes.h"

/*
The fixed step clock (roadmap item 100, "Useful tools for Claude Code"; window host option --fixedstep[=HZ], default 60). Time is a counter of screen frames
times a step instead of the wall clock, and the screen thread and the program thread take turns, so the same program with the same input gives the same
pictures and the same TIMER / TI / AFTER / EVERY / WAIT / FRAME behaviour on every run, and "waitframes N" of a script is exact (no sleeping: the frames run as
fast as the program lets them). No SDL, no VM; shared state is atomic words.

What the program sees: fixclock_ns() (TIMER, TI, the due times of AFTER / EVERY, WAIT) advances by one step each frame. The turn taking:
  - the program thread says when it waits for the clock (WAIT, FRAME): fixclock_park( t ) with the tick t it has looked at, fixclock_unpark() when it goes on;
  - the screen thread, once per frame before it draws, calls fixclock_sync(): it waits until the program is parked at the current tick (it has done all its
    work for this tick) or the prompt waits for a line (idle), draws, and then calls fixclock_tick(), which advances the clock one step.
So a picture shows the program's state at the end of its frame, never a half drawn one. A program that does not wait (a long computation, a busy loop on
INKEY$) cannot park: after 1 s of real time the screen thread gives up waiting, warns once on standard error and runs free (the clock follows real time at the
frame rate) until the program parks again; that frame is not reproducible. The audio clock, the AV capture's time stamps, the 3D renderer's own timers and the
mouse pointer's show / hide timer stay on the wall clock. RANDOMIZE without a seed takes the fixed clock (RND is reproducible). The console host has no
frames and no such option; programs made with BUILD never get it (their runtime takes no such switch).
*/

void fixclock_enable( int hz );             // 1 .. 1000 steps a second (the host, before the screen starts)
bool fixclock_on( void );
uint64_t fixclock_ns( void );               // the program's time in ns: ticks * step (0 and wall time never mix: only when on)
uint64_t fixclock_ticks( void );
// the program thread
void fixclock_park( uint64_t tick );        // it waits for the clock and has looked at this tick (read fixclock_ticks() BEFORE testing the wait condition)
void fixclock_unpark( void );
// the screen thread: returns true when the program was parked (the frame was due only when it was; the caller then does not pace by the wall clock)
bool fixclock_sync( bool (*idle)( void ) );
void fixclock_tick( void );

#endif
