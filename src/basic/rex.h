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

#ifndef REX_H
#define REX_H   1

#include "stdtypes.h"

/*
Regular expressions for BASIC (roadmap item 115): REMATCH, REGROUP$, REGROUPS, REREPLACE$ on the POSIX regcomp() / regexec() of the C library (no VM, no I/O).
Extended syntax by default; flags: i = ignore case, n = REG_NEWLINE (^ and $ at lines, . and [^x] stop at a newline), b = basic syntax, g = all matches (REREPLACE$).
Strings are binary: the subject may hold zero bytes (REG_STARTEND where the library has it; otherwise it ends at the first zero byte), a pattern may not.
The Engine does not call setlocale(), so the library works on bytes: Latin-9 letters are no letters for [[:alpha:]].
Compiled patterns are kept in a small cache. The groups of the last successful match are kept for REGROUP$ / REGROUPS (one set for the process: the VM runs on one thread).
*/

#define REX_MAXGROUPS   9           // groups 1 .. 9 are kept (group 0 is the whole match)
#define REX_MAXSTR      65535       // the longest result string

// flags: a string of the letters above (0 = none); false: *err says why (static text, valid until the next call)
bool rex_match( const char* s, size_t slen, const char* re, size_t relen, size_t start, const char* flags, size_t flen, long* pos, const char** err );
// the groups of the last match: how many the pattern has (-1 when the last REMATCH found nothing), and group n (0 .. 9) as text (empty if it did not take part)
int         rex_groups( void );
const char* rex_group( int n, size_t* len );
// a copy of s with the first (or, with the flag g, every) match of re replaced; new$ may hold \1 .. \9, & (the whole match), \\ and \&; *out is malloc'd
bool rex_replace( const char* s, size_t slen, const char* re, size_t relen, const char* rep, size_t replen, const char* flags, size_t flen, char** out, size_t* outlen, const char** err );

#endif
