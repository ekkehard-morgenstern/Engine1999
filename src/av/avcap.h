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

#ifndef AVCAP_H
#define AVCAP_H   1

#include "stdtypes.h"

/*
Starting and stopping captures (roadmap item 83; no SDL, no VM): the one place that the statements (BEGIN AUDIO CAPTURE ..., the host's program
thread), the capture keys (the screen thread) and the producers (the audio callback) share. Its state is atomic words only.

Audio: the audio device tells its format with avcap_set_audio_source() when it opens. avcap_audio_begin() posts AVM_AUDIO_OPEN to the AV thread
and then switches the capture on; from then on the audio callback hands every block it plays to avcap_audio_feed(), which copies it into a
message from a pool (no malloc() in the callback; a block bigger than a pooled buffer is split; when the pool is empty the block is lost and
counted) and posts it. avcap_audio_end() switches the capture off and posts AVM_AUDIO_CLOSE. One audio capture at a time; it runs until it is
ended (END CAPTURE, the stop key) or the Engine ends (av_shutdown()), also after the program that began it has ended.
*/

void avcap_set_audio_source( int rate, int channels, int maxframes );  // the audio device: its rate, channels and the most frames of a callback (0, 0, 0: none)

bool avcap_set_audio_format( const char* name, const char** err );  // AUDIO FORMAT a$: "WAV", "FLAC", "OGG", "MP3", "OPUS", "M4A" (case ignored)
int avcap_audio_format( void );                                     // AVF_* (av.h); AVF_WAV at the start

// begins an audio capture into the file (0 or "": audio-YYYYMMDD-HHMMSS-n.<ext> in the current directory). A name without an extension gets
// the format's; a name whose extension is a format's (".mp3") is written in that format, any other in the AUDIO FORMAT. A relative name is made
// absolute here (so a later CHDIR does not move it). false with *err when a capture is running or there is no audio device. The name it
// writes to goes into used (if not 0).
bool avcap_audio_begin( const char* name, char* used, size_t usedsize, const char** err );
bool avcap_audio_end( void );               // false if none was running
bool avcap_audio_active( void );
uint64_t avcap_audio_lost( void );          // frames lost because the pool was empty (all captures together)

void avcap_audio_feed( const float* samples, int frames );        // the audio callback: frames * channels interleaved samples

#endif
