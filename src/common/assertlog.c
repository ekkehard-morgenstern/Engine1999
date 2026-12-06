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

#include "assertlog.h"

static int al_failed, al_checked;

void assertlog_check( bool ok, int line, const char* msg, size_t msglen ) {
    ++al_checked;
    if ( ok ) {
        return;
    }
    ++al_failed;
    fflush( stdout );
    if ( line >= 0 ) {
        fprintf( stderr, "ASSERT FAILED in %d", line );
    } else {
        fputs( "ASSERT FAILED", stderr );
    }
    if ( msglen > 0 ) {
        fprintf( stderr, ": %.*s", (int) msglen, msg );
    }
    fputc( '\n', stderr );
    fflush( stderr );
}

int assertlog_failures( void ) {
    return al_failed;
}

int assertlog_status( int status ) {
    if ( al_failed > 0 ) {
        fprintf( stderr, "%d of %d assertion(s) failed\n", al_failed, al_checked );
        fflush( stderr );
        if ( status == 0 ) {
            return ASSERT_EXIT_STATUS;
        }
    }
    return status;
}
