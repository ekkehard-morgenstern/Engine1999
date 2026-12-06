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

#ifndef AVSTMT_H
#define AVSTMT_H   1

#include "stdtypes.h"

/*
The statements of the AV capture subsystem (roadmap item 83), shared by both hosts (the window and the console host, which answer them the same
way): SCREENSHOT [file$], BEGIN AUDIO | VIDEO | AUDIO VIDEO CAPTURE [file$], END [...] CAPTURE, AUDIO FORMAT a$, VIDEO FORMAT a$. They run in the
program's thread, where the I/O layer and the security policy live: a name is resolved with the program's default driver (defdrv) and checked by
the policy (a file outside the program's folder is asked about, as for SAVE).
  - SCREENSHOT asks the host's picture source (the window's screen thread, the console's render thread) for the picture (shot_grab_size()),
    encodes the BMP and writes it through the I/O layer (any driver: mem:, ...); errors are the program's.
  - A name that ends in .png, .jpg, .jpeg, .gif, .tif, .tiff, .webp, .ppm, .pgm, .pnm, .tga, .ico, .jp2 or .avif is made through ImageMagick's "convert" (or
    "magick"; ENGINE1999_CONVERT names another program): the BMP is written beside it as "name.e99tmp.bmp", converted and erased. File driver only.
  - The captures are written by the AV thread with plain stdio, so only the file driver (plain names, "file:") can take one.
*/

// writes a picture to a plain file (no driver, no policy: the caller did that) as BMP, or as PNG / JPEG / GIF / ... (the file's extension) made by ImageMagick's convert
bool avstmt_write_picture( const uint32_t* pix, int w, int h, const char* ospath, const char** err );
// reads a picture file as 0xAARRGGBB (malloc'd, top row first): a BMP directly, other formats through ImageMagick's convert (no driver, no policy: the caller did that)
bool avstmt_read_picture( const char* ospath, uint32_t** pix, int* w, int* h, const char** err );
bool avstmt_screenshot( const char* s, size_t slen, const char* defdrv, const char** err );
// TXT DUMP file$: the text screen as UTF-8 text; the file is written through the I/O subsystem (driver names, the security policy), like SAVE
bool avstmt_dump_text( const char* s, size_t slen, const char* defdrv, const char** err );
// the same for data the caller made (GFX DUMP: the JSON of sdldump_gfx())
bool avstmt_dump_write( const char* s, size_t slen, const char* defdrv, const void* data, size_t len, const char** err );
// op: GFXOP_CAPBEGIN / GFXOP_CAPEND / GFXOP_CAPFORMAT; kind: 1 audio, 2 video, 3 both (END: the parts to end)
bool avstmt_capture( int op, int kind, const char* s, size_t slen, const char* defdrv, const char** err );

#endif
