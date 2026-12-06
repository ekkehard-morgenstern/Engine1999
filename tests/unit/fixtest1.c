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

// Automated test of the fixed step clock (fixclock.[ch], roadmap item 100): the turn taking of a "screen" thread and a "program" thread.

#include "stdtypes.h"
#include "fixclock.h"
#include <pthread.h>

static int total = 0, failures = 0;
static void check( bool ok, const char* what ) {
    ++total;
    if ( !ok ) {
        ++failures;
        printf( "FAILED: %s\n", what );
    }
}

static volatile int prog_run = 1;
static uint64_t seen[64];                   // the time the program saw in each of its steps
static int nseen = 0;

// the program: does its work for a tick, then waits for the clock (like WAIT 1 / FRAME) until the tick has moved on
static void* program( void* arg ) {
    (void) arg;
    uint64_t last = fixclock_ticks();
    while ( __atomic_load_n( &prog_run, __ATOMIC_ACQUIRE ) && nseen < 64 ) {
        seen[nseen++] = fixclock_ns();
        for (;;) {
            uint64_t t = fixclock_ticks();
            if ( t > last ) {
                last = t;
                fixclock_unpark();
                break;
            }
            if ( !__atomic_load_n( &prog_run, __ATOMIC_ACQUIRE ) ) {
                break;
            }
            fixclock_park( t );
            struct timespec nap = { 0, 100000L };
            nanosleep( &nap, 0 );
        }
    }
    fixclock_unpark();
    return 0;
}

static bool never_idle( void ) { return false; }
static bool always_idle( void ) { return true; }

int main( void ) {
    check( !fixclock_on(), "off at the start" );
    fixclock_enable( 50 );
    check( fixclock_on() && fixclock_ns() == 0, "on, time 0" );
    pthread_t th;
    pthread_create( &th, 0, program, 0 );
    // 40 frames: the program must do exactly one step per tick and see the time of that tick
    int lockstep = 0;
    for ( int i=0; i < 40; ++i ) {
        if ( fixclock_sync( never_idle ) ) {
            ++lockstep;
        }
        fixclock_tick();
    }
    check( lockstep == 40, "every frame found the program parked" );
    __atomic_store_n( &prog_run, 0, __ATOMIC_RELEASE );
    pthread_join( th, 0 );
    bool exact = nseen >= 40;
    for ( int i=0; i < nseen && i < 40; ++i ) {
        if ( seen[i] != (uint64_t) i * 20000000U ) {        // 50 Hz: 20 ms a step, exactly
            exact = false;
        }
    }
    check( exact, "the program saw 0, 20, 40 ... ms, one step per tick" );
    check( fixclock_ns() == 40U * 20000000U, "40 ticks are 800 ms" );
    // an idle program (the prompt waits for a line): no waiting
    check( !fixclock_sync( always_idle ), "idle: sync returns at once and says the program was not parked" );
    // a program that never parks: 1 s, then it runs free and the next frames do not wait again
    struct timespec t0, t1;
    clock_gettime( CLOCK_MONOTONIC, &t0 );
    bool r = fixclock_sync( never_idle );
    clock_gettime( CLOCK_MONOTONIC, &t1 );
    double dt = (double)( t1.tv_sec - t0.tv_sec ) + (double)( t1.tv_nsec - t0.tv_nsec ) / 1e9;
    check( !r && dt > 0.9 && dt < 2.0, "a program that never waits: sync gives up after about 1 s" );
    clock_gettime( CLOCK_MONOTONIC, &t0 );
    r = fixclock_sync( never_idle );
    clock_gettime( CLOCK_MONOTONIC, &t1 );
    dt = (double)( t1.tv_sec - t0.tv_sec ) + (double)( t1.tv_nsec - t0.tv_nsec ) / 1e9;
    check( !r && dt < 0.1, "and then runs free without waiting" );
    printf( "fixtest1: %d checks, %d failure(s)\n", total, failures );
    return failures;
}
