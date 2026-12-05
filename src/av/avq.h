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

#ifndef AVQ_H
#define AVQ_H   1

#include "stdtypes.h"

/*
The input queue of the AV thread (roadmap item 83; no SDL, no VM, no I/O). Any thread may post timestamped messages; the queue is a singly linked
list whose head is one atomic word:

  - avq_push() (any number of producers: the screen thread, the audio callback, the program thread, a key handler) links the message in front of
    the head with a compare-and-swap; it never blocks and never waits for the consumer (it may retry the CAS while other producers push).
  - avq_take() (one consumer, the AV thread) detaches the whole list with one atomic exchange and sorts it by ascending timestamp (equal timestamps
    keep the order of posting), so the consumer handles each turn's messages in time order.

Because nobody but the consumer ever removes a node, there is no ABA problem and no node is freed while a producer may still read it. A message
belongs to its producer until avq_push() and to the consumer from avq_take() on. Timestamps are nanoseconds of CLOCK_MONOTONIC (avq_now(), the same
clock as sdlutil_getnsec()), so the audio and video streams of a capture share one clock.
*/

// message kinds (the AV thread's handling: av.h)
typedef enum _avmsg_kind_t {
    AVM_NONE = 0,
    AVM_SHOT,               // a picture to save as one image: w, h, data = w * h ARGB pixels; name or 0 (generated)
    AVM_AUDIO_OPEN,         // starts the audio stream: rate, channels, format (AVF_*), delay; name or 0
    AVM_AUDIO,              // a block of the audio stream: data = frames * channels float samples (-1..1, interleaved), len = bytes
    AVM_AUDIO_CLOSE,        // ends the audio stream
    AVM_VIDEO_OPEN,         // starts the video stream: w, h, fps, format (AVV_*); name or 0. With rate and channels (> 0) and delay: a movie, the
                            // audio stream goes into the same file (AVM_AUDIO blocks; its AVM_VIDEO_CLOSE ends both)
    AVM_VIDEO,              // a frame of the video stream: w, h, data = w * h ARGB pixels
    AVM_VIDEO_CLOSE,        // ends the video stream
    AVM_SYNC,               // nothing to do; the consumer notes its seq as handled (av_flush())
    AVM_LAYERS,             // a snapshot of a screen's layers (avcomp.h): copied by a host's capture thread, composed by the compose thread
} avmsg_kind_t;

typedef struct _avmsg_t avmsg_t;

struct _avmsg_t {
    avmsg_t*        next;       // (the queue's link)
    uint64_t        t;          // timestamp, ns (avq_now()); set by the producer
    uint64_t        seq;        // order of posting, set by avq_push()
    avmsg_kind_t    kind;
    char*           name;       // malloc()ed file name, or 0
    void*           data;       // malloc()ed payload, or 0
    size_t          len;        // its size in bytes
    int             w, h;       // pictures and frames
    int             rate;       // audio: frames a second
    int             channels;   // audio: 1 or 2
    int             fps;        // video: frames a second (a hint for the encoder)
    int             format;     // AVM_AUDIO_OPEN: the file format (AVF_*, av.h); AVM_VIDEO_OPEN: AVV_*
    int             repeat;     // (the AV thread's writers: how many times a frame is written)
    uint64_t        delay;      // audio: ns from the block's time until it is heard (for producers whose blocks carry the callback's time)
    uint64_t        mt;         // audio: the time its first sample sounds on the program's timeline (0: t); the queue sorts by t (the posting)
    uint64_t        lost;       // AVM_VIDEO_CLOSE: the frames of the stream dropped on their way to the AV thread (the producers' count);
                                // AVM_AUDIO: the frames of sound lost right before this block (the producer's pool was empty)
    size_t          cap;        // pooled messages: the size of the data buffer (len is what is used of it)
    struct _avpool_t* pool;     // 0, or the pool that avmsg_free() gives the message (with its buffer) back to
};

typedef struct _avq_t {
    avmsg_t*        head;       // atomic word
    uint64_t        seq;        // atomic counter
} avq_t;

uint64_t avq_now( void );                           // ns, CLOCK_MONOTONIC

void avq_init( avq_t* q );                          // an empty queue (a static avq_t that is all zero is one, too)
uint64_t avq_push( avq_t* q, avmsg_t* m );          // any thread; lock-free, never blocks; returns m's seq (m may be gone right after)
avmsg_t* avq_take( avq_t* q );                      // the one consumer: every message posted so far, sorted by (t, seq); 0 if none
avmsg_t* avq_sort( avmsg_t* list );                 // (used by avq_take(); a stable merge sort by (t, seq))

// A pool of messages with data buffers of a fixed size, for a producer that must not call malloc() (the audio callback). The pool is a
// lock-free stack (one atomic head word): any thread gives messages back (avmsg_free()), but only ONE thread takes them (avpool_get()),
// which rules out the ABA problem of such stacks. A pool is never freed (its messages may still be on their way through the queue).
typedef struct _avpool_t {
    avmsg_t*        head;       // atomic word
    size_t          cap;        // the buffer size of its messages
    int             count;      // how many were made
    int             retired;    // atomic: retired (avpool_retire()): messages given back are freed
} avpool_t;

bool avpool_fill( avpool_t* p, int n, size_t cap );   // makes n more messages with buffers of cap bytes (before the taker starts; any one thread)
avmsg_t* avpool_get( avpool_t* p, avmsg_kind_t kind );  // the one taker: a message (timestamp now, len 0) or 0 when the pool is empty
void avpool_put( avpool_t* p, avmsg_t* m );           // any thread (avmsg_free() calls it for pooled messages)
// the taker gives the pool up (a bigger one replaces it): what is in it is freed now, what comes back later is freed then (a message given back
// at the very moment of the retirement may stay in it: a small leak, never a use after free; the avpool_t itself must stay valid for ever)
void avpool_retire( avpool_t* p );

// a zeroed message of the kind with the timestamp now (calloc(); 0 if out of memory), and its release (name and data too)
avmsg_t* avmsg_new( avmsg_kind_t kind );
void avmsg_free( avmsg_t* m );
void avmsg_freelist( avmsg_t* list );

#endif
