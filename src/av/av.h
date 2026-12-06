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

#ifndef AV_H
#define AV_H   1

#include "stdtypes.h"
#include "avq.h"

/*
The AV thread (roadmap item 83, owner's design of 2026-11-08; no SDL, no VM): screenshots and audio / video captures are written by one thread of
their own, so neither the screen thread nor the audio callback nor the program ever waits for a disk or an encoder. Producers fill a message
(avmsg_new(), avq.h), attach malloc()ed data and hand it over with av_post(); from then on the message belongs to the AV thread, which frees it.
The thread is started by the first av_post() (so a program that never captures has no thread) and polls its queue every few milliseconds
(nanosleep(): no mutex, no condition variable; docs/display-engine.md "Threading").

What the thread does with the messages (avq.h has the kinds):
  - AVM_SHOT: a 24 bit BMP of the pixels, name or shot-YYYYMMDD-HHMMSS-n.bmp in the current directory.
  - AVM_AUDIO_OPEN / AVM_AUDIO / AVM_AUDIO_CLOSE: one audio stream at a time in the message's format (AVF_*): WAV is written by the thread itself
    (16 bit), the other formats by piping the raw samples (32 bit floats) into ffmpeg, which encodes them as they come (no WAV file first).
    Without ffmpeg (not in PATH, or ENGINE1999_FFMPEG=none) the stream is written as a WAV file instead (the name gets ".wav") and the report
    says so. The name is the message's (name or audio-YYYYMMDD-HHMMSS-n.<ext>).
  - AVM_VIDEO_OPEN / AVM_VIDEO / AVM_VIDEO_CLOSE: one video stream at a time in the message's format (AVV_*): MP4 / MKV / WEBM by piping the
    raw frames (32 bit BGRA) into ffmpeg (at the picture's own size in a 16:9 frame with black bars: 640 x 300 -> 640 x 360), BMP as a sequence of 24 bit BMP files <base>-000001.bmp ...
    (base: the name without its extension); without ffmpeg the BMP sequence too, with a report. The file has a constant frame rate (fps):
    frame k shows the newest frame posted before the time t0 + k / fps (t0: the opening's time), so frames are repeated or left out as their
    timestamps say. A stream with fps 0 writes every frame once.
    A movie (an AVM_VIDEO_OPEN with rate and channels): the AVM_AUDIO blocks go into the same file (MP4 / MKV / WEBM: one ffmpeg, the picture on
    its standard input, the sound on its file descriptor 3) or, as BMP, into <base>.wav; the sound begins with silence until its first block
    is heard (block time + delay), so picture and sound are in step; AVM_VIDEO_CLOSE ends both.
  Every audio stream fills blocks that were lost (a producer's pool was empty, more than 0.1 s missing) with silence, so its time stays true.
  Opening a stream that is open closes it first; blocks or frames of a stream that is not open are dropped (and counted). A pipe into ffmpeg is
  written by a feeder thread of its own, so the AV thread never waits for ffmpeg; the feeder frees what it wrote (pooled messages go back to the
  producer's pool: a slow ffmpeg makes the producers drop, never wait).

The thread writes plain files with stdio (it never uses the I/O layer, which belongs to the program's thread); what it did and what failed goes to
the report function (default: a line on stderr).
*/

// audio file formats (AUDIO FORMAT a$, avcap.h)
typedef enum _av_format_t {
    AVF_WAV = 0,            // 16 bit PCM, written by the AV thread
    AVF_FLAC,               // the others through ffmpeg
    AVF_OGG,                // Vorbis
    AVF_MP3,
    AVF_OPUS,
    AVF_M4A,                // AAC
    AVF_N
} av_format_t;

// video file formats (VIDEO FORMAT a$, avcap.h)
typedef enum _av_vformat_t {
    AVV_MP4 = 0,            // H.264 (+ AAC) through ffmpeg
    AVV_MKV,                // H.264 (+ FLAC)
    AVV_WEBM,               // VP9 (+ Opus)
    AVV_BMP,                // a BMP sequence (+ WAV), by the AV thread
    AVV_N
} av_vformat_t;

int av_format_find( const char* name );             // "WAV", "flac", ... (case ignored) -> AVF_*, -1 if unknown; also the extensions (".mp3", "aac")
const char* av_format_ext( int f );                 // ".wav", ".flac", ...
const char* av_format_name( int f );                // "WAV", "FLAC", ...
int av_vformat_find( const char* name );            // "MP4", ".mkv", "webm", "BMP" (case ignored) -> AVV_*, -1 if unknown
const char* av_vformat_ext( int f );                // ".mp4", ...
const char* av_vformat_name( int f );               // "MP4", ...
// the ffmpeg program: ENGINE1999_FFMPEG (a path; "none" or "0": none), else "ffmpeg" in PATH; false if there is none (buf gets "")
bool av_ffmpeg_path( char* buf, size_t size );

// counters (any thread may read them; they only grow)
typedef enum _av_counter_t {
    AVC_SHOTS = 0,          // pictures saved
    AVC_AUDIOFRAMES,        // audio frames written
    AVC_VIDEOFRAMES,        // video frames written (a repeated frame counts as often as it is in the file)
    AVC_STREAMS,            // streams closed (audio and video)
    AVC_DROPPED,            // messages dropped (no stream open, wrong size)
    AVC_ERRORS,             // files that could not be written
    AVC_N
} av_counter_t;

bool av_post( avmsg_t* m );                         // any thread: hands m to the AV thread (started on first use); false (m freed) when shut down
bool av_flush( unsigned timeout_ms );               // waits until every message posted before is handled; false after the timeout

// Late messages (owner's design, 2026-12-05): every message carries the time it was made (ns, avq_now()); a stage of the capture (the compose
// thread, the AV thread) that gets a frame or a block of sound when the clock has gone on by more than the allowed lag drops it: the picture
// stays as it was (the frame before is held longer) and the sound is replaced by as much silence, so the file keeps its time. 0: nothing is
// dropped for lateness (the tests post messages with times in the past). Default AV_MAXLAG_DEFAULT.
#define AV_MAXLAG_DEFAULT   ( UINT64_C(500000000) )     // 0.5 s
void av_set_maxlag( uint64_t ns );
uint64_t av_maxlag( void );
bool av_late( uint64_t t );                         // the clock is more than the allowed lag past t
void av_shutdown( void );                           // handles what is queued, closes the open streams, ends the thread (a later av_post() starts it again)
bool av_running( void );                            // the thread is there

uint64_t av_count( av_counter_t c );

// The capture log (ENGINE1999_AVLOG=file, read when a video capture opens): while a video capture runs the AV thread appends one line a second
// to the file with what each stage did in that second (the stages count with av_stat_add() / av_stat_max(), atomic words, any thread), and a line
// with the totals when the capture ends. It tells where frames went missing: the game (few screen frames), the copy, the composer, the encoder.
typedef enum _av_stat_t {
    AVST_SCREEN = 0,        // frames of the screen thread (sampled by the capture thread)
    AVST_CONV,              // conversions of the layers (sampled by the capture thread)
    AVST_DUE,               // video frames due
    AVST_SAME,              // due, but the picture had not changed (the frame before is held: not a drop)
    AVST_COPIED,            // snapshots handed to the composer
    AVST_COPYFAIL,          // due, but no clean copy (the layers changed under every try): dropped
    AVST_RETRY,             // copies tried again (the screen converted, the layers were switched or the 3D picture was written meanwhile)
    AVST_SNAPPOOL,          // due, but no snapshot free (the composer is behind): dropped
    AVST_SUPER,             // snapshots dropped by the composer because a newer one was waiting
    AVST_COMPLATE,          // snapshots dropped by the composer as late
    AVST_VPOOL,             // composed frames dropped because no frame was free (the encoder is behind)
    AVST_AVLATE,            // frames dropped by the AV thread as late
    AVST_SAMESLOT,          // frames dropped by the AV thread because the next one fell into the same 1/fps slot
    AVST_HELD,              // slots of the file filled with the frame before (no new frame for them)
    AVST_COPYUS,            // (maximum) the longest copy in microseconds
    AVST_COMPUS,            // (maximum) the longest composing in microseconds
    AVST_LAGUS,             // (maximum) the longest time from the copy to the AV thread in microseconds
    AVST_FEDGIVEN,          // video frames handed to the encoder's feeder
    AVST_FEDDONE,           // video frames the feeder has written into the pipe
    AVST_N
} av_stat_t;
void av_stat_add( av_stat_t k, uint64_t n );
void av_stat_max( av_stat_t k, uint64_t v );
uint64_t av_stat( av_stat_t k );

// where the thread's lines go ("screenshot saved: ...", errors); 0 = stderr. Set it before the first av_post().
void av_set_report( void (*fn)( void* ud, const char* line ), void* ud );
void av_reportf( const char* fmt, ... );           // a line through the report function (any thread)

// helpers for producers: a copy of the pixels as an AVM_SHOT / AVM_VIDEO message (name may be 0); false when out of memory or shut down
bool av_post_shot( const uint32_t* argb, int w, int h, const char* name );
bool av_post_frame( const uint32_t* argb, int w, int h );

// "<prefix>-YYYYMMDD-HHMMSS-n<ext>" for the time t (local time) and a running number (atomic, shared by all names)
void av_autoname( char* buf, size_t size, const char* prefix, const char* ext, time_t t );

#endif
