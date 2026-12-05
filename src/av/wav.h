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

#ifndef WAV_H
#define WAV_H   1

#include "stdtypes.h"

/*
WAV files (RIFF, 16 bit PCM; roadmap item 83; no SDL, no VM): the audio capture's file writer when ffmpeg is not there, and the header for raw audio.
A stream is written as it comes (wav_open(), wav_write(), wav_close()): the header gets its sizes when the file is closed. Samples are floats
(-1..1, interleaved, as the synthesizer makes them); they are clipped and rounded to 16 bit.
*/

#define WAV_HEADER  44

typedef struct _wav_t {
    FILE*       f;
    int         rate, channels;
    uint64_t    frames;         // written so far
    bool        err;            // a write failed
} wav_t;

// the 44 byte header of a 16 bit PCM file with the number of data bytes (clipped to what RIFF can say)
void wav_header( uint8_t* out, int rate, int channels, uint64_t databytes );
// float samples -> 16 bit little endian (n samples, 2n bytes)
void wav_pcm16( const float* in, size_t n, uint8_t* out );

bool wav_open( wav_t* w, const char* path, int rate, int channels );   // false: the file cannot be made (errno)
bool wav_write( wav_t* w, const float* samples, size_t frames );        // frames * channels samples
bool wav_close( wav_t* w );                                             // writes the sizes; false if anything failed

#endif
