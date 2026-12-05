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
#include "avq.h"

/*
Starting and stopping captures (roadmap item 83; no SDL, no VM): the one place that the statements (BEGIN AUDIO CAPTURE ..., the host's program
thread), the capture keys (the screen thread) and the producers (the audio callback) share. Its state is atomic words only.

Audio: the audio device tells its format with avcap_set_audio_source() when it opens. avcap_audio_begin() posts AVM_AUDIO_OPEN to the AV thread
and then switches the capture on; from then on the audio callback hands every block it plays to avcap_audio_feed(), which copies it into a
message from a pool (no malloc() in the callback; a block bigger than a pooled buffer is split; when the pool is empty the block is lost and
counted) and posts it. avcap_audio_end() switches the capture off and posts AVM_AUDIO_CLOSE. One audio capture at a time; it runs until it is
ended (END CAPTURE, the stop key) or the Engine ends (av_shutdown()), also after the program that began it has ended.

Video: the screen tells the size of its picture with avcap_set_video_source(). avcap_video_begin() posts AVM_VIDEO_OPEN (30 fps) and switches the
capture on. The frames are made outside the thread that shows the picture (owner's design, 2026-12-05): in the window a capture thread asks
avcap_video_due() and, when a frame is due and the picture changed, copies the layers (AVM_LAYERS) for the compose thread (avcomp.h), which
composes them into a pooled message of avcap_video_take() and posts it with avcap_video_post(); in the console host its render thread does
both (conrender.h). An empty pool (the encoder is behind) or a frame that came too late (av_late()) is dropped and counted
(avcap_video_dropped(); the AV thread holds the previous one longer, and the report line tells how many). avcap_video_end() switches it off
and posts AVM_VIDEO_CLOSE with the count of its frames that were dropped on the way.
A movie (avcap_video_begin() with audio) is both at once in one file: the audio capture runs too and its blocks go into the movie; ending
either part (avcap_audio_end() or avcap_video_end()) ends the movie. One video capture at a time; an audio capture of its own may run beside a
video capture (two files).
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

// the audio callback: frames * channels interleaved samples; t: the time (avq_now()'s clock) at which the first sample sounds on the
// timeline of the program's events (the audio clock of sdlaudio), 0: now. A movie places the sound by these times (its picture by the
// times of its frames), so a note and a picture that the program gave at the same moment are together in the file, whatever the latency
// of the audio device.
void avcap_audio_feed( const float* samples, int frames, uint64_t t );

void avcap_set_video_source( int w, int h );                        // the screen: the size of its picture (0, 0: none); a capture keeps the size it began with
bool avcap_set_video_format( const char* name, const char** err );  // VIDEO FORMAT a$: "MP4", "MKV", "WEBM", "BMP" (case ignored)
int avcap_video_format( void );                                     // AVV_* (av.h); AVV_MP4 at the start
// begins a video capture (audio: a movie, with the sound) into the file (0 or "": video- / movie-YYYYMMDD-HHMMSS-n.<ext>); the names as for
// avcap_audio_begin() with the video formats' extensions. false with *err when one is running, there is no picture (or, for a movie, no
// audio device or an audio capture runs).
bool avcap_video_begin( const char* name, bool audio, char* used, size_t usedsize, const char** err );
bool avcap_video_end( void );               // false if none was running (ends a movie's sound too)
bool avcap_video_active( void );
bool avcap_movie_active( void );
uint64_t avcap_video_lost( void );          // frames dropped on their way to the AV thread (all captures together)
void avcap_video_dropped( uint64_t n );     // any stage before the AV thread: n frames of the running capture were dropped

// the one thread that paces the frames (the window's capture thread, the console's render thread): is a frame due now (true at most 30
// times a second while a video capture runs; *first: the first one of a capture)?
bool avcap_video_due( bool* first );
// the one thread that fills the frames (the window's compose thread, the console's render thread): a pooled AVM_VIDEO message of the running
// capture's size (w, h, len set: the source's size when it began; data to fill), 0 when the pool is empty (counted as dropped)
avmsg_t* avcap_video_take( void );
void avcap_video_post( avmsg_t* m );

#endif
