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

#ifndef SDLSCRIPT_H
#define SDLSCRIPT_H   1

#include "stdtypes.h"
#include <SDL2/SDL.h>

/*
Scripted input for the window host (roadmap item 99, "Useful tools for Claude Code"): "engine1999 --script=FILE" feeds a text file of timed events -- keys,
typed text, mouse, screenshots, waits -- to the window as if somebody operated it, so a window test needs no X server tools (XTest) and no typing helper.
The events are SDL events pushed from a thread of their own (SDL_PushEvent), so everything above the event loop (line input, KEY(), ON KEY, MOUSE, the capture
keys) behaves as with a real keyboard and mouse. The module is part of the HOST, not of the language: there is no statement for it, and a program made with
BUILD does not take the option (run_embedded() in engine1999.c never looks for it; the runtime's own switches are --engine1999-*), so a script can never
drive a built executable. The console host reads its input from stdin or the terminal and has no use for it (docs/console-host.md).

The file: one command a line, '#' starts a comment, words are separated by blanks, a "quoted string" has the escapes \n \r \t \e \\ \" \xHH:
    wait MS                         wait (wall clock)
    waitframes N                    wait N screen frames
    waitprompt [MS]                 wait until the prompt (or INPUT) waits for a line again: first until it was busy (at most 200 ms), then until it waits for
                                    100 ms (MS: the time-out, default 30000)
    waittext "text" [MS]            wait until the text screen shows the text in one row (default 30000 ms)
    type "text"      typeln "text"  type the text (typeln adds RETURN); \n is the key RETURN, \t TAB, \e ESC
    typedelay MS                    the pause after each typed character (default 5; the text is also held back while six key events wait in SDL's queue: the line input drops keys beyond 16 queued)
    key NAME[+mod...] [HOLD_MS]     press and release (default hold 40 ms): RETURN ESC TAB BACKSPACE DELETE INSERT HOME END PGUP PGDN UP DOWN LEFT RIGHT SPACE
                                    F1..F12 PAUSE PRINT LSHIFT RSHIFT LCTRL RCTRL LALT RALT or a single character; mods: shift ctrl alt gui (ctrl+c, ctrl+shift+p)
    keydown NAME[+mod...]  keyup NAME[+mod...]      hold / release
    mouse X Y                       move the pointer (the 640 x 300 screen's pixels)
    mousedown [left|right|middle]  mouseup [...]  click [left|right|middle] [X Y]   (no button: left)
    wheel N                         the mouse wheel, N steps (negative: down)
    shot FILE                       a screenshot of the composed layers (.bmp; .png, .jpg, ... through ImageMagick's convert, see avstmt.h)
    dumptext FILE                   the text screen as plain text (UTF-8)
    echo TEXT...                    a line to standard error (to see how far a script got)
    quit [STATUS]                   end the engine with this exit status (default 0)
A script that ends without "quit" leaves the engine running. A command that fails (a wait that times out, a shot that can't be made) prints
"script FILE:LINE: ..." to standard error and ends the engine with exit status 3. A syntax error is found before the window opens (exit status 2).
The pushed key events do not change SDL's keyboard state; for the modifiers the module sets SDL's modifier state (SDL_SetModState) around the key, which is
what the line input and the break key (Ctrl+C) look at. Joystick events are not scripted.
*/

// reads and checks the whole file; false with a message (with "FILE:LINE: ") in err
bool sdlscript_load( const char* file, char* err, size_t errsize );
// starts the thread that runs the loaded script (after sdl_init(); once)
void sdlscript_start( void );
bool sdlscript_loaded( void );

// Recording (roadmap item 106, "engine1999 --record=FILE"): the screen thread hands every input event it takes from SDL to sdlscript_record(), which writes it as a
// script command with the frame it came in: "atframe N" (frames since the start), then rawkey down|up SYM MODS REPEAT, rawtext "...", rawmouse X Y STATE (the last
// motion of a frame), rawbutton down|up BUTTON X Y, rawwheel Y. The file is a script: --script=FILE replays it (the raw commands push the events as they were; the
// run is exact with --fixedstep, and at 60 frames a second close to it without). Not in built executables, like --script.
bool sdlscript_record_open( const char* file, char* err, size_t errsize );
bool sdlscript_recording( void );
void sdlscript_record_start( void );            // after sdl_init(): frame 0 of the recording
void sdlscript_record( const SDL_Event* ev );   // (screen thread)
void sdlscript_record_close( void );

#endif
