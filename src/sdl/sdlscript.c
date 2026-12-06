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

#include "sdlscript.h"
#include "sdlscreen.h"
#include "textscreen.h"
#include "avstmt.h"
#include "shot.h"
#include "av.h"
#include "keyseq.h"
#include "assertlog.h"
#include "picdiff.h"
#include <strings.h>
#include <ctype.h>
#include <errno.h>

// -- the commands ----------------------------------------------------------------------------------

typedef enum _sc_op_t {
    SC_WAIT, SC_WAITFRAMES, SC_WAITPROMPT, SC_WAITTEXT, SC_TYPE, SC_TYPEDELAY, SC_KEY, SC_KEYDOWN, SC_KEYUP, SC_MOUSE, SC_MOUSEDOWN, SC_MOUSEUP, SC_CLICK,
    SC_WHEEL, SC_SHOT, SC_DUMPTEXT, SC_PIXEL, SC_COMPARE, SC_ATFRAME, SC_RAWKEY, SC_RAWTEXT, SC_RAWMOUSE, SC_RAWBUTTON, SC_RAWWHEEL, SC_ECHO, SC_QUIT
} sc_op_t;

typedef struct _sc_cmd_t {
    sc_op_t     op;
    int         line;
    long        a, b, c, d;     // numbers (time, position, ...)
    int         sym;            // a key (SDL_Keycode)
    unsigned    mods;           // KMOD_* of the modifier names
    int         button;         // SDL_BUTTON_*
    bool        haspos;
    char*       str2;           // a second string (compare: the file for the difference picture)
    char*       str;            // strings (malloc()ed), with len bytes (a string may hold zero bytes after \x00: not allowed, see parsing)
} sc_cmd_t;

static sc_cmd_t*    sc_cmds;
static size_t       sc_ncmds;
static char         sc_file[1100];

// -- parsing ---------------------------------------------------------------------------------------

typedef struct _sc_tok_t {
    char*   s;                  // the token (malloc()ed, quotes and escapes resolved)
    bool    quoted;
} sc_tok_t;

#define SC_MAXTOK   8

static int sc_hex( int c ) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static void sc_freetoks( sc_tok_t* t, int n ) {
    for ( int i=0; i < n; ++i ) {
        free( t[i].s );
    }
}

// splits a line into tokens; false with *msg on an error
static bool sc_split( const char* p, sc_tok_t* t, int* pn, const char** msg ) {
    int n = 0;
    *pn = 0;
    for (;;) {
        while ( *p == ' ' || *p == '\t' ) ++p;
        if ( *p == '\0' || *p == '#' ) break;
        if ( n >= SC_MAXTOK ) {
            *msg = "too many words";
            sc_freetoks( t, n );
            return false;
        }
        size_t cap = strlen( p ) + 1;
        char* s = (char*) malloc( cap );
        if ( s == 0 ) {
            *msg = "out of memory";
            sc_freetoks( t, n );
            return false;
        }
        size_t len = 0;
        bool q = *p == '"';
        if ( q ) {
            ++p;
            while ( *p != '"' ) {
                int c = (unsigned char) *p;
                if ( c == '\0' ) {
                    *msg = "string without an end quote";
                    free( s ); sc_freetoks( t, n );
                    return false;
                }
                ++p;
                if ( c == '\\' ) {
                    int e = (unsigned char) *p++;
                    switch ( e ) {
                        case 'n': c = '\n'; break;
                        case 'r': c = '\r'; break;
                        case 't': c = '\t'; break;
                        case 'e': c = 27; break;
                        case '\\': c = '\\'; break;
                        case '"': c = '"'; break;
                        case 'x': {
                            int h1 = sc_hex( p[0] ), h2 = h1 >= 0 ? sc_hex( p[1] ) : -1;
                            if ( h2 < 0 || h1 * 16 + h2 == 0 ) {
                                *msg = "bad \\x escape (two hex digits, not 00)";
                                free( s ); sc_freetoks( t, n );
                                return false;
                            }
                            c = h1 * 16 + h2;
                            p += 2;
                            break;
                        }
                        default:
                            *msg = "unknown escape in a string";
                            free( s ); sc_freetoks( t, n );
                            return false;
                    }
                }
                s[len++] = (char) c;
            }
            ++p;
            if ( *p != '\0' && *p != ' ' && *p != '\t' ) {
                *msg = "text right after a string";
                free( s ); sc_freetoks( t, n );
                return false;
            }
        } else {
            while ( *p != '\0' && *p != ' ' && *p != '\t' ) {
                s[len++] = *p++;
            }
        }
        s[len] = '\0';
        t[n].s = s; t[n].quoted = q;
        ++n;
    }
    *pn = n;
    return true;
}

static bool sc_number( const char* s, long* out, long lo, long hi ) {
    char* e = 0;
    errno = 0;
    long v = strtol( s, &e, 10 );
    if ( e == s || *e != '\0' || errno != 0 || v < lo || v > hi ) {
        return false;
    }
    *out = v;
    return true;
}

static bool sc_ieq( const char* a, const char* b ) {
    for ( ; *a && *b; ++a, ++b ) {
        if ( tolower( (unsigned char) *a ) != tolower( (unsigned char) *b ) ) return false;
    }
    return *a == *b;
}

static int sc_keyname( const char* s ) {
    static const struct { const char* name; int sym; } names[] = {
        { "RETURN", SDLK_RETURN }, { "ENTER", SDLK_RETURN }, { "ESC", SDLK_ESCAPE }, { "ESCAPE", SDLK_ESCAPE }, { "TAB", SDLK_TAB },
        { "BACKSPACE", SDLK_BACKSPACE }, { "DELETE", SDLK_DELETE }, { "DEL", SDLK_DELETE }, { "INSERT", SDLK_INSERT }, { "INS", SDLK_INSERT },
        { "HOME", SDLK_HOME }, { "END", SDLK_END }, { "PGUP", SDLK_PAGEUP }, { "PAGEUP", SDLK_PAGEUP }, { "PGDN", SDLK_PAGEDOWN },
        { "PAGEDOWN", SDLK_PAGEDOWN }, { "UP", SDLK_UP }, { "DOWN", SDLK_DOWN }, { "LEFT", SDLK_LEFT }, { "RIGHT", SDLK_RIGHT }, { "SPACE", SDLK_SPACE },
        { "PAUSE", SDLK_PAUSE }, { "PRINT", SDLK_PRINTSCREEN }, { "LSHIFT", SDLK_LSHIFT }, { "RSHIFT", SDLK_RSHIFT }, { "LCTRL", SDLK_LCTRL },
        { "RCTRL", SDLK_RCTRL }, { "LALT", SDLK_LALT }, { "RALT", SDLK_RALT },
        { "F1", SDLK_F1 }, { "F2", SDLK_F2 }, { "F3", SDLK_F3 }, { "F4", SDLK_F4 }, { "F5", SDLK_F5 }, { "F6", SDLK_F6 }, { "F7", SDLK_F7 },
        { "F8", SDLK_F8 }, { "F9", SDLK_F9 }, { "F10", SDLK_F10 }, { "F11", SDLK_F11 }, { "F12", SDLK_F12 } };
    for ( size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i ) {
        if ( sc_ieq( s, names[i].name ) ) {
            return names[i].sym;
        }
    }
    if ( s[0] >= 32 && s[0] < 127 && s[1] == '\0' ) {
        return s[0] >= 'A' && s[0] <= 'Z' ? s[0] + 32 : s[0];
    }
    return 0;
}

// "ctrl+shift+p" -> the modifiers and the key
static bool sc_keyspec( const char* s, int* sym, unsigned* mods ) {
    *mods = 0;
    for (;;) {
        const char* plus = strchr( s, '+' );
        if ( plus == 0 || plus == s || plus[1] == '\0' ) {      // (no more modifiers; "+" and "ctrl++" name the key +)
            if ( plus != 0 && plus != s && plus[1] == '\0' ) {
                // "ctrl++": the part before the last plus is a modifier
                char w[16];
                size_t n = (size_t)( plus - s );
                if ( n >= sizeof(w) ) return false;
                memcpy( w, s, n ); w[n] = '\0';
                unsigned m = sc_ieq( w, "shift" ) ? KMOD_LSHIFT : sc_ieq( w, "ctrl" ) ? KMOD_LCTRL : sc_ieq( w, "alt" ) ? KMOD_LALT : sc_ieq( w, "gui" ) ? KMOD_LGUI : 0;
                if ( m == 0 ) return false;
                *mods |= m;
                s = plus + 1;
            }
            break;
        }
        char w[16];
        size_t n = (size_t)( plus - s );
        if ( n >= sizeof(w) ) return false;
        memcpy( w, s, n ); w[n] = '\0';
        unsigned m = sc_ieq( w, "shift" ) ? KMOD_LSHIFT : sc_ieq( w, "ctrl" ) ? KMOD_LCTRL : sc_ieq( w, "alt" ) ? KMOD_LALT : sc_ieq( w, "gui" ) ? KMOD_LGUI : 0;
        if ( m == 0 ) return false;
        *mods |= m;
        s = plus + 1;
    }
    *sym = sc_keyname( s );
    return *sym != 0;
}

static int sc_button( const char* s ) {
    return sc_ieq( s, "left" ) ? SDL_BUTTON_LEFT : sc_ieq( s, "right" ) ? SDL_BUTTON_RIGHT : sc_ieq( s, "middle" ) ? SDL_BUTTON_MIDDLE : 0;
}

static bool sc_add( sc_cmd_t* c ) {
    sc_cmd_t* n = (sc_cmd_t*) realloc( sc_cmds, ( sc_ncmds + 1 ) * sizeof(sc_cmd_t) );
    if ( n == 0 ) {
        return false;
    }
    sc_cmds = n;
    sc_cmds[sc_ncmds++] = *c;
    return true;
}

// one line; false with *msg
static bool sc_parseline( const char* text, int line, const char** msg ) {
    sc_tok_t t[SC_MAXTOK];
    int n = 0;
    sc_cmd_t c;
    memset( &c, 0, sizeof(c) );
    c.line = line;
    const char* p = text;
    while ( *p == ' ' || *p == '\t' ) ++p;
    bool isecho = strncasecmp( p, "echo", 4 ) == 0 && ( p[4] == ' ' || p[4] == '\t' || p[4] == '\0' );
    if ( isecho ) {                                 // (the rest of the line as it is)
        c.op = SC_ECHO;
        p += 4;
        while ( *p == ' ' || *p == '\t' ) ++p;
        c.str = strdup( p );
        if ( c.str == 0 || !sc_add( &c ) ) {
            *msg = "out of memory";
            return false;
        }
        return true;
    }
    if ( !sc_split( p, t, &n, msg ) ) {
        return false;
    }
    bool ok = false;
    if ( n == 0 ) {
        return true;
    }
    const char* w = t[0].s;
    *msg = "wrong or missing arguments";
    #define ARGS(lo,hi)     ( n >= (lo) + 1 && n <= (hi) + 1 )
    if ( sc_ieq( w, "wait" ) ) {
        c.op = SC_WAIT; ok = ARGS( 1, 1 ) && sc_number( t[1].s, &c.a, 0, 3600000 );
    } else if ( sc_ieq( w, "waitframes" ) ) {
        c.op = SC_WAITFRAMES; ok = ARGS( 1, 1 ) && sc_number( t[1].s, &c.a, 0, 1000000 );
    } else if ( sc_ieq( w, "waitprompt" ) ) {
        c.op = SC_WAITPROMPT; c.a = 30000; ok = ARGS( 0, 1 ) && ( n == 1 || sc_number( t[1].s, &c.a, 1, 3600000 ) );
    } else if ( sc_ieq( w, "waittext" ) ) {
        c.op = SC_WAITTEXT; c.a = 30000; ok = ARGS( 1, 2 ) && t[1].s[0] != '\0' && ( n == 2 || sc_number( t[2].s, &c.a, 1, 3600000 ) );
        if ( ok ) { c.str = t[1].s; t[1].s = 0; }
    } else if ( sc_ieq( w, "type" ) || sc_ieq( w, "typeln" ) ) {
        c.op = SC_TYPE; ok = ARGS( 1, 1 ) && t[1].quoted;
        if ( !ok ) {
            *msg = "a quoted string is needed";
        } else {
            size_t l = strlen( t[1].s );
            c.str = (char*) malloc( l + 2 );
            if ( c.str == 0 ) { *msg = "out of memory"; ok = false; }
            else { memcpy( c.str, t[1].s, l ); if ( sc_ieq( w, "typeln" ) ) c.str[l++] = '\n'; c.str[l] = '\0'; }
        }
    } else if ( sc_ieq( w, "typedelay" ) ) {
        c.op = SC_TYPEDELAY; ok = ARGS( 1, 1 ) && sc_number( t[1].s, &c.a, 0, 10000 );
    } else if ( sc_ieq( w, "key" ) ) {
        c.op = SC_KEY; c.a = 40; ok = ARGS( 1, 2 ) && sc_keyspec( t[1].s, &c.sym, &c.mods ) && ( n == 2 || sc_number( t[2].s, &c.a, 0, 60000 ) );
        if ( !ok ) *msg = "bad key (RETURN, F1, UP, a, ctrl+c ...) or hold time";
    } else if ( sc_ieq( w, "keydown" ) || sc_ieq( w, "keyup" ) ) {
        c.op = sc_ieq( w, "keydown" ) ? SC_KEYDOWN : SC_KEYUP; ok = ARGS( 1, 1 ) && sc_keyspec( t[1].s, &c.sym, &c.mods );
        if ( !ok ) *msg = "bad key (RETURN, F1, UP, a, ctrl+c ...)";
    } else if ( sc_ieq( w, "mouse" ) ) {
        c.op = SC_MOUSE; c.haspos = true; ok = ARGS( 2, 2 ) && sc_number( t[1].s, &c.a, 0, 639 ) && sc_number( t[2].s, &c.b, 0, 299 );
        if ( !ok ) *msg = "mouse X Y (0..639, 0..299)";
    } else if ( sc_ieq( w, "mousedown" ) || sc_ieq( w, "mouseup" ) ) {
        c.op = sc_ieq( w, "mousedown" ) ? SC_MOUSEDOWN : SC_MOUSEUP; c.button = SDL_BUTTON_LEFT;
        ok = ARGS( 0, 1 ) && ( n == 1 || ( c.button = sc_button( t[1].s ) ) != 0 );
    } else if ( sc_ieq( w, "click" ) ) {
        c.op = SC_CLICK; c.button = SDL_BUTTON_LEFT;
        int i = 1;
        if ( n > 1 && sc_button( t[1].s ) != 0 ) { c.button = sc_button( t[1].s ); ++i; }
        if ( n == i ) {
            ok = true;
        } else if ( n == i + 2 ) {
            c.haspos = true;
            ok = sc_number( t[i].s, &c.a, 0, 639 ) && sc_number( t[i+1].s, &c.b, 0, 299 );
        }
    } else if ( sc_ieq( w, "wheel" ) ) {
        c.op = SC_WHEEL; ok = ARGS( 1, 1 ) && sc_number( t[1].s, &c.a, -100, 100 );
    } else if ( sc_ieq( w, "shot" ) || sc_ieq( w, "dumptext" ) ) {
        c.op = sc_ieq( w, "shot" ) ? SC_SHOT : SC_DUMPTEXT; ok = ARGS( 1, 1 ) && t[1].s[0] != '\0';
        if ( ok ) { c.str = t[1].s; t[1].s = 0; }
    } else if ( sc_ieq( w, "pixel" ) ) {            // pixel X Y RRGGBB [TOLERANCE]: the composed screen's pixel (roadmap item 105)
        c.op = SC_PIXEL;
        ok = ARGS( 3, 4 ) && sc_number( t[1].s, &c.a, 0, 4095 ) && sc_number( t[2].s, &c.b, 0, 4095 ) && strlen( t[3].s ) == 6U && strspn( t[3].s, "0123456789abcdefABCDEF" ) == 6U;
        if ( ok ) {
            c.c = strtol( t[3].s, 0, 16 );
            ok = n == 4 || sc_number( t[4].s, &c.d, 0, 255 );
        }
    } else if ( sc_ieq( w, "compare" ) ) {          // compare "reference" [TOLERANCE [MAXBAD [DIFFFILE]]]: the composed screen against a picture file
        c.op = SC_COMPARE;
        ok = ARGS( 1, 4 ) && t[1].s[0] != '\0' && ( n < 3 || sc_number( t[2].s, &c.a, 0, 255 ) ) && ( n < 4 || sc_number( t[3].s, &c.b, 0, 100000000 ) );
        if ( ok ) {
            c.str = t[1].s; t[1].s = 0;
            if ( n == 5 ) { c.str2 = t[4].s; t[4].s = 0; }
        }
    } else if ( sc_ieq( w, "atframe" ) ) {          // atframe N: wait until N frames have passed since the script began (what --record writes; no drift)
        c.op = SC_ATFRAME; ok = ARGS( 1, 1 ) && sc_number( t[1].s, &c.a, 0, 2000000000L );
    } else if ( sc_ieq( w, "rawkey" ) ) {           // rawkey down|up SYM MODS [REPEAT]: one key event as the window got it (SDL key code, KMOD_* bits)
        c.op = SC_RAWKEY;
        ok = ARGS( 3, 4 ) && ( sc_ieq( t[1].s, "down" ) || sc_ieq( t[1].s, "up" ) ) && sc_number( t[2].s, &c.a, 0, 2147483647L ) && sc_number( t[3].s, &c.b, 0, 65535 ) &&
            ( n < 5 || sc_number( t[4].s, &c.c, 0, 255 ) );
        c.d = ok && sc_ieq( t[1].s, "down" );
    } else if ( sc_ieq( w, "rawtext" ) ) {          // rawtext "text": one text input event (UTF-8)
        c.op = SC_RAWTEXT; ok = ARGS( 1, 1 ) && t[1].s[0] != '\0' && strlen( t[1].s ) < SDL_TEXTINPUTEVENT_TEXT_SIZE;
        if ( ok ) { c.str = t[1].s; t[1].s = 0; }
    } else if ( sc_ieq( w, "rawmouse" ) ) {         // rawmouse X Y [STATE]: a motion event (STATE: SDL's button mask)
        c.op = SC_RAWMOUSE; ok = ARGS( 2, 3 ) && sc_number( t[1].s, &c.a, -100000, 100000 ) && sc_number( t[2].s, &c.b, -100000, 100000 ) && ( n < 4 || sc_number( t[3].s, &c.c, 0, 255 ) );
    } else if ( sc_ieq( w, "rawbutton" ) ) {        // rawbutton down|up BUTTON X Y: a button event (SDL button number)
        c.op = SC_RAWBUTTON;
        ok = ARGS( 4, 4 ) && ( sc_ieq( t[1].s, "down" ) || sc_ieq( t[1].s, "up" ) ) && sc_number( t[2].s, &c.c, 1, 31 ) && sc_number( t[3].s, &c.a, -100000, 100000 ) && sc_number( t[4].s, &c.b, -100000, 100000 );
        c.d = ok && sc_ieq( t[1].s, "down" );
    } else if ( sc_ieq( w, "rawwheel" ) ) {         // rawwheel Y: a wheel event
        c.op = SC_RAWWHEEL; ok = ARGS( 1, 1 ) && sc_number( t[1].s, &c.a, -100, 100 );
    } else if ( sc_ieq( w, "quit" ) ) {
        c.op = SC_QUIT; ok = ARGS( 0, 1 ) && ( n == 1 || sc_number( t[1].s, &c.a, 0, 255 ) );
    } else {
        *msg = "unknown command";
    }
    #undef ARGS
    sc_freetoks( t, n );
    if ( !ok ) {
        free( c.str );
        return false;
    }
    if ( !sc_add( &c ) ) {
        free( c.str );
        *msg = "out of memory";
        return false;
    }
    return true;
}

bool sdlscript_load( const char* file, char* err, size_t errsize ) {
    FILE* f = fopen( file, "r" );
    if ( f == 0 ) {
        snprintf( err, errsize, "%s: %s", file, strerror( errno ) );
        return false;
    }
    snprintf( sc_file, sizeof(sc_file), "%s", file );
    char* line = 0;
    size_t cap = 0;
    ssize_t len;
    int ln = 0;
    bool ok = true;
    while ( ok && ( len = getline( &line, &cap, f ) ) >= 0 ) {
        ++ln;
        while ( len > 0 && ( line[len-1] == '\n' || line[len-1] == '\r' ) ) {
            line[--len] = '\0';
        }
        const char* msg = 0;
        if ( !sc_parseline( line, ln, &msg ) ) {
            snprintf( err, errsize, "%s:%d: %s", file, ln, msg ? msg : "error" );
            ok = false;
        }
    }
    free( line );
    fclose( f );
    return ok;
}

bool sdlscript_loaded( void ) {
    return sc_ncmds > 0;
}

// -- running -----------------------------------------------------------------------------------------

static void sc_sleep_ms( long ms ) {
    struct timespec ts = { ms / 1000, ( ms % 1000 ) * 1000000L };
    nanosleep( &ts, 0 );
}

// ends the process with the status (exit() from this thread ended with status 0: the main thread's own exit path won the race): the AV thread is closed first
static void sc_exit( int status ) {
    fflush( stdout );
    fflush( stderr );
    av_shutdown();
    sdlscript_record_close();
    _exit( assertlog_status( status ) );
}

static void sc_fail( const sc_cmd_t* c, const char* msg ) {
    fprintf( stderr, "script %s:%d: %s\n", sc_file, c->line, msg );
    sc_exit( 3 );
}

static void sc_push( SDL_Event* e ) {
    for ( int i=0; i < 200; ++i ) {                 // (a full queue: the screen thread is busy; try for a second)
        if ( SDL_PushEvent( e ) >= 0 ) {
            return;
        }
        sc_sleep_ms( 5 );
    }
}

static unsigned sc_modmask = 0;                     // the modifiers that are held now (KMOD_*)
static long sc_typedelay = 5;

static void sc_key( int sym, unsigned mods, bool down ) {
    SDL_Event e;
    memset( &e, 0, sizeof(e) );
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.timestamp = SDL_GetTicks();
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.key.keysym.sym = sym;
    e.key.keysym.scancode = SDL_GetScancodeFromKey( sym );
    e.key.keysym.mod = (Uint16) mods;
    sc_push( &e );
}

// the pushed events don't change SDL's own modifier state, which the key handling reads when it processes the event: set it, and keep it until the queue is empty
static void sc_setmods( unsigned mods ) {
    sc_modmask = mods;
    SDL_SetModState( (SDL_Keymod) mods );
}

static void sc_drain( void ) {
    for ( int i=0; i < 100 && SDL_HasEvents( SDL_KEYDOWN, SDL_TEXTINPUT ); ++i ) {
        sc_sleep_ms( 5 );
    }
    sc_sleep_ms( 20 );
}

static const struct { unsigned kmod; int sym; } sc_modkeys[] = { { KMOD_LSHIFT, SDLK_LSHIFT }, { KMOD_LCTRL, SDLK_LCTRL }, { KMOD_LALT, SDLK_LALT }, { KMOD_LGUI, SDLK_LGUI } };

static void sc_modsdown( unsigned mods, bool down ) {
    for ( size_t i = 0; i < 4; ++i ) {
        if ( ( mods & sc_modkeys[i].kmod ) != 0 ) {
            sc_key( sc_modkeys[i].sym, sc_modmask, down );
        }
    }
}

static void sc_press( int sym, unsigned mods, long hold ) {
    sc_setmods( sc_modmask | mods );
    sc_modsdown( mods, true );
    sc_key( sym, sc_modmask, true );
    sc_sleep_ms( hold );
    sc_key( sym, sc_modmask, false );
    sc_modsdown( mods, false );
    sc_drain();
    sc_setmods( sc_modmask & ~mods );
}

// the line input's queue holds 16 keys and drops what comes in when it is full (a person never types that fast): keep at most two characters (six events)
// waiting in SDL's queue, which the screen thread empties once a frame
static void sc_throttle( void ) {
    SDL_Event ev[8];
    for ( int i=0; i < 400; ++i ) {                 // (2 s at most: the screen thread may be gone)
        int n = SDL_PeepEvents( ev, 8, SDL_PEEKEVENT, SDL_KEYDOWN, SDL_TEXTINPUT );
        if ( n < 6 ) {
            return;
        }
        sc_sleep_ms( 5 );
    }
}

static void sc_type( const char* s ) {
    for ( const unsigned char* p = (const unsigned char*) s; *p; ) {
        int c = *p;
        sc_throttle();
        if ( c == '\n' ) {
            sc_press( SDLK_RETURN, 0, 5 ); ++p;
        } else if ( c == '\t' ) {
            sc_press( SDLK_TAB, 0, 5 ); ++p;
        } else if ( c == 27 ) {
            sc_press( SDLK_ESCAPE, 0, 5 ); ++p;
        } else if ( c >= 32 && c < 127 ) {
            bool upper = c >= 'A' && c <= 'Z';
            int sym = upper ? c + 32 : c;
            unsigned m = upper ? KMOD_LSHIFT : 0;
            sc_key( sym, m, true );
            SDL_Event e;
            memset( &e, 0, sizeof(e) );
            e.type = SDL_TEXTINPUT;
            e.text.timestamp = SDL_GetTicks();
            e.text.text[0] = (char) c;
            sc_push( &e );
            sc_key( sym, m, false );
            ++p;
        } else if ( c >= 0xC0 ) {                   // a UTF-8 character: text input only
            size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
            SDL_Event e;
            memset( &e, 0, sizeof(e) );
            e.type = SDL_TEXTINPUT;
            e.text.timestamp = SDL_GetTicks();
            for ( size_t i=0; i < n && p[i] != '\0'; ++i ) {
                e.text.text[i] = (char) p[i];
            }
            p += n;
            sc_push( &e );
        } else {
            ++p;                                    // (other control codes and stray bytes: dropped)
        }
        sc_sleep_ms( sc_typedelay );
    }
    sc_drain();
}

static void sc_mouse_to( long x, long y ) {
    SDL_Event e;
    memset( &e, 0, sizeof(e) );
    e.type = SDL_MOUSEMOTION;
    e.motion.timestamp = SDL_GetTicks();
    e.motion.x = (Sint32) x; e.motion.y = (Sint32) y;
    e.motion.state = 0;
    sc_push( &e );
}

static long sc_mx = 0, sc_my = 0;
static unsigned sc_buttons = 0;

static void sc_button_event( int button, bool down ) {
    SDL_Event e;
    memset( &e, 0, sizeof(e) );
    e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.timestamp = SDL_GetTicks();
    e.button.button = (Uint8) button;
    e.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.button.clicks = 1;
    e.button.x = (Sint32) sc_mx; e.button.y = (Sint32) sc_my;
    sc_push( &e );
    if ( down ) sc_buttons |= SDL_BUTTON( button ); else sc_buttons &= ~SDL_BUTTON( button );
}

// the rows of the text screen as characters (control codes and empty cells as blanks); row y into out (w + 1 bytes), ISO-8859-15 bytes
static void sc_row( int y, int w, char* out ) {
    for ( int x=0; x < w; ++x ) {
        unsigned c = TXTSCR_CELL_CHR( txtscr_getdisplaycell( y, x ) );
        out[x] = (char)( c < 32 || c == 127 ? ' ' : c );
    }
    out[w] = '\0';
}

static bool sc_hastext( const char* needle ) {
    int w = 0, h = 0;
    txtscr_getscreensize( &w, &h );
    char* row = (char*) malloc( (size_t) w + 1 );
    if ( row == 0 ) {
        return false;
    }
    bool found = false;
    for ( int y=0; y < h && !found; ++y ) {
        sc_row( y, w, row );
        found = strstr( row, needle ) != 0;
    }
    free( row );
    return found;
}

static bool sc_dumptext( const char* file ) {
    int w = 0, h = 0;
    txtscr_getscreensize( &w, &h );
    FILE* f = fopen( file, "w" );
    char* row = (char*) malloc( (size_t) w + 1 );
    char* u = (char*) malloc( (size_t) w * 4 + 1 );
    if ( f == 0 || row == 0 || u == 0 ) {
        if ( f ) fclose( f );
        free( row ); free( u );
        return false;
    }
    for ( int y=0; y < h; ++y ) {
        sc_row( y, w, row );
        int e = w;
        while ( e > 0 && row[e-1] == ' ' ) --e;
        size_t n = keyseq_latin9_to_utf8( row, (size_t) e, u );
        fwrite( u, 1, n, f );
        fputc( '\n', f );
    }
    bool ok = fclose( f ) == 0;
    free( row ); free( u );
    return ok;
}

static uint64_t sc_now_ms( void ) {
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (uint64_t) ts.tv_sec * 1000U + (uint64_t) ts.tv_nsec / 1000000U;
}

static uint64_t sc_basef;                        // the frame count when the script began (atframe counts from it)

static void sc_run( void ) {
    sc_basef = sdlscr_getframecnt();
    for ( size_t i=0; i < sc_ncmds; ++i ) {
        const sc_cmd_t* c = &sc_cmds[i];
        if ( sdlscr_term() ) {
            return;
        }
        switch ( c->op ) {
            case SC_WAIT:
                sc_sleep_ms( c->a );
                break;
            case SC_WAITFRAMES: {
                uint64_t until = sdlscr_getframecnt() + (uint64_t) c->a, t0 = sc_now_ms();
                while ( sdlscr_getframecnt() < until && !sdlscr_term() ) {
                    sc_sleep_ms( 2 );
                    if ( sc_now_ms() - t0 > 60000U + (uint64_t) c->a * 100U ) sc_fail( c, "waitframes: the screen does not run" );
                }
                break;
            }
            case SC_WAITPROMPT: {
                uint64_t t0 = sc_now_ms();
                while ( sdlscr_inputwaiting() && sc_now_ms() - t0 < 200 ) {         // (the RETURN may not have been taken yet)
                    sc_sleep_ms( 5 );
                }
                uint64_t since = 0;
                for (;;) {
                    if ( sdlscr_term() ) return;
                    if ( sdlscr_inputwaiting() ) {
                        if ( since == 0 ) since = sc_now_ms();
                        if ( sc_now_ms() - since >= 100 ) break;
                    } else {
                        since = 0;
                    }
                    if ( sc_now_ms() - t0 > (uint64_t) c->a ) sc_fail( c, "waitprompt: time-out" );
                    sc_sleep_ms( 5 );
                }
                break;
            }
            case SC_WAITTEXT: {
                char latin[512];
                size_t n = keyseq_utf8_to_latin9( c->str, strlen( c->str ) < sizeof(latin) - 1 ? strlen( c->str ) : sizeof(latin) - 1, latin );
                latin[n] = '\0';
                uint64_t t0 = sc_now_ms();
                while ( !sc_hastext( latin ) ) {
                    if ( sdlscr_term() ) return;
                    if ( sc_now_ms() - t0 > (uint64_t) c->a ) sc_fail( c, "waittext: time-out" );
                    sc_sleep_ms( 10 );
                }
                break;
            }
            case SC_TYPE:
                sc_type( c->str );
                break;
            case SC_TYPEDELAY:
                sc_typedelay = c->a;
                break;
            case SC_KEY:
                sc_press( c->sym, c->mods, c->a );
                break;
            case SC_KEYDOWN:
                sc_setmods( sc_modmask | c->mods );
                sc_modsdown( c->mods, true );
                sc_key( c->sym, sc_modmask, true );
                sc_drain();
                break;
            case SC_KEYUP:
                sc_key( c->sym, sc_modmask, false );
                sc_modsdown( c->mods, false );
                sc_drain();
                sc_setmods( sc_modmask & ~c->mods );
                break;
            case SC_MOUSE:
                sc_mx = c->a; sc_my = c->b;
                sc_mouse_to( sc_mx, sc_my );
                sc_sleep_ms( 20 );
                break;
            case SC_MOUSEDOWN: case SC_MOUSEUP:
                sc_button_event( c->button, c->op == SC_MOUSEDOWN );
                sc_sleep_ms( 40 );
                break;
            case SC_CLICK:
                if ( c->haspos ) {
                    sc_mx = c->a; sc_my = c->b;
                    sc_mouse_to( sc_mx, sc_my );
                    sc_sleep_ms( 40 );
                }
                sc_button_event( c->button, true );
                sc_sleep_ms( 60 );
                sc_button_event( c->button, false );
                sc_sleep_ms( 40 );
                break;
            case SC_WHEEL: {
                SDL_Event e;
                memset( &e, 0, sizeof(e) );
                e.type = SDL_MOUSEWHEEL;
                e.wheel.timestamp = SDL_GetTicks();
                e.wheel.y = (Sint32) c->a;
                e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
                sc_push( &e );
                sc_sleep_ms( 40 );
                break;
            }
            case SC_ATFRAME: {
                uint64_t until = sc_basef + (uint64_t) c->a, t0 = sc_now_ms();
                while ( sdlscr_getframecnt() < until && !sdlscr_term() ) {
                    sc_sleep_ms( 2 );
                    if ( sc_now_ms() - t0 > 60000U + (uint64_t) c->a * 100U ) sc_fail( c, "atframe: the screen does not run" );
                }
                break;
            }
            case SC_RAWKEY: {
                for ( int i=0; i < 200 && SDL_HasEvents( SDL_KEYDOWN, SDL_KEYUP ); ++i ) {      // (the modifier state is global: the key before has to be taken first)
                    sc_sleep_ms( 2 );
                }
                SDL_SetModState( (SDL_Keymod) c->b );
                SDL_Event e;
                memset( &e, 0, sizeof(e) );
                e.type = c->d ? SDL_KEYDOWN : SDL_KEYUP;
                e.key.timestamp = SDL_GetTicks();
                e.key.state = c->d ? SDL_PRESSED : SDL_RELEASED;
                e.key.repeat = (Uint8) c->c;
                e.key.keysym.sym = (SDL_Keycode) c->a;
                e.key.keysym.scancode = SDL_GetScancodeFromKey( (SDL_Keycode) c->a );
                e.key.keysym.mod = (Uint16) c->b;
                sc_push( &e );
                break;
            }
            case SC_RAWTEXT: {
                SDL_Event e;
                memset( &e, 0, sizeof(e) );
                e.type = SDL_TEXTINPUT;
                e.text.timestamp = SDL_GetTicks();
                snprintf( e.text.text, sizeof(e.text.text), "%s", c->str );
                sc_push( &e );
                break;
            }
            case SC_RAWMOUSE: {
                SDL_Event e;
                memset( &e, 0, sizeof(e) );
                e.type = SDL_MOUSEMOTION;
                e.motion.timestamp = SDL_GetTicks();
                e.motion.x = (Sint32) c->a; e.motion.y = (Sint32) c->b;
                e.motion.state = (Uint32) c->c;
                sc_push( &e );
                break;
            }
            case SC_RAWBUTTON: {
                SDL_Event e;
                memset( &e, 0, sizeof(e) );
                e.type = c->d ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
                e.button.timestamp = SDL_GetTicks();
                e.button.button = (Uint8) c->c;
                e.button.state = c->d ? SDL_PRESSED : SDL_RELEASED;
                e.button.clicks = 1;
                e.button.x = (Sint32) c->a; e.button.y = (Sint32) c->b;
                sc_push( &e );
                break;
            }
            case SC_RAWWHEEL: {
                SDL_Event e;
                memset( &e, 0, sizeof(e) );
                e.type = SDL_MOUSEWHEEL;
                e.wheel.timestamp = SDL_GetTicks();
                e.wheel.y = (Sint32) c->a;
                e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
                sc_push( &e );
                break;
            }
            case SC_SHOT: {
                size_t cap = (size_t) SHOT_MAXW * (size_t) SHOT_MAXH;
                uint32_t* pix = (uint32_t*) malloc( sizeof(uint32_t) * cap );
                int w = 0, h = 0;
                const char* err = 0;
                if ( pix == 0 ) sc_fail( c, "out of memory" );
                if ( !shot_grab_size( pix, cap, &w, &h ) ) sc_fail( c, "shot: no picture from the screen" );
                if ( !avstmt_write_picture( pix, w, h, c->str, &err ) ) sc_fail( c, err ? err : "shot: can't write the file" );
                free( pix );
                break;
            }
            case SC_PIXEL: {
                size_t cap = (size_t) SHOT_MAXW * (size_t) SHOT_MAXH;
                uint32_t* pix = (uint32_t*) malloc( sizeof(uint32_t) * cap );
                int w = 0, h = 0;
                if ( pix == 0 ) sc_fail( c, "out of memory" );
                if ( !shot_grab_size( pix, cap, &w, &h ) ) sc_fail( c, "pixel: no picture from the screen" );
                if ( c->a >= w || c->b >= h ) sc_fail( c, "pixel: outside the picture" );
                uint32_t got = pix[(size_t) c->b * (size_t) w + (size_t) c->a] & 0xFFFFFFU, want = (uint32_t) c->c;
                free( pix );
                int dr = abs( (int)( ( got >> 16 ) & 255U ) - (int)( ( want >> 16 ) & 255U ) ), dg = abs( (int)( ( got >> 8 ) & 255U ) - (int)( ( want >> 8 ) & 255U ) ),
                    db = abs( (int)( got & 255U ) - (int)( want & 255U ) );
                if ( dr > c->d || dg > c->d || db > c->d ) {
                    char msg[120];
                    snprintf( msg, sizeof(msg), "pixel %ld,%ld is %06X, expected %06X (tolerance %ld)", c->a, c->b, got, want, c->d );
                    sc_fail( c, msg );
                }
                break;
            }
            case SC_COMPARE: {
                size_t cap = (size_t) SHOT_MAXW * (size_t) SHOT_MAXH;
                uint32_t* pix = (uint32_t*) malloc( sizeof(uint32_t) * cap );
                uint32_t* ref = 0;
                int w = 0, h = 0, rw = 0, rh = 0;
                const char* err = 0;
                if ( pix == 0 ) sc_fail( c, "out of memory" );
                if ( !shot_grab_size( pix, cap, &w, &h ) ) sc_fail( c, "compare: no picture from the screen" );
                if ( !avstmt_read_picture( c->str, &ref, &rw, &rh, &err ) ) {
                    char msg[300];
                    snprintf( msg, sizeof(msg), "compare: %s: %s", c->str, err ? err : "can't read the reference" );
                    sc_fail( c, msg );
                }
                if ( rw != w || rh != h ) {
                    char msg[120];
                    snprintf( msg, sizeof(msg), "compare: the screen is %d x %d, the reference %d x %d", w, h, rw, rh );
                    sc_fail( c, msg );
                }
                picdiff_t pd;
                uint32_t* dp = c->str2 != 0 ? (uint32_t*) malloc( sizeof(uint32_t) * (size_t) w * (size_t) h ) : 0;
                picdiff_compare( pix, ref, w, h, (int) c->a, &pd, dp );
                if ( pd.bad > c->b ) {
                    char msg[200];
                    if ( dp != 0 ) {
                        avstmt_write_picture( dp, w, h, c->str2, &err );
                    }
                    snprintf( msg, sizeof(msg), "compare: %ld pixels differ by more than %ld (largest difference %d, in x %d..%d y %d..%d; allowed: %ld pixels)",
                        pd.bad, c->a, pd.maxdiff, pd.x0, pd.x1, pd.y0, pd.y1, c->b );
                    sc_fail( c, msg );
                }
                free( dp ); free( ref ); free( pix );
                break;
            }
            case SC_DUMPTEXT:
                if ( !sc_dumptext( c->str ) ) sc_fail( c, "dumptext: can't write the file" );
                break;
            case SC_ECHO:
                fprintf( stderr, "script %s:%d: %s\n", sc_file, c->line, c->str );
                fflush( stderr );
                break;
            case SC_QUIT:
                sc_exit( (int) c->a );
        }
    }
}

static int sc_thread( void* arg ) {
    (void) arg;
    sc_run();
    return 0;
}

void sdlscript_start( void ) {
    static bool started = false;
    if ( started || sc_ncmds == 0 ) {
        return;
    }
    started = true;
    SDL_Thread* th = SDL_CreateThread( sc_thread, "script", 0 );
    if ( th != 0 ) {
        SDL_DetachThread( th );
    } else {
        fprintf( stderr, "script %s: can't start the thread\n", sc_file );
    }
}

// -- recording (--record=FILE, roadmap item 106) -------------------------------------------------------

static FILE*        rec_file;
static uint64_t     rec_base;                       // the frame count when the recording began
static uint64_t     rec_last = (uint64_t) -1;       // the frame of the last atframe written
static bool         rec_pend;                       // a mouse motion waits (only the last one of a frame is written)
static uint64_t     rec_pframe;
static int          rec_px, rec_py;
static unsigned     rec_pstate;

bool sdlscript_record_open( const char* file, char* err, size_t errsize ) {
    rec_file = fopen( file, "w" );
    if ( rec_file == 0 ) {
        snprintf( err, errsize, "%s: %s", file, strerror( errno ) );
        return false;
    }
    fprintf( rec_file, "# Engine1999 input recording (--record): replay it with --script=%s\n# (add --fixedstep for the same timing in every run)\n", file );
    fflush( rec_file );
    return true;
}

bool sdlscript_recording( void ) {
    return rec_file != 0;
}

void sdlscript_record_start( void ) {
    if ( rec_file != 0 ) {
        rec_base = sdlscr_getframecnt();
    }
}

static void rec_frame( uint64_t frame ) {
    if ( frame != rec_last ) {
        fprintf( rec_file, "atframe %llu\n", (unsigned long long)( frame - rec_base ) );
        rec_last = frame;
    }
}

static void rec_flushmotion( void ) {
    if ( rec_pend ) {
        rec_frame( rec_pframe );
        fprintf( rec_file, "rawmouse %d %d %u\n", rec_px, rec_py, rec_pstate );
        rec_pend = false;
    }
}

static void rec_string( const char* s ) {
    fputc( '"', rec_file );
    for ( const unsigned char* p = (const unsigned char*) s; *p; ++p ) {
        if ( *p == '"' || *p == '\\' || *p < 32 || *p == 127 ) {
            fprintf( rec_file, "\\x%02X", *p );
        } else {
            fputc( *p, rec_file );
        }
    }
    fputc( '"', rec_file );
}

void sdlscript_record( const SDL_Event* ev ) {
    if ( rec_file == 0 ) {
        return;
    }
    uint64_t frame = sdlscr_getframecnt();
    if ( ev->type == SDL_MOUSEMOTION ) {
        if ( rec_pend && rec_pframe != frame ) {
            rec_flushmotion();
        }
        rec_pend = true;
        rec_pframe = frame;
        rec_px = ev->motion.x; rec_py = ev->motion.y; rec_pstate = ev->motion.state & 255U;
        return;
    }
    if ( ev->type != SDL_KEYDOWN && ev->type != SDL_KEYUP && ev->type != SDL_TEXTINPUT && ev->type != SDL_MOUSEBUTTONDOWN && ev->type != SDL_MOUSEBUTTONUP &&
         ev->type != SDL_MOUSEWHEEL ) {
        return;
    }
    rec_flushmotion();
    rec_frame( frame );
    switch ( ev->type ) {
        case SDL_KEYDOWN: case SDL_KEYUP:
            fprintf( rec_file, "rawkey %s %d %u %d\n", ev->type == SDL_KEYDOWN ? "down" : "up", (int) ev->key.keysym.sym, (unsigned) ev->key.keysym.mod, (int) ev->key.repeat );
            break;
        case SDL_TEXTINPUT:
            fputs( "rawtext ", rec_file );
            rec_string( ev->text.text );
            fputc( '\n', rec_file );
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            fprintf( rec_file, "rawbutton %s %d %d %d\n", ev->type == SDL_MOUSEBUTTONDOWN ? "down" : "up", (int) ev->button.button, (int) ev->button.x, (int) ev->button.y );
            break;
        default:
            fprintf( rec_file, "rawwheel %d\n", (int)( ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y ) );
            break;
    }
    fflush( rec_file );
}

void sdlscript_record_close( void ) {
    if ( rec_file != 0 ) {
        rec_flushmotion();
        fclose( rec_file );
        rec_file = 0;
    }
}
