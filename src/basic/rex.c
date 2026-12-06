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

#include "rex.h"
#include <regex.h>

#define REX_CACHE   8

typedef struct {
    char    pat[256];       // the pattern (a longer one is not cached)
    size_t  patlen;
    int     cflags;
    regex_t re;
    bool    used;
    unsigned age;
} rex_entry_t;

static rex_entry_t  rex_cache[REX_CACHE];
static unsigned     rex_clock;
static char         rex_errbuf[160];

// the last match: the text of groups 0 .. 9, and how many groups the pattern has (-1: no match)
static char*        rex_gtext[REX_MAXGROUPS + 1];
static size_t       rex_glen[REX_MAXGROUPS + 1];
static bool         rex_gset[REX_MAXGROUPS + 1];
static int          rex_ngroups = -1;

static void rex_forget( void ) {
    for ( int i=0; i <= REX_MAXGROUPS; ++i ) {
        free( rex_gtext[i] );
        rex_gtext[i] = 0;
        rex_glen[i] = 0;
        rex_gset[i] = false;
    }
    rex_ngroups = -1;
}

static bool rex_flags( const char* flags, size_t flen, int* cflags, bool* global, const char** err ) {
    *cflags = REG_EXTENDED;
    *global = false;
    for ( size_t i=0; flags != 0 && i < flen; ++i ) {
        switch ( flags[i] ) {
            case 'i': case 'I': *cflags |= REG_ICASE; break;
            case 'n': case 'N': *cflags |= REG_NEWLINE; break;
            case 'b': case 'B': *cflags &= ~REG_EXTENDED; break;
            case 'g': case 'G': *global = true; break;
            default:
                *err = "Illegal argument (regular expression flags: i n b g)";
                return false;
        }
    }
    return true;
}

static bool rex_fail( int rc, const regex_t* re, const char** err ) {
    char text[120];
    regerror( rc, re, text, sizeof(text) );
    snprintf( rex_errbuf, sizeof(rex_errbuf), "Bad regular expression: %s", text );
    *err = rex_errbuf;
    return false;
}

// the compiled pattern (cached)
static regex_t* rex_compile( const char* re, size_t relen, int cflags, const char** err ) {
    if ( memchr( re, '\0', relen ) != 0 ) {
        *err = "Illegal argument (a zero byte in a regular expression)";
        return 0;
    }
    ++rex_clock;
    rex_entry_t* victim = &rex_cache[0];
    for ( int i=0; i < REX_CACHE; ++i ) {
        rex_entry_t* e = &rex_cache[i];
        if ( e->used && e->cflags == cflags && e->patlen == relen && memcmp( e->pat, re, relen ) == 0 ) {
            e->age = rex_clock;
            return &e->re;
        }
        if ( !e->used ) {
            victim = e;
        } else if ( victim->used && e->age < victim->age ) {
            victim = e;
        }
    }
    regex_t fresh;
    char* z = (char*) malloc( relen + 1U );
    if ( z == 0 ) {
        *err = "Out of memory";
        return 0;
    }
    memcpy( z, re, relen );
    z[relen] = '\0';
    int rc = regcomp( &fresh, z, cflags );
    free( z );
    if ( rc != 0 ) {
        rex_fail( rc, &fresh, err );
        return 0;
    }
    if ( victim->used ) {
        regfree( &victim->re );
    }
    victim->re = fresh;
    victim->used = true;
    victim->cflags = cflags;
    victim->age = rex_clock;
    victim->patlen = relen < sizeof(victim->pat) ? relen : 0;       // (a long pattern gets no cache hit: its length is never matched)
    if ( relen < sizeof(victim->pat) ) {
        memcpy( victim->pat, re, relen );
    } else {
        victim->patlen = (size_t) -1;
    }
    return &victim->re;
}

// one search from byte `from` of s (len bytes); pm gets REX_MAXGROUPS + 1 entries (offsets from the start of s)
static bool rex_exec( regex_t* re, const char* s, size_t len, size_t from, regmatch_t* pm, const char** err ) {
    int ef = from > 0 ? REG_NOTBOL : 0;
    int rc;
#ifdef REG_STARTEND
    pm[0].rm_so = (regoff_t) from;
    pm[0].rm_eo = (regoff_t) len;
    rc = regexec( re, s, REX_MAXGROUPS + 1U, pm, ef | REG_STARTEND );
#else
    char* z = (char*) malloc( len + 1U );                  // (it ends at the first zero byte here)
    if ( z == 0 ) {
        *err = "Out of memory";
        return false;
    }
    memcpy( z, s, len );
    z[len] = '\0';
    rc = regexec( re, z + from, REX_MAXGROUPS + 1U, pm, ef );
    free( z );
    if ( rc == 0 ) {
        for ( int i=0; i <= REX_MAXGROUPS; ++i ) {
            if ( pm[i].rm_so >= 0 ) {
                pm[i].rm_so += (regoff_t) from;
                pm[i].rm_eo += (regoff_t) from;
            }
        }
    }
#endif
    if ( rc == REG_NOMATCH ) {
        pm[0].rm_so = -1;
        return true;
    }
    if ( rc != 0 ) {
        return rex_fail( rc, re, err );
    }
    return true;
}

bool rex_match( const char* s, size_t slen, const char* re, size_t relen, size_t start, const char* flags, size_t flen, long* pos, const char** err ) {
    int cflags; bool global;
    *pos = 0;
    rex_forget();
    if ( !rex_flags( flags, flen, &cflags, &global, err ) ) {
        return false;
    }
    regex_t* rx = rex_compile( re, relen, cflags, err );
    if ( rx == 0 ) {
        return false;
    }
    if ( start > slen ) {
        return true;                                    // beyond the end: no match
    }
    regmatch_t pm[REX_MAXGROUPS + 1];
    for ( int i=0; i <= REX_MAXGROUPS; ++i ) {
        pm[i].rm_so = pm[i].rm_eo = -1;
    }
    if ( !rex_exec( rx, s, slen, start, pm, err ) ) {
        return false;
    }
    if ( pm[0].rm_so < 0 ) {
        return true;
    }
    rex_ngroups = (int) rx->re_nsub < REX_MAXGROUPS ? (int) rx->re_nsub : REX_MAXGROUPS;
    for ( int i=0; i <= rex_ngroups; ++i ) {
        if ( pm[i].rm_so >= 0 && pm[i].rm_eo >= pm[i].rm_so && (size_t) pm[i].rm_eo <= slen ) {
            size_t n = (size_t)( pm[i].rm_eo - pm[i].rm_so );
            rex_gtext[i] = (char*) malloc( n + 1U );
            if ( rex_gtext[i] == 0 ) {
                rex_forget();
                *err = "Out of memory";
                return false;
            }
            memcpy( rex_gtext[i], s + pm[i].rm_so, n );
            rex_gtext[i][n] = '\0';
            rex_glen[i] = n;
            rex_gset[i] = true;
        }
    }
    *pos = (long) pm[0].rm_so + 1L;
    return true;
}

int rex_groups( void ) {
    return rex_ngroups;
}

const char* rex_group( int n, size_t* len ) {
    if ( n < 0 || n > REX_MAXGROUPS || !rex_gset[n] ) {
        *len = 0;
        return "";
    }
    *len = rex_glen[n];
    return rex_gtext[n];
}

typedef struct {
    char*   p;
    size_t  n, cap;
    bool    bad;
} rex_buf_t;

static void rb_add( rex_buf_t* b, const char* d, size_t len ) {
    if ( b->bad ) {
        return;
    }
    if ( b->n + len > REX_MAXSTR ) {
        b->bad = true;
        return;
    }
    if ( b->n + len + 1U > b->cap ) {
        size_t nc = b->cap ? b->cap * 2U : 256U;
        while ( nc < b->n + len + 1U ) nc *= 2U;
        char* np = (char*) realloc( b->p, nc );
        if ( np == 0 ) {
            b->bad = true;
            return;
        }
        b->p = np;
        b->cap = nc;
    }
    memcpy( b->p + b->n, d, len );
    b->n += len;
    b->p[b->n] = '\0';
}

bool rex_replace( const char* s, size_t slen, const char* re, size_t relen, const char* rep, size_t replen, const char* flags, size_t flen, char** out, size_t* outlen, const char** err ) {
    int cflags; bool global;
    *out = 0; *outlen = 0;
    if ( !rex_flags( flags, flen, &cflags, &global, err ) ) {
        return false;
    }
    regex_t* rx = rex_compile( re, relen, cflags, err );
    if ( rx == 0 ) {
        return false;
    }
    rex_buf_t b = { 0, 0, 0, false };
    rb_add( &b, "", 0 );
    size_t at = 0;
    regmatch_t pm[REX_MAXGROUPS + 1];
    while ( at <= slen ) {
        for ( int i=0; i <= REX_MAXGROUPS; ++i ) {
            pm[i].rm_so = pm[i].rm_eo = -1;
        }
        if ( !rex_exec( rx, s, slen, at, pm, err ) ) {
            free( b.p );
            return false;
        }
        if ( pm[0].rm_so < 0 ) {
            break;
        }
        size_t ms = (size_t) pm[0].rm_so, me = (size_t) pm[0].rm_eo;
        rb_add( &b, s + at, ms - at );
        for ( size_t i=0; i < replen; ++i ) {
            char c = rep[i];
            if ( c == '&' ) {
                rb_add( &b, s + ms, me - ms );
            } else if ( c == '\\' && i + 1U < replen ) {
                char d = rep[++i];
                if ( d >= '0' && d <= '9' ) {
                    int g = d - '0';
                    if ( g <= (int) rx->re_nsub && pm[g].rm_so >= 0 ) {
                        rb_add( &b, s + pm[g].rm_so, (size_t)( pm[g].rm_eo - pm[g].rm_so ) );
                    }
                } else {
                    rb_add( &b, &d, 1U );                // \\ and \& (and a backslash before any other character: that character)
                }
            } else {
                rb_add( &b, &c, 1U );
            }
        }
        if ( me == ms ) {                                // an empty match: copy one byte and go on behind it
            if ( ms < slen ) {
                rb_add( &b, s + ms, 1U );
            }
            at = ms + 1U;
        } else {
            at = me;
        }
        if ( !global ) {
            break;
        }
    }
    if ( at <= slen ) {
        rb_add( &b, s + at, slen - at );
    }
    if ( b.bad ) {
        free( b.p );
        *err = b.n + 1U >= REX_MAXSTR ? "String too long" : "Out of memory";
        return false;
    }
    *out = b.p;
    *outlen = b.n;
    return true;
}
