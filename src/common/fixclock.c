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

#include "fixclock.h"

static volatile int fx_on = 0;
static uint64_t fx_hz = 60U;                // (the time is ticks * 1e9 / hz: no rounding of the step, 6 ticks of 60 Hz are exactly 100 ms)
static uint64_t fx_ticks = 0;               // advanced by the screen thread only
static uint64_t fx_parked = 0;              // 0 = the program runs; else the tick it parked at + 1
static bool fx_free = false;                // the screen thread gave up waiting for the program (see the header); screen thread only
static bool fx_warned = false;

void fixclock_enable( int hz ) {
    if ( hz < 1 ) hz = 1;
    if ( hz > 1000 ) hz = 1000;
    fx_hz = (uint64_t) hz;
    __atomic_store_n( &fx_on, 1, __ATOMIC_RELEASE );
}

bool fixclock_on( void ) {
    return __atomic_load_n( &fx_on, __ATOMIC_ACQUIRE ) != 0;
}

uint64_t fixclock_ticks( void ) {
    return __atomic_load_n( &fx_ticks, __ATOMIC_ACQUIRE );
}

uint64_t fixclock_ns( void ) {
    return fixclock_ticks() * UINT64_C(1000000000) / fx_hz;
}

void fixclock_park( uint64_t tick ) {
    __atomic_store_n( &fx_parked, tick + 1U, __ATOMIC_RELEASE );
}

void fixclock_unpark( void ) {
    __atomic_store_n( &fx_parked, 0U, __ATOMIC_RELEASE );
}

static uint64_t fx_realms( void ) {
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (uint64_t) ts.tv_sec * 1000U + (uint64_t) ts.tv_nsec / 1000000U;
}

bool fixclock_sync( bool (*idle)( void ) ) {
    uint64_t t = fixclock_ticks();
    uint64_t start = fx_realms();
    for (;;) {
        uint64_t p = __atomic_load_n( &fx_parked, __ATOMIC_ACQUIRE );
        if ( p == t + 1U ) {
            fx_free = false;
            return true;
        }
        if ( p != 0U ) {
            fx_free = false;                    // (parked at an older tick: it has not seen the last step yet; wait for it)
        } else if ( fx_free || ( idle != 0 && idle() ) ) {
            return false;
        }
        if ( fx_realms() - start > 1000U ) {
            if ( !fx_warned ) {
                fx_warned = true;
                fprintf( stderr, "fixed step: the program did not wait for the clock for 1 s (a long computation or a busy loop): running free until it does\n" );
            }
            fx_free = true;
            return false;
        }
        struct timespec nap = { 0, 100000L };
        nanosleep( &nap, 0 );
    }
}

void fixclock_tick( void ) {
    __atomic_store_n( &fx_ticks, fx_ticks + 1U, __ATOMIC_RELEASE );
}
