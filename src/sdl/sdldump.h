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

#ifndef SDLDUMP_H
#define SDLDUMP_H   1

#include "stdtypes.h"

/*
State dump of the window (roadmap item 103, "Useful tools for Claude Code"): GFX DUMP file$ writes what the screen is made of as JSON, text that can be searched
and compared, where a picture has to be looked at: per layer the on / off flag, the place in the stack and the palette (entries as "#AARRGGBB"), the active sprites
with position and image, the text screen's cursor, colours, viewport and the selected screen, the graphics target and mode, and the frame count. The text screen's
characters are TXT DUMP's job (avstmt_dump_text(), both hosts). The numbers of the 3D renderer are M3D("DRAWN") and M3D("CULL", k).
*/

// the JSON text (malloc'd, NUL terminated; *len without the NUL); 0 when out of memory
char* sdldump_gfx( size_t* len );

#endif
