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

#include "house.h"
#include "noise.h"

// -- the generator: a port of GENHOUSE of tools/house3d.bas (the order of the random numbers is the same) -----------------------------------------------------

typedef struct {
    house_t* h;
    int64_t  sd;
    int64_t  rc;
    bool     okp;
    int      pw;
    double   lq[4];
    bool     walk;                  // the additions of 2026-11-28: clear zones at the outer doors, no room cut off (the BASIC generator has neither)
} gen_t;

#define TW ( (double) HOUSE_TW )

static double rn( gen_t* g ) {
    ++g->rc;
    return nz_hash( g->sd * 7919, g->rc, 17, 0 );
}

static int ri( gen_t* g, int a, int b ) {
    return a + (int) floor( rn( g ) * (double)( b - a + 1 ) );
}

// is the box free of furniture and of the clearances of the doors and stairs of floor f?
static bool freebox( const gen_t* g, int f, double x1, double y1, double x2, double y2 ) {
    const house_t* h = g->h;
    for ( int i = 0; i < h->nfu[f]; ++i ) {
        const hfurn_t* u = &h->fu[f][i];
        if ( x1 < u->x2 && u->x1 < x2 && y1 < u->y2 && u->y1 < y2 ) { return false; }
    }
    for ( int i = 0; i < h->ncl[f]; ++i ) {
        const double* c = h->cl[f][i];
        if ( x1 < c[2] && c[0] < x2 && y1 < c[3] && c[1] < y2 ) { return false; }
    }
    return true;
}

static void addroom( gen_t* g, int f, double x1, double y1, double x2, double y2, int t ) {
    house_t* h = g->h;
    int n = h->nrm[f];
    if ( n >= HOUSE_MAXROOMS ) { return; }
    hroom_t* r = &h->rm[f][n];
    r->x1 = x1; r->y1 = y1; r->x2 = x2; r->y2 = y2; r->type = t; r->color = 20 + ri( g, 0, 5 );
    h->nrm[f] = n + 1;
}

static void adddoor( gen_t* g, int f, int ax, double x, double y, double w ) {
    house_t* h = g->h;
    int n = h->ndor[f];
    if ( n < HOUSE_MAXDOORS ) {
        h->dor[f][n].axis = ax; h->dor[f][n].x = x; h->dor[f][n].y = y; h->dor[f][n].w = w;
        h->ndor[f] = n + 1;
    }
    int c = h->ncl[f];
    if ( c < HOUSE_MAXCLEAR ) {
        double* q = h->cl[f][c];
        if ( ax == 0 ) { q[0] = x - 9; q[1] = y - w / 2; q[2] = x + 10; q[3] = y + w / 2; }
        else           { q[0] = x - w / 2; q[1] = y - 9; q[2] = x + w / 2; q[3] = y + 10; }
        h->ncl[f] = c + 1;
    }
}

static void addwin( gen_t* g, int f, int side, double pp, double w, double sl, double hd, int k ) {
    house_t* h = g->h;
    if ( h->nwin >= HOUSE_MAXWINS ) { return; }
    hwin_t* x = &h->win[h->nwin++];
    x->floor = f; x->side = side; x->pos = pp; x->w = w; x->sill = sl; x->head = hd; x->kind = k;
}

static void wallwin( gen_t* g, int f, int side, double a1, double a2, double w, double sl, double hd, int k ) {
    int n = (int) floor( ( a2 - a1 ) / 32.0 );
    if ( n < 1 ) { n = 1; }
    double w2 = w, s2 = sl, h2 = hd;
    int k2 = k;
    if ( k2 == 1 ) {
        if ( a2 - a1 < 28.0 ) {
            k2 = 0;
        } else {
            n = 1; w2 = 20; s2 = 0; h2 = 22;
        }
    }
    for ( int p = 0; p < n; ++p ) {
        double pp = a1 + ( a2 - a1 ) * ( p + 0.5 ) / n;
        if ( side == 2 ) {                  // the chimney on the west wall (features(): dy/2 - 4 .. dy/2 + 4): a window beside it with 2 dm to spare, never behind it (owner, 2026-12-04:
            double cy = g->h->dy / 2, gap = 6 + w2 / 2;                         // one looked out at the chimney's bricks, half of the window painted, flickering under the wallpaper)
            if ( fabs( pp - cy ) < gap ) {
                bool lo = cy - gap - w2 / 2 >= a1 + 2, hi = cy + gap + w2 / 2 <= a2 - 2;
                if ( lo && ( !hi || pp < cy ) ) { pp = cy - gap; }
                else if ( hi ) { pp = cy + gap; }
                else { continue; }
            }
        }
        addwin( g, f, side, pp, w2, s2, h2, k2 );
    }
}

static void roomwin( gen_t* g, int f, int i ) {
    const house_t* h = g->h;
    const hroom_t* r = &h->rm[f][i];
    double w = 12, sl = 9, hd = 21;
    if ( r->type == 2 || r->type == 9 ) { w = 6; sl = 14; hd = 22; }
    if ( r->y1 == TW ) { wallwin( g, f, 0, r->x1, r->x2, w, sl, hd, 0 ); }
    if ( r->y2 == h->dy - TW ) {
        int k = r->type == 3 ? 1 : 0;
        wallwin( g, f, 1, r->x1, r->x2, w, sl, hd, k );
    }
    if ( r->x1 == TW ) { wallwin( g, f, 2, r->y1, r->y2, w, sl, hd, 0 ); }
    if ( r->x2 == h->lx - TW ) { wallwin( g, f, 3, r->y1, r->y2, w, sl, hd, 0 ); }
}

static void addfu( gen_t* g, int f, double x1, double y1, double x2, double y2, int c ) {
    house_t* h = g->h;
    int n = h->nfu[f];
    if ( n >= HOUSE_MAXFURN ) { return; }
    hfurn_t* u = &h->fu[f][n];
    u->x1 = x1; u->y1 = y1; u->x2 = x2; u->y2 = y2; u->color = c;
    h->nfu[f] = n + 1;
}

// a piece of furniture against a wall of room i: w along the wall, hh deep; wall 0 south, 1 north, 2 west, 3 east, tried from wall on; pf 0 .. 1 where along the wall
static void setf( gen_t* g, int f, int i, double w, double hh, int wall, double pf, int c ) {
    const hroom_t* r = &g->h->rm[f][i];
    double rx1 = r->x1, ry1 = r->y1, rx2 = r->x2, ry2 = r->y2;
    g->okp = false;
    for ( int t = 0; t < 8; ++t ) {
        int wl = ( wall + t ) % 4;
        double lng = wl < 2 ? rx2 - rx1 - w : ry2 - ry1 - w;
        if ( lng >= 0 ) {
            double q = pf + t * 0.37;
            q = q - floor( q );
            double a = q * lng, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if ( wl == 0 ) { x1 = rx1 + a; y1 = ry1; x2 = x1 + w; y2 = y1 + hh; }
            if ( wl == 1 ) { x1 = rx1 + a; y2 = ry2; x2 = x1 + w; y1 = y2 - hh; }
            if ( wl == 2 ) { y1 = ry1 + a; x1 = rx1; y2 = y1 + w; x2 = x1 + hh; }
            if ( wl == 3 ) { y1 = ry1 + a; x2 = rx2; y2 = y1 + w; x1 = x2 - hh; }
            if ( x1 >= rx1 && x2 <= rx2 && y1 >= ry1 && y2 <= ry2 ) {
                if ( freebox( g, f, x1, y1, x2, y2 ) ) {
                    addfu( g, f, x1, y1, x2, y2, c );
                    g->lq[0] = x1; g->lq[1] = y1; g->lq[2] = x2; g->lq[3] = y2;
                    g->pw = wl; g->okp = true;
                    return;
                }
            }
        }
    }
}

// a piece of furniture in the open (the middle of the room, 5 dm from the walls)
static void setc( gen_t* g, int f, int i, double w, double hh, int c ) {
    const hroom_t* r = &g->h->rm[f][i];
    double rx1 = r->x1 + 5, ry1 = r->y1 + 5, rx2 = r->x2 - 5, ry2 = r->y2 - 5;
    g->okp = false;
    if ( rx2 - rx1 < w || ry2 - ry1 < hh ) { return; }
    double ax = rx2 - rx1 - w, ay = ry2 - ry1 - hh;
    for ( int t = 0; t < 8; ++t ) {
        double r1 = rn( g );
        double x1 = rx1 + ax * ( 0.5 + ( r1 - 0.5 ) * 0.5 );
        double r2 = rn( g );
        double y1 = ry1 + ay * ( 0.5 + ( r2 - 0.5 ) * 0.5 );
        double x2 = x1 + w, y2 = y1 + hh;
        if ( freebox( g, f, x1, y1, x2, y2 ) ) {
            addfu( g, f, x1, y1, x2, y2, c );
            g->lq[0] = x1; g->lq[1] = y1; g->lq[2] = x2; g->lq[3] = y2;
            g->okp = true;
            return;
        }
    }
}

// SETF with the random arguments of the BASIC calls evaluated in their order: the wall (RI(0,3)) and the place (RN())
static void setfr( gen_t* g, int f, int i, double w, double hh, int c ) {
    int wall = ri( g, 0, 3 );
    double pf = rn( g );
    setf( g, f, i, w, hh, wall, pf, c );
}

static void fitroom( gen_t* g, int f, int i ) {
    house_t* h = g->h;
    const hroom_t* r = &h->rm[f][i];
    int t = r->type;
    if ( t == 1 ) {
        setfr( g, f, i, 10, 3.5, 41 );
        setfr( g, f, i, 6, 2, 39 );
    }
    if ( t == 2 ) {
        setf( g, f, i, 4.5, 7, 1, 0.5, 54 );
        setfr( g, f, i, 4, 3.5, 54 );
    }
    if ( t == 3 ) {
        int c = 42;
        if ( rn( g ) < 0.4 ) { c = 53; }
        if ( rn( g ) < 0.25 ) { c = 58; }
        setfr( g, f, i, 20, 9, c );
        if ( g->okp ) {
            int op = g->pw + 1 - 2 * ( g->pw % 2 );
            setf( g, f, i, 15, 4.5, op, 0.5, 40 );
            setc( g, f, i, 10, 6, 41 );
        }
        setfr( g, f, i, 12, 3.5, 40 );
        setfr( g, f, i, 8, 8, c );
    }
    if ( t == 4 ) {
        setc( g, f, i, 16, 9, 40 );
        if ( g->okp ) {
            double tx1 = g->lq[0], ty1 = g->lq[1], tx2 = g->lq[2], ty2 = g->lq[3];
            for ( int n = 0; n <= 1; ++n ) {
                addfu( g, f, tx1 + 3 + n * 7, ty1 - 3.5, tx1 + 6 + n * 7, ty1 - 0.5, 41 );
                addfu( g, f, tx1 + 3 + n * 7, ty2 + 0.5, tx1 + 6 + n * 7, ty2 + 3.5, 41 );
            }
            if ( rn( g ) < 0.5 ) { addfu( g, f, tx1 - 3.5, ty1 + 3, tx1 - 0.5, ty1 + 6, 41 ); }
            if ( rn( g ) < 0.5 ) { addfu( g, f, tx2 + 0.5, ty1 + 3, tx2 + 3.5, ty1 + 6, 41 ); }
        }
        setfr( g, f, i, 14, 4, 41 );
    }
    if ( t == 5 ) {
        setf( g, f, i, r->x2 - r->x1 - 8, 6, ri( g, 0, 3 ), 0.5, 54 );
        int wl = g->pw;
        if ( g->okp ) {
            if ( wl < 2 ) { setf( g, f, i, 18, 6, 2 + ri( g, 0, 1 ), 0.5, 54 ); }
            else          { setf( g, f, i, 18, 6, ri( g, 0, 1 ), 0.5, 54 ); }
        }
        setfr( g, f, i, 6, 6, 54 );
        setc( g, f, i, 10, 8, 40 );
        if ( g->okp ) {
            double tx1 = g->lq[0], ty1 = g->lq[1], tx2 = g->lq[2], ty2 = g->lq[3];
            addfu( g, f, tx1 + 1, ty1 - 3.5, tx1 + 4, ty1 - 0.5, 41 ); addfu( g, f, tx2 - 4, ty2 + 0.5, tx2 - 1, ty2 + 3.5, 41 );
        }
    }
    if ( t == 6 ) {
        setfr( g, f, i, 14, 7, 40 );
        setfr( g, f, i, 12, 3.5, 41 );
        setfr( g, f, i, 12, 3.5, 41 );
        setfr( g, f, i, 16, 8, 42 );
    }
    if ( t == 7 ) {
        setfr( g, f, i, 18, 21, 53 );
        setfr( g, f, i, 4.5, 4.5, 40 );
        setfr( g, f, i, 4.5, 4.5, 40 );
        setfr( g, f, i, 20, 6.5, 39 );
        setfr( g, f, i, 12, 4.5, 41 );
    }
    if ( t == 8 ) {
        setfr( g, f, i, 9, 20, 42 );
        setfr( g, f, i, 12, 6, 39 );
        setfr( g, f, i, 12, 6, 40 );
        if ( r->y2 - r->y1 > 50 ) { setfr( g, f, i, 9, 20, 58 ); setfr( g, f, i, 16, 3.5, 41 ); }
    }
    if ( t == 9 ) {
        setf( g, f, i, 17, 7.5, ri( g, 0, 1 ), 0.5, 54 );
        setfr( g, f, i, 6, 5, 54 );
        setfr( g, f, i, 4.5, 7, 54 );
    }
    if ( t == 11 ) {
        setc( g, f, i, 16, 8, 40 );
        if ( g->okp ) {
            double tx1 = g->lq[0], ty1 = g->lq[1], tx2 = g->lq[2], ty2 = g->lq[3];
            addfu( g, f, tx1 + 2, ty1 - 3.5, tx1 + 5, ty1 - 0.5, 41 ); addfu( g, f, tx2 - 5, ty2 + 0.5, tx2 - 2, ty2 + 3.5, 41 );
        }
        setfr( g, f, i, 14, 3.5, 41 );
        setfr( g, f, i, 10, 6, 42 );
    }
    if ( t == 10 ) {
        setfr( g, f, i, 24, 6, 41 );
        setfr( g, f, i, 16, 3.5, 40 );
        setfr( g, f, i, 8, 8, 39 );
        setc( g, f, i, 6, 6, 40 );
    }
}

static void house_clearwalk( house_t* h );

// only the outer size in dm (the first two random numbers of house_gen): the site search of the world needs no more, and the full generator with its walking test costs ~1 ms
void house_size( int type, int64_t seed, double* lx, double* dy ) {
    gen_t gg;
    memset( &gg, 0, sizeof(gg) );
    gg.sd = seed;
    (void) type;
    *lx = ri( &gg, 124, 148 );   // (the game's houses: 20 % larger than the BASIC prototype's, see house_gen_basic)
    *dy = ri( &gg, 100, 124 );
}

static void gen_house( house_t* h, int type, int64_t seed, bool walk );

void house_gen( house_t* h, int type, int64_t seed ) { gen_house( h, type, seed, true ); }
void house_gen_basic( house_t* h, int type, int64_t seed ) { gen_house( h, type, seed, false ); }

static void gen_house( house_t* h, int type, int64_t seed, bool walk ) {
    gen_t gg, *g = &gg;
    memset( h, 0, sizeof(*h) );
    memset( g, 0, sizeof(*g) );
    g->h = h; g->sd = seed; g->walk = walk;
    h->type = type; h->seed = seed;
    // house_gen makes the larger houses of the game (owner, 2026-11-28: "I felt like Gulliver in Lilliput"): 12.4 .. 14.8 m by 10 .. 12.4 m, a ceiling height of 2.8 m, a stair run of 3.8 m, 1.2 m wide; house_gen_basic
    // keeps the sizes of the BASIC prototype tools/housegen.bas, which housetest1 compares it with
    const bool big = walk;
    h->flz[0] = 3; h->flz[1] = big ? 34 : 32;
    int ht = type;
    if ( big ) { h->lx = ri( g, 124, 148 ); h->dy = ri( g, 100, 124 ); } else { h->lx = ri( g, 100, 120 ); h->dy = ri( g, 80, 100 ); }
    double hx = big ? ri( g, 32, 38 ) : ri( g, 26, 30 ), iw = h->lx - 2 * TW;
    double lw = floor( ( iw - hx - 2 ) * ( 0.45 + rn( g ) * 0.1 ) );
    double fd = big ? ri( g, 36, 46 ) : ri( g, 28, 36 );
    if ( fd > h->dy - 50 ) { fd = h->dy - 50; }
    double wcd = big ? ri( g, 24, 30 ) : ri( g, 20, 26 );
    double xa1 = TW + lw, xa2 = xa1 + 1, xb1 = xa2 + hx, xb2 = xb1 + 1, xe = h->lx - TW, ye = h->dy - TW;
    double yf1 = TW + fd, yf2 = yf1 + 1;
    h->wy = ye - wcd - 1;
    double wy = h->wy;
    h->ss = ri( g, 0, 1 );
    const double stw = big ? 12 : 10, stl = big ? 38 : 31;
    if ( h->ss == 0 ) { h->sx1 = xa2; h->sx2 = xa2 + stw; } else { h->sx1 = xb1 - stw; h->sx2 = xb1; }
    h->sy2 = wy - ( big ? 8 : 0 ); h->sy1 = h->sy2 - stl;               // (the big houses: a landing of 0.8 m at the top, where one steps off sideways, between the stairs and the wall)
    for ( int i = 0; i <= 1; ++i ) {
        int c = h->ncl[i];
        h->cl[i][c][0] = h->sx1 - 1; h->cl[i][c][1] = h->sy1 - 1; h->cl[i][c][2] = h->sx2 + 1; h->cl[i][c][3] = h->sy2 + ( big ? 8 : 0 );
        h->ncl[i] = c + 1;
    }
    if ( big ) {                // the cellar stairs go down under the stairs up, from the landing's strip (y from sy2 to wy): that strip is free over the width of the hall on the ground floor
        int c = h->ncl[0];
        h->cl[0][c][0] = xa2; h->cl[0][c][1] = h->sy2; h->cl[0][c][2] = xb1; h->cl[0][c][3] = wy;
        h->ncl[0] = c + 1;
    }
    double xc = ( xa2 + xb1 ) / 2, xd = xc + 4;
    if ( h->ss == 1 ) { xd = xc - 4; }
    // the ground floor
    addroom( g, 0, xa2, TW, xb1, wy, 1 ); addroom( g, 0, xa2, wy + 1, xb1, ye, 2 );
    if ( h->ss == 0 ) {
        addroom( g, 0, TW, TW, xa1, yf1, 4 ); addroom( g, 0, TW, yf2, xa1, ye, 3 );
        addroom( g, 0, xb2, TW, xe, yf1, 6 ); addroom( g, 0, xb2, yf2, xe, ye, 5 );
    } else {
        addroom( g, 0, TW, TW, xa1, yf1, 6 ); addroom( g, 0, TW, yf2, xa1, ye, 5 );
        addroom( g, 0, xb2, TW, xe, yf1, 4 ); addroom( g, 0, xb2, yf2, xe, ye, 3 );
    }
    addwin( g, 0, 0, xd, 10, 0, 21, 2 );
    adddoor( g, 0, 1, xd, wy, 8 );
    if ( h->ss == 0 ) {
        adddoor( g, 0, 0, xa1, ri( g, (int) TW + 5, (int) yf1 - 5 ), 9 );
        adddoor( g, 0, 1, ( TW + xa1 ) / 2, yf1, 16 );
        adddoor( g, 0, 0, xb1, ri( g, (int) TW + 5, (int) yf1 - 5 ), 9 );
        adddoor( g, 0, 0, xb1, ri( g, (int) yf2 + 5, (int) wy - 5 ), 9 );
    } else {
        adddoor( g, 0, 0, xb1, ri( g, (int) TW + 5, (int) yf1 - 5 ), 9 );
        adddoor( g, 0, 1, ( xb2 + xe ) / 2, yf1, 16 );
        adddoor( g, 0, 0, xa1, ri( g, (int) TW + 5, (int) yf1 - 5 ), 9 );
        adddoor( g, 0, 0, xa1, ri( g, (int) yf2 + 5, (int) wy - 5 ), 9 );
    }
    // the upper floor
    addroom( g, 1, xa2, TW, xb1, wy, 1 ); addroom( g, 1, xa2, wy + 1, xb1, ye, 9 );
    if ( h->ss == 0 ) {
        addroom( g, 1, TW, TW, xa1, ye, 8 );
        addroom( g, 1, xb2, TW, xe, yf1, 8 ); addroom( g, 1, xb2, yf2, xe, ye, 7 );
    } else {
        addroom( g, 1, xb2, TW, xe, ye, 8 );
        addroom( g, 1, TW, TW, xa1, yf1, 8 ); addroom( g, 1, TW, yf2, xa1, ye, 7 );
    }
    addwin( g, 1, 0, xc, 10, 9, 21, 0 );
    adddoor( g, 1, 1, xd, wy, 8 );
    if ( h->ss == 0 ) {
        adddoor( g, 1, 0, xa1, ri( g, (int) TW + 5, (int) h->sy1 - 5 ), 9 );
        adddoor( g, 1, 0, xb1, ri( g, (int) TW + 5, (int) yf1 - 5 ), 9 );
        adddoor( g, 1, 0, xb1, ri( g, (int) yf2 + 5, (int) wy - 5 ), 9 );
    } else {
        adddoor( g, 1, 0, xb1, ri( g, (int) TW + 5, (int) h->sy1 - 5 ), 9 );
        adddoor( g, 1, 0, xa1, ri( g, (int) TW + 5, (int) yf1 - 5 ), 9 );
        adddoor( g, 1, 0, xa1, ri( g, (int) yf2 + 5, (int) wy - 5 ), 9 );
    }
    // the windows (not for the first room of a floor, the hall)
    for ( int c = 0; c <= 1; ++c ) {
        for ( int i = 0; i < h->nrm[c]; ++i ) {
            if ( i > 0 ) { roomwin( g, c, i ); }
        }
    }
    // type 2: a single storey annex (the garage) at the east gable, with a door from the east room at the front
    if ( ht == 2 ) {
        h->ai = ri( g, 45, 55 ); h->ay = ri( g, 50, 65 );
        addroom( g, 0, h->lx, TW, h->lx + h->ai, h->ay, 10 );
        int j = 0;
        for ( int i = 0; i < h->nwin; ++i ) {
            if ( !( h->win[i].floor == 0 && h->win[i].side == 3 && h->win[i].pos - h->win[i].w / 2 < h->ay + TW ) ) {
                h->win[j++] = h->win[i];
            }
        }
        h->nwin = j;
        addwin( g, 0, 3, ( TW + yf1 ) / 2, 9, 0, 21, 3 );
        addwin( g, 0, 4, h->lx + h->ai / 2, 24, 0, 22, 4 );
        addwin( g, 0, 5, h->ay / 2 + 2, 10, 10, 20, 0 );
    }
    // type 5: a bay window (two storeys) in the front of the west front room and a flat roofed extension at the back, at the widest back room that is not the WC
    if ( ht == 5 ) {
        h->bc = h->lx / 4; h->bw = 16;
        for ( int i = 0; i < h->nrm[0]; ++i ) {
            if ( h->rm[0][i].x1 == TW && h->rm[0][i].y1 == TW ) {
                h->bc = ( h->rm[0][i].x1 + h->rm[0][i].x2 ) / 2;
                h->bw = fmin( 18.0, h->rm[0][i].x2 - h->rm[0][i].x1 - 8 );
            }
        }
        h->bx1 = h->bc - h->bw / 2; h->bx2 = h->bc + h->bw / 2;
        int j = 0;
        for ( int i = 0; i < h->nwin; ++i ) {
            if ( !( h->win[i].side == 0 && h->win[i].pos + h->win[i].w / 2 > h->bx1 - 1 && h->win[i].pos - h->win[i].w / 2 < h->bx2 + 1 ) ) {
                h->win[j++] = h->win[i];
            }
        }
        h->nwin = j;
        addwin( g, 0, 0, h->bc, h->bw, 0, 21, 5 ); addwin( g, 1, 0, h->bc, h->bw, 0, 21, 5 );
        double exd = 0, exc = h->lx / 2;
        for ( int i = 0; i < h->nrm[0]; ++i ) {
            const hroom_t* r = &h->rm[0][i];
            if ( r->y2 == ye && r->type != 2 && r->x2 - r->x1 > exd ) { exd = r->x2 - r->x1; exc = ( r->x1 + r->x2 ) / 2; }
        }
        h->exw = ri( g, 34, 46 ); h->exy = ri( g, 28, 38 );
        h->exx1 = exc - h->exw / 2; h->exx2 = h->exx1 + h->exw;
        if ( h->exx1 < TW + 4 ) { h->exx1 = TW + 4; h->exx2 = h->exx1 + h->exw; }
        if ( h->exx2 > h->lx - TW - 4 ) { h->exx2 = h->lx - TW - 4; h->exx1 = h->exx2 - h->exw; }
        if ( exc < h->exx1 + 6 ) { exc = h->exx1 + 6; }
        if ( exc > h->exx2 - 6 ) { exc = h->exx2 - 6; }
        addroom( g, 0, h->exx1, h->dy, h->exx2, h->dy + h->exy, 11 );
        j = 0;
        for ( int i = 0; i < h->nwin; ++i ) {
            if ( !( h->win[i].floor == 0 && h->win[i].side == 1 && h->win[i].pos + h->win[i].w / 2 > h->exx1 - 4 && h->win[i].pos - h->win[i].w / 2 < h->exx2 + 4 ) ) {
                h->win[j++] = h->win[i];
            }
        }
        h->nwin = j;
        addwin( g, 0, 1, exc, 9, 0, 21, 3 );
        addwin( g, 0, 9, ( h->exx1 + h->exx2 ) / 2, 20, 0, 22, 1 );
        addwin( g, 0, 7, h->dy + h->exy / 2, 12, 9, 21, 0 ); addwin( g, 0, 8, h->dy + h->exy / 2, 12, 9, 21, 0 );
    }
    // the roof: the eaves, the ridge 8.5 .. 10 m high with a pitch of 27 .. 43 degrees
    h->kn = ri( g, 0, 6 ); h->ez = h->flz[1] + 28 + h->kn;
    double zlo = fmax( 85.0, floor( h->ez + 0.52 * h->dy / 2 ) ), zhi = fmin( 100.0, floor( h->ez + 0.95 * h->dy / 2 ) );
    if ( zhi < zlo ) { zhi = zlo; }
    h->zr = ri( g, (int) zlo, (int) zhi );
    h->chx = ri( g, (int) floor( h->lx * 0.25 ), (int) floor( h->lx * 0.65 ) );
    h->plc = 8 + ri( g, 0, 5 ); h->rfc = 26 + ri( g, 0, 2 ); h->att = ri( g, 0, 1 );
    // the doors in the outer walls (the front door, the doors to the garage and the extension) get a clear zone inside, like the inner doors: since 2026-11-28 (owner: some
    // prototypes could not be entered, the front door was blocked by furniture); the BASIC generator tools/house3d.bas does not have it
    for ( int i = 0; i < h->nwin; ++i ) {
        const hwin_t* w = &h->win[i];
        if ( !g->walk || w->floor != 0 || ( w->kind != 2 && w->kind != 3 ) || h->ncl[0] >= HOUSE_MAXCLEAR ) { continue; }
        double* q = h->cl[0][h->ncl[0]];
        double a = w->pos - w->w / 2 - 1.5, b = w->pos + w->w / 2 + 1.5;
        if ( w->side == 0 ) { q[0] = a; q[1] = TW; q[2] = b; q[3] = TW + 12; h->ncl[0]++; }
        if ( w->side == 1 ) { q[0] = a; q[1] = h->dy - TW - 12; q[2] = b; q[3] = h->dy + 12; h->ncl[0]++; }
        if ( w->side == 3 ) { q[0] = h->lx - TW - 12; q[1] = a; q[2] = h->lx + 12; q[3] = b; h->ncl[0]++; }
    }
    // the furniture
    for ( int c = 0; c <= 1; ++c ) {
        for ( int i = 0; i < h->nrm[c]; ++i ) {
            fitroom( g, c, i );
        }
    }
    // the cellar (the game's houses): under the hall a corridor with the stairs down (under the stairs up), under the four side rooms four cellar rooms, the back ones with a door to
    // the corridor, the front ones with a wide opening to the back ones; its own random numbers, so the rest of a house stays what it was
    if ( big ) {
        gen_t cg;
        memset( &cg, 0, sizeof(cg) );
        cg.h = h; cg.sd = seed + 7777; cg.walk = true;
        h->flz[2] = h->flz[0] - HOUSE_CELLAR;
        addroom( &cg, 2, xa2, TW, xb1, ye, 12 );
        addroom( &cg, 2, TW, TW, xa1, yf1, 13 ); addroom( &cg, 2, TW, yf2, xa1, ye, 13 );
        addroom( &cg, 2, xb2, TW, xe, yf1, 13 ); addroom( &cg, 2, xb2, yf2, xe, ye, 13 );
        adddoor( &cg, 2, 0, xa1, ri( &cg, (int) wy + 7, (int) ye - 7 ), 9 );
        adddoor( &cg, 2, 0, xb1, ri( &cg, (int) wy + 7, (int) ye - 7 ), 9 );
        adddoor( &cg, 2, 1, ( TW + xa1 ) / 2, yf1, 16 );
        adddoor( &cg, 2, 1, ( xb2 + xe ) / 2, yf1, 16 );
    }
    if ( g->walk ) { house_clearwalk( h ); }
}

// -- can one walk through the house? ---------------------------------------------------------------------------------------------------------------------------
// A walking test on a grid of 1 dm: the front door to every room of both floors (the upper floor over the stairs). The walker has a radius of RAD dm: the rooms shrink by
// it, the furniture grows by it, and a door is as wide as its opening minus twice RAD. Doors: the inner doors (hdoor_t), the front door and the doors (kind 3) between the
// house and its garage / extension.
#define WALK_RAD    2.6                 // John's body radius in a house: 8 units (2.56 dm), see HOUSEBODY in demos/1987.bas
#define WALK_MAXX   260
#define WALK_MAXY   220

// sets the cells whose centre lies in [x1, x2] x [y1, y2] to v
static void walk_rect( unsigned char* g, int nx, int ny, double x1, double y1, double x2, double y2, unsigned char v ) {
    int ix1 = (int) ceil( x1 - 0.5 ), ix2 = (int) floor( x2 - 0.5 ), iy1 = (int) ceil( y1 - 0.5 ), iy2 = (int) floor( y2 - 0.5 );
    if ( ix1 < 0 ) { ix1 = 0; }
    if ( iy1 < 0 ) { iy1 = 0; }
    if ( ix2 >= nx ) { ix2 = nx - 1; }
    if ( iy2 >= ny ) { iy2 = ny - 1; }
    for ( int y = iy1; y <= iy2; ++y ) { memset( g + y * nx + ix1, v, ix2 >= ix1 ? (size_t)( ix2 - ix1 + 1 ) : 0 ); }
}

// the grid of floor f: 1 = a walker's centre can be there
static void walk_grid( const house_t* h, int f, unsigned char* g, int nx, int ny ) {
    memset( g, 0, (size_t) nx * (size_t) ny );
    for ( int i = 0; i < h->nrm[f]; ++i ) {
        const hroom_t* r = &h->rm[f][i];
        walk_rect( g, nx, ny, r->x1 + WALK_RAD, r->y1 + WALK_RAD, r->x2 - WALK_RAD, r->y2 - WALK_RAD, 1 );
    }
    for ( int i = 0; i < h->ndor[f]; ++i ) {
        const hdoor_t* d = &h->dor[f][i];
        double hw = d->w / 2 - WALK_RAD, t = 1.0 + WALK_RAD;
        if ( d->axis == 0 ) { walk_rect( g, nx, ny, d->x - t, d->y - hw, d->x + 1 + t, d->y + hw, 1 ); }
        else                { walk_rect( g, nx, ny, d->x - hw, d->y - t, d->x + hw, d->y + 1 + t, 1 ); }
    }
    if ( f == 0 ) {
        for ( int i = 0; i < h->nwin; ++i ) {
            const hwin_t* w = &h->win[i];
            if ( w->floor != 0 || ( w->kind != 2 && w->kind != 3 ) ) { continue; }
            double hw = w->w / 2 - WALK_RAD;
            if ( w->side == 0 ) { walk_rect( g, nx, ny, w->pos - hw, -2, w->pos + hw, HOUSE_TW + WALK_RAD, 1 ); }
            if ( w->side == 1 ) { walk_rect( g, nx, ny, w->pos - hw, h->dy - HOUSE_TW - WALK_RAD, w->pos + hw, h->dy + WALK_RAD, 1 ); }
            if ( w->side == 3 ) { walk_rect( g, nx, ny, h->lx - HOUSE_TW - WALK_RAD, w->pos - hw, h->lx + WALK_RAD, w->pos + hw, 1 ); }
        }
    }
    if ( f == 2 ) {                                                 // the stairs down fill their rectangle; the foot (y < sy1) and the walls beside are the only way
        walk_rect( g, nx, ny, h->sx1 - WALK_RAD + 1e-6, h->sy1, h->sx2 + WALK_RAD - 1e-6, h->sy2 + WALK_RAD - 1e-6, 0 );
    }
    for ( int i = 0; i < h->nfu[f]; ++i ) {                         // (the open interval: a cell exactly WALK_RAD away is free)
        const hfurn_t* u = &h->fu[f][i];
        walk_rect( g, nx, ny, u->x1 - WALK_RAD + 1e-6, u->y1 - WALK_RAD + 1e-6, u->x2 + WALK_RAD - 1e-6, u->y2 + WALK_RAD - 1e-6, 0 );
    }
}

// floods the grid g (1 open, 2 reached) from the cell (sx, sy)
static void walk_flood( unsigned char* g, int sx, int sy, int nx, int ny, int* st ) {
    int sp = 0;
    if ( sx >= 0 && sy >= 0 && sx < nx && sy < ny && g[sy * nx + sx] == 1 ) { g[sy * nx + sx] = 2; st[sp++] = sy * nx + sx; }
    while ( sp > 0 ) {
        int c = st[--sp], x = c % nx, y = c / nx;
        static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
        for ( int k = 0; k < 4; ++k ) {
            int ax = x + dx[k], ay = y + dy[k];
            if ( ax < 0 || ay < 0 || ax >= nx || ay >= ny || g[ay * nx + ax] != 1 ) { continue; }
            g[ay * nx + ax] = 2; st[sp++] = ay * nx + ax;
        }
    }
}

// the number of rooms (both floors) one cannot walk into from the front door, or -1 when out of memory; the stairs lead from the ground floor to the upper floor

int house_unreachable( const house_t* h ) {
    int nx = (int) ceil( h->lx + h->ai + 6 ), ny = (int) ceil( h->dy + h->exy + 6 );
    if ( nx > WALK_MAXX ) { nx = WALK_MAXX; }
    if ( ny > WALK_MAXY ) { ny = WALK_MAXY; }
    size_t n = (size_t) nx * (size_t) ny;
    unsigned char* m0 = (unsigned char*) malloc( n * 3 );
    int* st = (int*) malloc( sizeof(int) * n );
    if ( m0 == 0 || st == 0 ) { free( m0 ); free( st ); return -1; }
    unsigned char* m1 = m0 + n;
    unsigned char* m2 = m0 + 2 * n;
    int bad = 0;
    double fx = -1, fy = HOUSE_TW + 2;                              // the front door: the cell just inside it
    for ( int i = 0; i < h->nwin; ++i ) { if ( h->win[i].floor == 0 && h->win[i].kind == 2 ) { fx = h->win[i].pos; } }
    walk_grid( h, 0, m0, nx, ny );
    walk_grid( h, 1, m1, nx, ny );
    walk_grid( h, 2, m2, nx, ny );
    if ( fx < 0 ) { bad = h->nrm[0] + h->nrm[1] + h->nrm[2]; }
    else {
        walk_flood( m0, (int) floor( fx ), (int) floor( fy ), nx, ny, st );
        // up the stairs: the cell at the top of the stairs (the hall of the upper floor, next to the stairwell)
        int ux = (int) floor( ( h->sx1 + h->sx2 ) / 2 ), uy = (int) floor( h->sy1 + 2 ), ly = h->wy - h->sy2 > 4 ? (int) floor( h->sy2 + 3 ) : uy;     // the foot of the stairs, the landing at the top
        if ( ux >= 0 && uy >= 0 && ux < nx && uy < ny && ly < ny && m0[uy * nx + ux] == 2 ) { walk_flood( m1, ux, ly, nx, ny, st ); }
        // down the cellar stairs: from the strip at the top (ground floor, next to the landing) to the foot, in the cellar
        if ( h->nrm[2] > 0 ) {
            int dx = (int) floor( ( h->sx1 + h->sx2 ) / 2 ), dy = (int) floor( h->sy2 + 3 ), fy = (int) floor( h->sy1 - 3 );
            if ( dx >= 0 && dy >= 0 && fy >= 0 && dx < nx && dy < ny && m0[dy * nx + dx] == 2 ) { walk_flood( m2, dx, fy, nx, ny, st ); }
        }
        for ( int f = 0; f <= 2; ++f ) {
            const unsigned char* m = f == 0 ? m0 : f == 1 ? m1 : m2;
            for ( int i = 0; i < h->nrm[f]; ++i ) {
                const hroom_t* r = &h->rm[f][i];
                bool got = false;
                for ( int y = (int) floor( r->y1 ); y < (int) ceil( r->y2 ) && y < ny && !got; ++y ) {
                    for ( int x = (int) floor( r->x1 ); x < (int) ceil( r->x2 ) && x < nx; ++x ) { if ( m[y * nx + x] == 2 ) { got = true; break; } }
                }
                if ( !got ) { ++bad; }
            }
        }
    }
    free( m0 ); free( st );
    return bad;
}

// Furniture that cuts a room off (a table and its chairs across a room whose door is on the far side, ...) goes: one piece at a time, the one whose removal leaves the fewest
// rooms cut off, the smaller one of equal ones; no random numbers are used, so a house stays the same house.
static void house_clearwalk( house_t* h ) {
    for ( int iter = 0; iter < 12; ++iter ) {
        int u = house_unreachable( h );
        if ( u <= 0 ) { return; }
        int bf = -1, bi = -1, bu = 1 << 30;
        double ba = 0;
        for ( int f = 0; f <= 1; ++f ) {
            for ( int i = 0; i < h->nfu[f]; ++i ) {
                hfurn_t sv = h->fu[f][i];
                memmove( &h->fu[f][i], &h->fu[f][i + 1], sizeof(hfurn_t) * (size_t)( h->nfu[f] - i - 1 ) );
                --h->nfu[f];
                int u2 = house_unreachable( h );
                memmove( &h->fu[f][i + 1], &h->fu[f][i], sizeof(hfurn_t) * (size_t)( h->nfu[f] - i ) );
                h->fu[f][i] = sv;
                ++h->nfu[f];
                double a = ( sv.x2 - sv.x1 ) * ( sv.y2 - sv.y1 );
                if ( u2 < bu || ( u2 == bu && a < ba ) ) { bu = u2; bf = f; bi = i; ba = a; }
            }
        }
        if ( bf < 0 ) { return; }
        memmove( &h->fu[bf][bi], &h->fu[bf][bi + 1], sizeof(hfurn_t) * (size_t)( h->nfu[bf] - bi - 1 ) );
        --h->nfu[bf];
    }
}

// -- the outside as a mesh ------------------------------------------------------------------------------------------------------------------------------------
// The same model as the BASIC builders show from the outside (the outer walls in columns of 10 dm that burn and fall by the hash, windows and doors as flat quads in front of the
// walls, the roof in cells, the gables, the chimney, the annex, the dormer, the porch, the bay window, the extension, the hole of the beam), no interior. Every piece has its own
// threshold from the hash (HR of the BASIC builder: HASH(seed * 7919 + 5, a, b)), so a piece that is gone at a stage is gone at the next.

#define UNIT 3.125

typedef struct {
    hmesh_t*       m;
    const house_t* h;
    double         d;                   // the damage 0 .. 1
    int            stage, level;
    bool           ok;
    bool           glasshole;           // wface: the frame picture (HM_GLASS) is put over a hole, so no dark glass behind it (HM_GLASSB)
} mb_t;

static double hr( const mb_t* b, int64_t a, int64_t c ) {
    return nz_hash( b->h->seed * 7919 + 5, a, c, 0 );
}

static int mv( mb_t* b, double x, double y, double z, double u, double v ) {
    hmesh_t* m = b->m;
    if ( m->nv >= m->capv ) {
        int nc = m->capv == 0 ? 512 : m->capv * 2;
        hvert_t* nv = (hvert_t*) realloc( m->v, sizeof(hvert_t) * (size_t) nc );
        if ( nv == 0 ) { b->ok = false; return 0; }
        m->v = nv; m->capv = nc;
    }
    hvert_t* p = &m->v[m->nv];
    p->x = x * UNIT; p->y = y * UNIT; p->z = z * UNIT; p->u = u; p->v = v;
    return m->nv++;
}

static void mt( mb_t* b, int v0, int v1, int v2, int mat ) {
    hmesh_t* m = b->m;
    if ( !b->ok ) { return; }
    if ( m->nt >= m->capt ) {
        int nc = m->capt == 0 ? 1024 : m->capt * 2;
        htri_t* nt = (htri_t*) realloc( m->t, sizeof(htri_t) * (size_t) nc );
        if ( nt == 0 ) { b->ok = false; return; }
        m->t = nt; m->capt = nc;
    }
    m->t[m->nt].a = v0; m->t[m->nt].b = v1; m->t[m->nt].c = v2; m->t[m->nt].mat = mat;
    ++m->nt;
}

// a quad from 4 points (dm), turned so that it faces the direction (ox, oy, oz)
static void quadu( mb_t* b, const double p[4][3], const double uv[4][2], double ox, double oy, double oz, int mat ) {
    double e1[3] = { p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2] }, e2[3] = { p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2] };
    double nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
    bool flip = nx * ox + ny * oy + nz * oz < 0;
    int v[4];
    for ( int k = 0; k < 4; ++k ) {
        int s = flip ? ( 4 - k ) & 3 : k;
        v[k] = mv( b, p[s][0], p[s][1], p[s][2], uv != 0 ? uv[s][0] : -1.0, uv != 0 ? uv[s][1] : -1.0 );
    }
    mt( b, v[0], v[1], v[2], mat ); mt( b, v[0], v[2], v[3], mat );
}

static void quad( mb_t* b, const double p[4][3], double ox, double oy, double oz, int mat ) {
    quadu( b, p, 0, ox, oy, oz, mat );
}

static void tri3( mb_t* b, const double p[3][3], double ox, double oy, double oz, int mat ) {
    double e1[3] = { p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2] }, e2[3] = { p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2] };
    double nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
    bool flip = nx * ox + ny * oy + nz * oz < 0;
    int v[3];
    for ( int k = 0; k < 3; ++k ) {
        int s = flip ? ( 3 - k ) % 3 : k;
        v[k] = mv( b, p[s][0], p[s][1], p[s][2], -1.0, -1.0 );
    }
    mt( b, v[0], v[1], v[2], mat );
}

static const double sdx[4] = { 0, 0, -1, 1 }, sdy[4] = { -1, 1, 0, 0 };         // the outward direction of the sides 0 south, 1 north, 2 west, 3 east
static void hface( mb_t* b, double x1, double y1, double x2, double y2, double z, int mat, bool up );

// a vertical rectangle on a wall: the side, the plane's coordinate, the range along the wall, the heights, pushed off the wall by off (dm)
static void wface( mb_t* b, int side, double plane, double a1, double a2, double z1, double z2, int mat, double off ) {
    if ( ( mat == HM_GLASS || mat == HM_FRAME ) && b->stage >= 3 ) { return; }    // the windows are gone from stage 3 on
    double pl = plane + off * ( side == 0 || side == 2 ? -1.0 : 1.0 ), p[4][3];
    for ( int k = 0; k < 4; ++k ) {
        double a = k == 0 || k == 3 ? a1 : a2, z = k < 2 ? z1 : z2;
        if ( side < 2 ) { p[k][0] = a; p[k][1] = pl; } else { p[k][0] = pl; p[k][1] = a; }
        p[k][2] = z;
    }
    if ( mat == HM_GLASS || mat == HM_FRAME || mat == HM_DOOR || mat == HM_GARAGE ) {   // the whole picture on the rectangle (u across as seen from outside, v from the top)
        bool rev = side == 1 || side == 2;
        double u0 = rev ? 1.0 : 0.0, u1 = rev ? 0.0 : 1.0;
        double uv[4][2] = { { u0, 1.0 }, { u1, 1.0 }, { u1, 0.0 }, { u0, 0.0 } };
        quadu( b, p, uv, sdx[side], sdy[side], 0, mat );
        if ( mat == HM_GLASS && !b->glasshole ) {                              // (the panes of the frame picture are see-through: dark glass a little behind it where there is no hole)
            wface( b, side, plane, a1, a2, z1, z2, HM_GLASSB, off - ( off < 0 ? -0.1 : 0.1 ) );
        }
        return;
    }
    quad( b, p, sdx[side], sdy[side], 0, mat );
}

// the garage door of a type 2 house (kind 4), 0 when there is none
static const hwin_t* garage_door( const house_t* h ) {
    for ( int i = 0; i < h->nwin; ++i ) { if ( h->win[i].kind == 4 && h->win[i].floor == 0 ) { return &h->win[i]; } }
    return 0;
}

// -- windows one can look through (owner, 2026-12-03) -------------------------------------------------------------------------------------------------------------------
// a window that is a hole through the walls in the middle level (and in the room layers inside): windows and terrace doors on the four walls of the main house (the east wall's since
// 2026-12-03, owner: before they were painted inside only and not there outside) and on the outer walls of the garage and the extension, and (owner, 2026-12-03: "the large glass windows")
// the bay window, whose hole in the main wall opens the room to an alcove with a glass front (bay_window); not: a north window inside the extension of type 5 (not there)
static bool win_hole( const house_t* h, const hwin_t* w ) {
    if ( w->kind == 5 ) { return w->side == 0; }
    if ( ( w->kind != 0 && w->kind != 1 ) || w->side == 4 || w->side == 6 ) { return false; }
    if ( w->side == 1 && h->type == 5 && w->pos + w->w / 2 > h->exx1 - 4 && w->pos - w->w / 2 < h->exx2 + 4 ) { return false; }
    if ( w->side == 2 && fabs( w->pos - h->dy / 2 ) < 4 + w->w / 2 ) { return false; }          // (behind the chimney: painted inside only)
    return true;
}

typedef struct { double c1, c2, z1, z2; } hrect_t;

// the parts of the rectangle a1 .. a2 x z1 .. z2 that none of the holes covers, as rectangles (strips across a; neighbours of the same height joined); the count
static int rect_cut( double a1, double a2, double z1, double z2, const hrect_t* hl, int nh, hrect_t* out, int max ) {
    double xs[2 + 2 * 24];
    int nx = 0, n = 0;
    xs[nx++] = a1; xs[nx++] = a2;
    for ( int i = 0; i < nh && i < 24; ++i ) {
        if ( hl[i].c2 <= a1 || hl[i].c1 >= a2 || hl[i].z2 <= z1 || hl[i].z1 >= z2 ) { continue; }
        xs[nx++] = fmax( hl[i].c1, a1 ); xs[nx++] = fmin( hl[i].c2, a2 );
    }
    for ( int i = 1; i < nx; ++i ) { for ( int j = i; j > 0 && xs[j] < xs[j - 1]; --j ) { double q = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = q; } }
    for ( int i = 0; i + 1 < nx; ++i ) {
        double x0 = xs[i], x1 = xs[i + 1], mid = 0.5 * ( x0 + x1 );
        if ( x1 - x0 < 1e-6 ) { continue; }
        hrect_t zs[24];
        int nz = 0;
        for ( int k = 0; k < nh && k < 24; ++k ) {
            if ( hl[k].c1 < mid && hl[k].c2 > mid && hl[k].z2 > z1 && hl[k].z1 < z2 ) { zs[nz++] = hl[k]; }
        }
        for ( int p = 1; p < nz; ++p ) { for ( int q = p; q > 0 && zs[q].z1 < zs[q - 1].z1; --q ) { hrect_t r = zs[q]; zs[q] = zs[q - 1]; zs[q - 1] = r; } }
        double cur = z1;
        for ( int k = 0; k <= nz; ++k ) {
            double top = k < nz ? fmin( zs[k].z1, z2 ) : z2;
            if ( top > cur + 1e-6 ) {
                bool joined = false;
                for ( int q = 0; q < n; ++q ) {
                    if ( fabs( out[q].c2 - x0 ) < 1e-6 && fabs( out[q].z1 - cur ) < 1e-6 && fabs( out[q].z2 - top ) < 1e-6 ) { out[q].c2 = x1; joined = true; break; }
                }
                if ( !joined && n < max ) { out[n].c1 = x0; out[n].c2 = x1; out[n].z1 = cur; out[n].z2 = top; ++n; }
            }
            if ( k < nz ) { cur = fmax( cur, zs[k].z2 ); }
        }
    }
    return n;
}

// the holes in the outer wall ds of the main house (0 south .. 3 east): the doorway to an annex (sides 1 and 3, both levels) and, in the middle level, the windows one looks through
static int wall_holes( const mb_t* b, int ds, hrect_t* hl, int max ) {
    const house_t* h = b->h;
    int n = 0;
    for ( int i = 0; i < h->nwin && n < max; ++i ) {
        const hwin_t* w = &h->win[i];
        bool door = w->floor == 0 && w->kind == 3 && w->side == ds && ( ds == 1 || ds == 3 );
        if ( !door && !( b->level > 0 && w->side == ds && win_hole( h, w ) ) ) { continue; }
        hl[n].c1 = w->pos - w->w / 2; hl[n].c2 = w->pos + w->w / 2; hl[n].z1 = h->flz[w->floor] + w->sill; hl[n].z2 = h->flz[w->floor] + w->head;
        ++n;
    }
    return n;
}

// the sides of a window's hole through the wall (side, outer plane), from the outer face to the room layers (HOUSE_TW deep): the sill, the lintel and the two jambs
static void reveal( mb_t* b, int side, double plane, double c1, double c2, double zl, double zh, int mat ) {
    double in = side == 0 || side == 2 ? HOUSE_TW : -HOUSE_TW, p0 = plane, p1 = plane + in;
    if ( side < 2 ) {
        hface( b, c1, fmin( p0, p1 ), c2, fmax( p0, p1 ), zl, mat, true );
        hface( b, c1, fmin( p0, p1 ), c2, fmax( p0, p1 ), zh, mat, false );
        double j1[4][3] = { { c1, p0, zl }, { c1, p1, zl }, { c1, p1, zh }, { c1, p0, zh } }, j2[4][3] = { { c2, p0, zl }, { c2, p1, zl }, { c2, p1, zh }, { c2, p0, zh } };
        quad( b, j1, 1, 0, 0, mat ); quad( b, j2, -1, 0, 0, mat );
    } else {
        hface( b, fmin( p0, p1 ), c1, fmax( p0, p1 ), c2, zl, mat, true );
        hface( b, fmin( p0, p1 ), c1, fmax( p0, p1 ), c2, zh, mat, false );
        double j1[4][3] = { { p0, c1, zl }, { p1, c1, zl }, { p1, c1, zh }, { p0, c1, zh } }, j2[4][3] = { { p0, c2, zl }, { p1, c2, zl }, { p1, c2, zh }, { p0, c2, zh } };
        quad( b, j1, 0, 1, 0, mat ); quad( b, j2, 0, -1, 0, mat );
    }
}

// a horizontal rectangle at height z facing up (up = true) or down
static void hface( mb_t* b, double x1, double y1, double x2, double y2, double z, int mat, bool up ) {
    double p[4][3] = { { x1, y1, z }, { x2, y1, z }, { x2, y2, z }, { x1, y2, z } };
    quad( b, p, 0, 0, up ? 1.0 : -1.0, mat );
}

// a box without its bottom (the walls of the small parts): the sides facing outward and the top
static void hbox( mb_t* b, double x1, double y1, double z1, double x2, double y2, double z2, int mat, bool top ) {
    wface( b, 0, y1, x1, x2, z1, z2, mat, 0 ); wface( b, 1, y2, x1, x2, z1, z2, mat, 0 );
    wface( b, 2, x1, y1, y2, z1, z2, mat, 0 ); wface( b, 3, x2, y1, y2, z1, z2, mat, 0 );
    if ( top ) { hface( b, x1, y1, x2, y2, z2, mat, true ); }
}

// -- the walls: columns of 10 dm; the top and the picture of every column from the hash; neighbours of one picture and height become one run
typedef struct { double top; int mat; } col_t;

static void column( const mb_t* b, int pw, int k, double full, double fl1, col_t* c ) {
    double d = b->d, rr = hr( b, pw * 64 + k, 3 ), rr2 = hr( b, pw * 64 + k, 4 ), rr3 = hr( b, pw * 64 + k, 5 ), zt = full;
    if ( d > 0.6 ) {
        double kp = ( 0.97 - d ) * 2.6;
        if ( kp < 0 ) { kp = 0; }
        double fr = kp * ( 0.4 + 0.6 * rr );
        if ( fr > 1 ) { fr = 1; }
        zt = fl1 + ( full - fl1 ) * fr;
    }
    if ( d > 0.9 ) { zt = fmin( zt, fl1 * ( 0.74 + 0.26 * rr ) ); }
    if ( zt > full ) { zt = full; }
    if ( zt < full ) { zt = floor( zt / 6.0 ) * 6.0; }
    c->top = zt;
    c->mat = HM_PLASTER;
    if ( rr2 < d * 1.0 ) { c->mat = HM_CHAR; } else if ( rr3 < d * 0.6 ) { c->mat = HM_BRICK; }
}

// a wall face with the hole of the door to the garage or the extension (owner, 2026-11-29: the annex showed a wall when its door was open): the outer wall of the main house is the wall of the
// annex inside, so the doorway is cut out of it (sides 1 and 3 only, the door's own picture and the closed door are the game's; the hole is hidden by the annex from outside)
// (owner, 2026-12-03: and the windows one looks through, in the middle level: wall_holes)
static void wfacecut( mb_t* b, int ds, int side, double plane, double a1, double a2, double z1, double z2, int mat, double off ) {
    hrect_t hl[24], rc[96];
    int nh = wall_holes( b, ds, hl, 24 ), n = rect_cut( a1, a2, z1, z2, hl, nh, rc, 96 );
    for ( int i = 0; i < n; ++i ) { wface( b, side, plane, rc[i].c1, rc[i].c2, rc[i].z1, rc[i].z2, mat, off ); }
}

// one outer wall (side 0 .. 3) of a box from lo to hi along the wall, to the height full, seen from outside; pw numbers the wall for the hash; the thickness 3.5 dm
static void wall_run( mb_t* b, int side, double plane, double lo, double hi, double full, double fl1, int pw ) {
    double d = b->d;
    int nc = (int) floor( ( hi - lo - 0.001 ) / 10.0 ) + 1;
    if ( nc > 40 ) { nc = 40; }
    col_t c[40];
    int single = d < 0.01 ? 1 : 0;
    for ( int k = 0; k < nc; ++k ) { column( b, pw, k, full, fl1, &c[k] ); }
    if ( single ) {
        c[0].top = full; c[0].mat = HM_PLASTER; nc = 1;
    }
    int k = 0;
    while ( k < nc ) {
        if ( c[k].top <= 3.0 ) { ++k; continue; }
        int j = k;
        while ( j + 1 < nc && c[j + 1].top == c[k].top && c[j + 1].mat == c[k].mat ) { ++j; }
        double a1 = single ? lo : lo + k * 10.0, a2 = single ? hi : fmin( hi, lo + ( j + 1 ) * 10.0 ), zt = c[k].top;
        int mat = c[k].mat;
        wfacecut( b, side, side, plane, a1, a2, -HOUSE_SKIRT, zt, mat, 0 );          // (down into the ground: the base z is the door front's highest point - 2, the site slopes by at most 60 units)
        if ( d > 0.3 ) {                                                       // seen from above and from inside once the roof is open
            double p[4][3];
            double t0 = plane, t1 = plane + ( side == 0 || side == 2 ? 3.5 : -3.5 );
            if ( side < 2 ) { double q[4][3] = { { a1, t0, zt }, { a2, t0, zt }, { a2, t1, zt }, { a1, t1, zt } }; memcpy( p, q, sizeof(p) ); }
            else            { double q[4][3] = { { t0, a1, zt }, { t0, a2, zt }, { t1, a2, zt }, { t1, a1, zt } }; memcpy( p, q, sizeof(p) ); }
            quad( b, p, 0, 0, 1, mat );
            wfacecut( b, side, side ^ 1, plane + ( side == 0 || side == 2 ? 3.5 : -3.5 ), a1, a2, 0, zt, mat, 0 );
        } else if ( b->level > 0 ) {                                           // the dim inside seen through the windows (owner, 2026-12-03); the room layers cover it when the rooms are built
            wfacecut( b, side, side ^ 1, plane + ( side == 0 || side == 2 ? 3.5 : -3.5 ), a1, a2, 0, zt, HM_SHELL, 0 );
        }
        // the ends: only where the neighbour is lower
        if ( k > 0 && c[k - 1].top < zt ) {
            double z0 = c[k - 1].top > 3.0 ? c[k - 1].top : 0;
            double t1 = plane + ( side == 0 || side == 2 ? 3.5 : -3.5 ), p[4][3];
            if ( side < 2 ) { double q[4][3] = { { a1, plane, z0 }, { a1, t1, z0 }, { a1, t1, zt }, { a1, plane, zt } }; memcpy( p, q, sizeof(p) ); }
            else            { double q[4][3] = { { plane, a1, z0 }, { t1, a1, z0 }, { t1, a1, zt }, { plane, a1, zt } }; memcpy( p, q, sizeof(p) ); }
            if ( side < 2 ) { quad( b, p, -1, 0, 0, mat ); } else { quad( b, p, 0, -1, 0, mat ); }
        }
        if ( j + 1 < nc && c[j + 1].top < zt ) {
            double z0 = c[j + 1].top > 3.0 ? c[j + 1].top : 0;
            double t1 = plane + ( side == 0 || side == 2 ? 3.5 : -3.5 ), p[4][3];
            if ( side < 2 ) { double q[4][3] = { { a2, plane, z0 }, { a2, t1, z0 }, { a2, t1, zt }, { a2, plane, zt } }; memcpy( p, q, sizeof(p) ); }
            else            { double q[4][3] = { { plane, a2, z0 }, { t1, a2, z0 }, { t1, a2, zt }, { plane, a2, zt } }; memcpy( p, q, sizeof(p) ); }
            if ( side < 2 ) { quad( b, p, 1, 0, 0, mat ); } else { quad( b, p, 0, 1, 0, mat ); }
        }
        k = j + 1;
    }
}

// the top of the column of the main house at the position pos on the side (for windows that must not hang in the air)
static double wall_top( const mb_t* b, int side, double pos ) {
    if ( b->d < 0.01 ) { return b->h->ez; }
    col_t c;
    int k = (int) floor( pos / 10.0 );
    column( b, 100 + side, k, b->h->ez, b->h->flz[1], &c );
    return c.top;
}

// the windows, doors and openings of the side planes as flat quads in front of the walls
static void openings( mb_t* b ) {
    const house_t* h = b->h;
    double d = b->d;
    for ( int i = 0; i < h->nwin; ++i ) {
        const hwin_t* w = &h->win[i];
        int ws, k = w->kind;
        double plane;
        switch ( w->side ) {
            case 0: ws = 0; plane = 0; break;
            case 1: ws = 1; plane = h->dy; break;
            case 2: ws = 2; plane = 0; break;
            case 3: ws = 3; plane = h->lx; break;                              // (the east wall: its windows since 2026-12-03; the door into the garage is inside it)
            case 4: ws = 0; plane = 0; break;
            case 5: ws = 3; plane = h->lx + h->ai + 4; break;
            case 6: ws = 1; plane = h->ay + 4; break;
            case 7: ws = 2; plane = h->exx1 - 4; break;
            case 8: ws = 3; plane = h->exx2 + 4; break;
            default: ws = 1; plane = h->dy + h->exy + 4; break;
        }
        if ( ( w->side == 1 || w->side == 3 ) && k == 3 ) { continue; }       // the doors into the extension and the garage: inside
        if ( w->side == 1 && h->type == 5 && w->pos + w->w / 2 > h->exx1 - 4 && w->pos - w->w / 2 < h->exx2 + 4 ) { continue; }
        double z1 = h->flz[w->floor] + w->sill, z2 = h->flz[w->floor] + w->head;
        if ( k == 5 ) {                                                         // the bay window has its own front (features); in the middle level the hole into it has a reveal
            if ( b->level > 0 && win_hole( h, w ) && ( w->floor == 0 || d <= 0.6 ) ) { reveal( b, 0, 0, w->pos - w->w / 2, w->pos + w->w / 2, z1, z2, HM_PLASTER ); }
            continue;
        }
        if ( w->side < 4 && wall_top( b, w->side, w->pos ) < z2 ) { continue; }
        if ( w->side >= 4 && d > 0.6 && z2 > 26 && w->floor > 0 ) { continue; }
        double r = hr( b, 600, i );
        bool whole = d < 0.3 + 0.5 * r && d < 0.7;
        double a1 = w->pos - w->w / 2, a2 = w->pos + w->w / 2;
        if ( b->level > 0 && win_hole( h, w ) ) {                             // a hole through the wall: the reveals, the pane in the hole, the frame picture in front (owner, 2026-12-03)
            reveal( b, ws, plane, a1, a2, z1, z2, HM_PLASTER );
            wface( b, ws, plane, a1, a2, z1, z2, whole && b->stage < 3 ? HM_PANE : HM_NONE, -1.5 );
            if ( whole ) { b->glasshole = true; wface( b, ws, plane, a1, a2, z1, z2, HM_GLASS, 0.3 ); b->glasshole = false; }
            continue;
        }
        if ( k == 4 && b->level > 0 ) {
            continue;                                                          // (the garage door in the middle level: a hole, the door is the game's)
        } else if ( k == 4 ) {
            wface( b, ws, plane, a1, a2, z1, z2, whole ? HM_GARAGE : HM_GLASS, 0.3 );
        } else if ( k == 2 || k == 3 ) {
            wface( b, ws, plane, a1, a2, z1, z2, whole ? HM_DOOR : HM_GLASS, 0.3 );
        } else if ( whole ) {
            wface( b, ws, plane, a1, a2, z1, z2, HM_GLASS, 0.3 );             // (the frame and the mullions are in the picture of the glass, no geometry)
        } else {
            wface( b, ws, plane, a1, a2, z1, z2, HM_CHAR, 0.3 );               // a dark opening
        }
    }
}

// the round hole of the beam (D >= 0.5) on a side wall at the height of the ground floor: a dark octagon with a glassy rim
static void beam_hole( mb_t* b ) {
    const house_t* h = b->h;
    if ( b->d < 0.5 ) { return; }
    int hs = (int) floor( hr( b, 9, 1 ) * 4 );
    if ( hs > 3 ) { hs = 3; }
    if ( h->type == 2 && hs == 3 ) { hs = 1; }
    if ( h->type == 4 && hs == 0 ) { hs = 1; }
    if ( h->type == 5 ) { hs = 2 + ( hs & 1 ); }
    double hc = hs < 2 ? h->lx * ( 0.3 + 0.4 * hr( b, 9, 2 ) ) : h->dy * ( 0.3 + 0.4 * hr( b, 9, 2 ) );
    double rad = 8 + 2 * hr( b, 9, 3 ), zc = h->flz[0] + 13, plane = hs == 0 ? 0 : hs == 1 ? h->dy : hs == 2 ? 0 : h->lx;
    if ( hs == 3 && h->type == 2 ) { return; }
    for ( int ring = 0; ring < 2; ++ring ) {
        if ( ring == 1 && b->level == 0 ) { break; }
        double r1 = ring == 0 ? 0.0 : rad, r2 = ring == 0 ? rad : rad + 1.4, off = ring == 0 ? 0.35 : 0.3;
        for ( int k = 0; k < 8; ++k ) {
            double a0 = k * 0.7853982, a1 = ( k + 1 ) * 0.7853982;
            double pa[4][3];
            for ( int q = 0; q < 4; ++q ) {
                double rr = q == 0 || q == 3 ? r1 : r2, an = q == 0 || q == 1 ? a0 : a1;
                if ( ring == 0 ) { rr = q == 0 || q == 3 ? 0.0 : rad; }
                double al = hs < 2 ? hc + rr * cos( an ) : hc + rr * cos( an ), zz = zc + rr * sin( an );
                double pl = plane + off * ( hs == 0 || hs == 2 ? -1.0 : 1.0 );
                if ( hs < 2 ) { pa[q][0] = al; pa[q][1] = pl; } else { pa[q][0] = pl; pa[q][1] = al; }
                pa[q][2] = zz;
            }
            if ( ring == 0 ) {
                double tr[3][3] = { { pa[0][0], pa[0][1], pa[0][2] }, { pa[1][0], pa[1][1], pa[1][2] }, { pa[2][0], pa[2][1], pa[2][2] } };
                tri3( b, tr, sdx[hs], sdy[hs], 0, HM_GLASS );
            } else {
                quad( b, pa, sdx[hs], sdy[hs], 0, HM_RIM );
            }
        }
    }
}

// -- the dormer one looks through (owner, 2026-12-03) ----------------------------------------------------------------------------------------------------------------------------------
// the dormer of type 4 on the south slope: its middle dx, width dw, front plane yf, the roof's height at the front zr0, its top zt and where its cheeks meet the roof yb
static void dormer_box( const mb_t* b, double* dx, double* dw, double* yf, double* zr0, double* zt, double* yb ) {
    const house_t* h = b->h;
    double sl = ( h->zr - h->ez ) / ( h->dy / 2 );
    *dx = h->lx * ( 0.4 + 0.2 * hr( b, 190, 1 ) ); *dw = 18; *yf = 9;
    *zr0 = h->ez + sl * *yf; *zt = fmin( *zr0 + 14, h->zr - 6 ); *yb = ( *zt - h->ez ) / sl;
}

// in the middle level the dormer's window is a hole: the roof under the dormer is cut away and the attic behind it is there (the boards under the roof, the brick gables, a floor of boards)
static bool dormer_open( const mb_t* b ) { return b->level > 0 && b->h->type == 4 && b->d <= 0.6; }

// a piece of the roof (type != 3) on the slope s (0 south, 1 north) over x1 .. x2 and y1 .. y2 (y counted from the eaves of the south slope, mirrored for the north one); without the
// dormer's hole; with the attic, the inside of the roof under it (from the walls' outer faces to the ridge, a little lower)
static void roof_piece( mb_t* b, int s, double x1, double x2, double y1, double y2, int mat ) {
    const house_t* h = b->h;
    double sl = ( h->zr - h->ez ) / ( h->dy / 2 );
    hrect_t hl[1], rc[8];
    int nh = 0;
    if ( s == 0 && dormer_open( b ) ) {
        double dx, dw, yf, zr0, zt, yb;
        dormer_box( b, &dx, &dw, &yf, &zr0, &zt, &yb );
        hl[0].c1 = dx - dw / 2; hl[0].c2 = dx + dw / 2; hl[0].z1 = yf; hl[0].z2 = yb; nh = 1;
    }
    int n = rect_cut( x1, x2, y1, y2, hl, nh, rc, 8 );
    for ( int i = 0; i < n; ++i ) {
        for ( int in = 0; in < ( dormer_open( b ) ? 2 : 1 ); ++in ) {
            double a1 = rc[i].c1, a2 = rc[i].c2, q1 = rc[i].z1, q2 = rc[i].z2, dz = 0;
            if ( in ) {                                                       // (the inside: clipped to the walls' outer faces, 0.4 dm under the roof)
                a1 = fmax( a1, 0.0 ); a2 = fmin( a2, h->lx ); q1 = fmax( q1, 0.0 ); q2 = fmin( q2, h->dy / 2 ); dz = -0.4;
                if ( a2 <= a1 + 0.001 || q2 <= q1 + 0.001 ) { continue; }
            }
            double z1 = h->ez + sl * q1 + dz, z2 = h->ez + sl * q2 + dz, w1 = s == 0 ? q1 : h->dy - q1, w2 = s == 0 ? q2 : h->dy - q2;
            double p[4][3] = { { a1, w1, z1 }, { a2, w1, z1 }, { a2, w2, z2 }, { a1, w2, z2 } };
            if ( in ) { quad( b, p, 0, s == 0 ? 1.0 : -1.0, -1, HM_WOOD ); } else { quad( b, p, 0, s == 0 ? -1.0 : 1.0, 1, mat ); }
        }
    }
}

// the attic behind the dormer: the gables' inner faces and a floor on the ceilings of the upper rooms
static void attic( mb_t* b ) {
    const house_t* h = b->h;
    if ( !dormer_open( b ) ) { return; }
    for ( int e = 0; e < 2; ++e ) {
        double x = e == 0 ? 3.5 : h->lx - 3.5;
        double t[3][3] = { { x, 0, h->ez - 0.4 }, { x, h->dy, h->ez - 0.4 }, { x, h->dy / 2, h->zr - 0.4 } };
        tri3( b, t, e == 0 ? 1 : -1, 0, 0, HM_BRICK );
    }
    hface( b, 3.5, 3.5, h->lx - 3.5, h->dy - 3.5, h->flz[1] + 28, HM_WOOD, true );
}

// the gable triangles and the roof
static void roof( mb_t* b ) {
    const house_t* h = b->h;
    double d = b->d, ov = 5, sl = ( h->zr - h->ez ) / ( h->dy / 2 );
    if ( h->type != 3 && d <= 0.6 ) {
        for ( int e = 0; e < 2; ++e ) {
            double x = e == 0 ? 0.0 : h->lx;
            int mat = hr( b, 300, 1 + e ) < d * 1.4 ? HM_CHAR : HM_PLASTER;
            double t[3][3] = { { x, 0, h->ez }, { x, h->dy, h->ez }, { x, h->dy / 2, h->zr } };
            tri3( b, t, e == 0 ? -1 : 1, 0, 0, mat );
        }
    }
    if ( d >= 0.7 ) { return; }
    double cw = b->level > 0 ? 10.0 : 30.0;
    int rows = b->level > 0 ? 4 : 2;
    if ( h->type != 3 ) {
        int nx = (int) floor( ( h->lx + 6 ) / cw ) + 1;
        double wx = ( h->lx + 6 ) / nx;
        for ( int s = 0; s < 2; ++s ) {
            for ( int i = 0; i < nx; ++i ) {
                for ( int j = 0; j < rows; ++j ) {
                    int ix = s * 1000 + i * 10 + j;
                    if ( !( d < 0.3 + 0.5 * hr( b, 500, ix ) ) ) { continue; }
                    double x1 = -3 + i * wx, x2 = x1 + wx, t1 = (double) j / rows, t2 = (double) ( j + 1 ) / rows;
                    double y1 = -ov + ( h->dy / 2 + ov ) * t1, y2 = -ov + ( h->dy / 2 + ov ) * t2;
                    roof_piece( b, s, x1, x2, y1, y2, hr( b, 501, ix ) < d * 1.5 ? HM_CHAR : HM_ROOF );
                }
            }
        }
    } else {
        // the hip roof: z = eaves + slope * the distance to the nearest wall, the grid of 30 / 10 dm, the creases along the diagonals
        double xs[40], ys[40];
        int nx = 0, ny = 0;
        double step = b->level > 0 ? 10.0 : 30.0;
        xs[nx++] = -ov; xs[nx++] = 0;
        for ( double k = step; k < h->dy / 2 - 1; k += step ) { xs[nx++] = k; }
        xs[nx++] = h->dy / 2;
        int n = (int) floor( ( h->lx - h->dy ) / 12.0 ) + 1;
        for ( int i = 1; i < n; ++i ) { xs[nx++] = h->dy / 2 + ( h->lx - h->dy ) * i / n; }
        xs[nx++] = h->lx - h->dy / 2;
        double kk = step;
        while ( kk < h->dy / 2 - 1 ) { kk += step; }
        kk -= step;
        for ( ; kk >= step - 1e-9; kk -= step ) { xs[nx++] = h->lx - kk; }
        xs[nx++] = h->lx; xs[nx++] = h->lx + ov;
        ys[ny++] = -ov; ys[ny++] = 0;
        for ( double k = step; k < h->dy / 2 - 1; k += step ) { ys[ny++] = k; }
        ys[ny++] = h->dy / 2;
        kk = step;
        while ( kk < h->dy / 2 - 1 ) { kk += step; }
        kk -= step;
        for ( ; kk >= step - 1e-9; kk -= step ) { ys[ny++] = h->dy - kk; }
        ys[ny++] = h->dy; ys[ny++] = h->dy + ov;
        #define HZ(x,y) ( h->ez + sl * fmin( fmin( (x), h->lx - (x) ), fmin( (y), h->dy - (y) ) ) )
        for ( int i = 0; i + 1 < nx; ++i ) {
            for ( int j = 0; j + 1 < ny; ++j ) {
                if ( !( d < 0.3 + 0.5 * hr( b, 500, i * 40 + j ) ) ) { continue; }
                double x1 = xs[i], x2 = xs[i + 1], y1 = ys[j], y2 = ys[j + 1];
                int mat = hr( b, 501, i * 40 + j ) < d * 1.5 ? HM_CHAR : HM_ROOF;
                double ox = ( x1 + x2 ) / 2 - h->lx / 2, oy = ( y1 + y2 ) / 2 - h->dy / 2;
                bool same = ( ( x1 + x2 ) / 2 < h->lx / 2 ) == ( ( y1 + y2 ) / 2 < h->dy / 2 );
                double a[3] = { x1, y1, HZ( x1, y1 ) }, c[3] = { x2, y1, HZ( x2, y1 ) }, e[3] = { x2, y2, HZ( x2, y2 ) }, f[3] = { x1, y2, HZ( x1, y2 ) };
                double sxo = ox > 0 ? 0.5 : -0.5, syo = oy > 0 ? 0.5 : -0.5;
                if ( same ) {
                    double t1[3][3] = { { a[0], a[1], a[2] }, { c[0], c[1], c[2] }, { e[0], e[1], e[2] } }, t2[3][3] = { { a[0], a[1], a[2] }, { e[0], e[1], e[2] }, { f[0], f[1], f[2] } };
                    tri3( b, t1, sxo, syo, 1, mat ); tri3( b, t2, sxo, syo, 1, mat );
                } else {
                    double t1[3][3] = { { a[0], a[1], a[2] }, { c[0], c[1], c[2] }, { f[0], f[1], f[2] } }, t2[3][3] = { { c[0], c[1], c[2] }, { e[0], e[1], e[2] }, { f[0], f[1], f[2] } };
                    tri3( b, t1, sxo, syo, 1, mat ); tri3( b, t2, sxo, syo, 1, mat );
                }
            }
        }
        #undef HZ
    }
}

// the small parts: the chimney on the west wall, the garage, the extension, the bay window, the porch and the dormer
static void features( mb_t* b ) {
    const house_t* h = b->h;
    double d = b->d, fl1 = h->flz[1];
    hbox( b, -6, h->dy / 2 - 4, 0, 0, h->dy / 2 + 4, h->zr + 5, HM_BRICK, true );
    double hw = h->ez;
    if ( b->stage == 3 ) { hw = fl1 + ( h->ez - fl1 ) * 0.35; }
    if ( b->stage == 4 ) { hw = fl1 * 0.82; }
    double ha = fmin( fl1, hw );
    int mat = hr( b, 190, 1 ) < d * 1.0 ? HM_CHAR : HM_PLASTER;
    if ( h->type == 2 ) {
        double x1 = h->lx, x2 = h->lx + h->ai + 4, y2 = h->ay + 4;
        const hwin_t* gd = garage_door( h );
        if ( b->level > 0 && gd != 0 ) {                                        // the garage door opens (owner, 2026-12-03): a hole with a reveal, the door is the game's (an up-and-over door)
            double c1 = gd->pos - gd->w / 2, c2 = gd->pos + gd->w / 2, gz1 = h->flz[0] + gd->sill, gz2 = h->flz[0] + gd->head;
            hrect_t gl[1] = { { c1, c2, gz1, gz2 } }, rc[8];
            int n = rect_cut( x1, x2, 0, ha, gl, 1, rc, 8 );
            for ( int i = 0; i < n; ++i ) { wface( b, 0, 0, rc[i].c1, rc[i].c2, rc[i].z1, rc[i].z2, mat, 0 ); }
            if ( gz2 < ha ) { reveal( b, 0, 0, c1, c2, gz1, gz2, HM_CONCRETE ); }
        } else {
            wface( b, 0, 0, x1, x2, 0, ha, mat, 0 );
        }
        wfacecut( b, 6, 1, y2, x1, x2, 0, ha, mat, 0 ); wfacecut( b, 5, 3, x2, 0, y2, 0, ha, mat, 0 );
        if ( d < 0.3 + 0.5 * hr( b, 3000, 1 ) && d < 0.7 ) { hface( b, x1, 0, x2, y2, ha, d > 0.3 && hr( b, 3500, 1 ) < d * 1.5 ? HM_CHAR : HM_CONCRETE, true ); }
        else if ( d >= 0.7 ) { hface( b, x1, 0, x2, y2, h->flz[0], HM_CONCRETE, true ); }
    }
    if ( h->type == 5 ) {
        double x1 = h->exx1 - 4, x2 = h->exx2 + 4, y1 = h->dy, y2 = h->dy + h->exy + 4;
        wfacecut( b, 7, 2, x1, y1, y2, 0, ha, mat, 0 ); wfacecut( b, 8, 3, x2, y1, y2, 0, ha, mat, 0 ); wfacecut( b, 9, 1, y2, x1, x2, 0, ha, mat, 0 );
        if ( d < 0.3 + 0.5 * hr( b, 3000, 2 ) && d < 0.7 ) { hface( b, x1, y1, x2, y2, ha, d > 0.3 && hr( b, 3500, 2 ) < d * 1.5 ? HM_CHAR : HM_CONCRETE, true ); }
        else if ( d >= 0.7 ) { hface( b, x1, y1, x2, y2, h->flz[0], HM_CONCRETE, true ); }
        // the bay window: two storeys in front of the west front room, cheeks, a glass front, a flat roof
        double bx1 = h->bx1, bx2 = h->bx2;
        for ( int f = 0; f < 2; ++f ) {
            double z1 = f == 0 ? 0 : fl1, z2 = f == 0 ? fl1 : fl1 + 26;
            if ( f == 1 && d > 0.6 ) { continue; }
            wface( b, 2, bx1 - 1.5, -9, 0, z1, z2, mat, 0 ); wface( b, 3, bx2 + 1.5, -9, 0, z1, z2, mat, 0 );
            wface( b, 0, -9, bx1 - 1.5, bx2 + 1.5, z1, h->flz[f] + 3, mat, 0 );
            wface( b, 0, -9, bx1 - 1.5, bx2 + 1.5, h->flz[f] + 22, z2, mat, 0 );
            bool whole = d < 0.3 + 0.5 * hr( b, 180, f ) && d < 0.7;
            const hwin_t* bw = 0;
            for ( int i = 0; i < h->nwin; ++i ) { if ( h->win[i].kind == 5 && h->win[i].floor == f ) { bw = &h->win[i]; } }
            if ( b->level > 0 && bw != 0 && win_hole( h, bw ) ) {                // one looks through (owner, 2026-12-03): the pane, the frame picture, the alcove inside (floor, ceiling,
                double zf = h->flz[f], zc = zf + bw->head;                       // cheeks, the parapet; the main wall has the hole, openings() its reveal)
                wface( b, 0, -9, bx1, bx2, zf + 3, zf + 22, whole && b->stage < 3 ? HM_PANE : HM_NONE, -1.0 );
                if ( whole ) { b->glasshole = true; wface( b, 0, -9, bx1, bx2, zf + 3, zf + 22, HM_GLASS, 0.2 ); b->glasshole = false; }
                hface( b, bx1, -7.5, bx2, 0, zf, HM_WOOD, true );
                hface( b, bx1, -7.5, bx2, 0, zc, HM_PLASTER, false );
                wface( b, 3, bx1, -7.5, 0, zf, zc, HM_PLASTER, 0 ); wface( b, 2, bx2, -7.5, 0, zf, zc, HM_PLASTER, 0 );
                wface( b, 1, -7.5, bx1, bx2, zf, zf + 3, HM_PLASTER, 0 );
                continue;
            }
            wface( b, 0, -9, bx1, bx2, h->flz[f] + 3, h->flz[f] + 22, whole ? HM_GLASS : HM_CHAR, 0.2 );
        }
        if ( d < 0.5 + 0.3 * hr( b, 181, 0 ) && d < 0.7 ) { hface( b, bx1 - 2.5, -10.5, bx2 + 2.5, 0.5, fl1 + 28.6, hr( b, 182, 0 ) < d * 1.5 ? HM_CHAR : HM_ROOF, true ); }
    }
    if ( h->type == 4 ) {
        double p0 = h->win[0].pos;
        for ( int i = 0; i < h->nwin; ++i ) { if ( h->win[i].floor == 0 && h->win[i].side == 0 && h->win[i].kind == 2 ) { p0 = h->win[i].pos; } }
        hface( b, p0 - 14, -14, p0 + 14, 0.5, h->flz[0] - 0.4, HM_CONCRETE, true );
        for ( int i = 0; i < 2; ++i ) {
            if ( hr( b, 195, i ) > d * 0.5 ) {
                double x = p0 - 13 + i * 24;
                hbox( b, x, -13, h->flz[0] - 0.4, x + 2, -11, h->flz[0] + 22.5, hr( b, 196, i ) < d * 1.4 ? HM_CHAR : HM_PLASTER, false );
            }
        }
        if ( d < 0.5 + 0.3 * hr( b, 197, 1 ) && d < 0.7 ) { hface( b, p0 - 15, -15, p0 + 15, 1, h->flz[0] + 24.3, hr( b, 198, 1 ) < d * 1.5 ? HM_CHAR : HM_ROOF, true ); }
        if ( d <= 0.6 ) {                                                       // the dormer on the south slope
            double dx, dw, yf, zr0, zt, yb;
            dormer_box( b, &dx, &dw, &yf, &zr0, &zt, &yb );
            int dm = hr( b, 191, 1 ) < d * 1.4 ? HM_CHAR : HM_PLASTER;
            bool whole = d < 0.3 + 0.5 * hr( b, 194, 1 );
            double g1 = dx - dw / 2 + 2, g2 = dx + dw / 2 - 2, gz1 = zr0 + 3, gz2 = zt - 3;
            wface( b, 2, dx - dw / 2, yf, yb + 1, zr0 - 1, zt, dm, 0 ); wface( b, 3, dx + dw / 2, yf, yb + 1, zr0 - 1, zt, dm, 0 );
            if ( dormer_open( b ) ) {                                           // one looks through (owner, 2026-12-03): the front round the hole, the pane, the frame picture, the dormer's
                hrect_t gl[1] = { { g1, g2, gz1, gz2 } }, rc[8];                // inside (its cheeks above the roof and its ceiling); the roof under it is cut away (roof_piece), the attic
                int n = rect_cut( dx - dw / 2, dx + dw / 2, zr0 - 1, zt, gl, 1, rc, 8 );   // behind it (attic)
                for ( int i = 0; i < n; ++i ) { wface( b, 0, yf, rc[i].c1, rc[i].c2, rc[i].z1, rc[i].z2, dm, 0 ); }
                wface( b, 0, yf, g1, g2, gz1, gz2, whole && b->stage < 3 ? HM_PANE : HM_NONE, -0.6 );
                if ( whole ) { b->glasshole = true; wface( b, 0, yf, g1, g2, gz1, gz2, HM_GLASS, 0.3 ); b->glasshole = false; }
                for ( int e = 0; e < 2; ++e ) {
                    double x = e == 0 ? dx - dw / 2 + 0.1 : dx + dw / 2 - 0.1;
                    double t[3][3] = { { x, yf, zr0 }, { x, yb, zt }, { x, yf, zt } };
                    tri3( b, t, e == 0 ? 1 : -1, 0, 0, HM_PAINT5 );
                }
                hface( b, dx - dw / 2, yf, dx + dw / 2, yb, zt - 0.1, HM_PAINT5, false );
            } else {
                wface( b, 0, yf, dx - dw / 2, dx + dw / 2, zr0 - 1, zt, dm, 0 );
                wface( b, 0, yf, g1, g2, gz1, gz2, whole ? HM_GLASS : HM_CHAR, 0.3 );
            }
            if ( d < 0.5 + 0.3 * hr( b, 193, 1 ) ) { hface( b, dx - dw / 2 - 1.5, yf - 1.5, dx + dw / 2 + 1.5, yb + 1.5, zt + 1.2, hr( b, 192, 1 ) < d * 1.5 ? HM_CHAR : HM_ROOF, true ); }
        }
    }
    // an open top: the floor of the ground floor shows when the ceilings are gone
    if ( d >= 0.5 ) { hface( b, 3.5, 3.5, h->lx - 3.5, h->dy - 3.5, h->flz[0], HM_CONCRETE, true ); }
}

static void ifloor( mb_t* b, double x1, double y1, double x2, double y2, const double* hole, double z, int mat, bool up );

// the dim inside of the main house seen through its windows in the middle level (owner, 2026-12-03): a floor a little under the ground floor's floor, a slab between the ceiling of the
// ground floor and the floor above, a ceiling above the upper rooms' ceilings (under the eaves), with the hole of the stairs; inside the inner faces of the outer walls (wall_run). The
// rooms of house_mesh_inside lie over them when they are built (the layers 4 dm from the outside, the floors at the floor levels, the ceilings at flz[1] - 3 and flz[1] + 26 / 27)
static void shell( mb_t* b ) {
    const house_t* h = b->h;
    if ( b->level == 0 || b->d >= 0.5 ) { return; }
    const double hole[4] = { h->sx1, h->sy1, h->sx2, h->sy2 }, e = 3.5;
    ifloor( b, e, e, h->lx - e, h->dy - e, h->nrm[2] > 0 ? hole : 0, h->flz[0] - 0.15, HM_SHELL, true );
    if ( b->d >= 0.3 ) { return; }
    ifloor( b, e, e, h->lx - e, h->dy - e, hole, h->flz[1] - 1.5, HM_SHELL, true );
    hface( b, e, e, h->lx - e, h->dy - e, h->flz[1] + 27.5, HM_SHELL, false );
}

bool house_mesh( const house_t* h, int stage, int level, hmesh_t* m ) {
    static const double dmg[5] = { 0, 0.25, 0.5, 0.75, 1.0 };
    memset( m, 0, sizeof(*m) );
    if ( stage < 0 ) { stage = 0; }
    if ( stage > 4 ) { stage = 4; }
    mb_t b = { m, h, dmg[stage], stage, level > 0 ? 1 : 0, true };
    {
        // the colours of the plaster and of the roof from the seed, as in tools/house3d.bas
        m->plaster = (int) floor( hr( &b, 40, 1 ) * 6 );
        if ( m->plaster > 5 ) { m->plaster = 5; }
        m->roofc = (int) floor( hr( &b, 40, 2 ) * 3 );
        if ( m->roofc > 2 ) { m->roofc = 2; }
    }
    double lx = h->lx, dy = h->dy, ez = h->ez, fl1 = h->flz[1];
    wall_run( &b, 0, 0, 0, lx, ez, fl1, 100 );
    wall_run( &b, 1, dy, 0, lx, ez, fl1, 101 );
    wall_run( &b, 2, 0, 0, dy, ez, fl1, 102 );
    wall_run( &b, 3, lx, 0, dy, ez, fl1, 103 );
    openings( &b );
    beam_hole( &b );
    roof( &b );
    features( &b );
    shell( &b );
    attic( &b );
    m->w = lx * UNIT; m->d = dy * UNIT; m->h = ( h->zr + 5 ) * UNIT;
    if ( !b.ok ) {
        house_mesh_free( m );
        return false;
    }
    return true;
}

void house_mesh_free( hmesh_t* m ) {
    free( m->v ); free( m->t );
    memset( m, 0, sizeof(*m) );
}

// -- the inside as a mesh -------------------------------------------------------------------------------------------------------------------------------------
// Everything the player sees from inside: the room layers (the walls, in the paint of the room, with doorways and painted windows), the floors, the ceilings, the stairs and
// the furniture. The outer walls of house_mesh stay as they are (they are two sided in the game), the layers stand 4 dm in front of them. Damage: ground floor layers up to
// stage 3, upper floor layers up to stage 2; ceilings and upper floors by their own thresholds of the hash; furniture thins out from D > 0.4 and chars.

// a vertical rectangle in the plane axis 0: x = pl, ranging over y c1 .. c2; axis 1: y = pl over x
static void irect( mb_t* b, int axis, double pl, double c1, double c2, double z1, double z2, int mat ) {
    if ( c2 <= c1 + 0.001 || z2 <= z1 + 0.001 ) { return; }
    double p[4][3];
    for ( int k = 0; k < 4; ++k ) {
        double c = k == 0 || k == 3 ? c1 : c2, z = k < 2 ? z1 : z2;
        if ( axis == 0 ) { p[k][0] = pl; p[k][1] = c; } else { p[k][0] = c; p[k][1] = pl; }
        p[k][2] = z;
    }
    if ( axis == 0 ) { quad( b, p, 1, 0, 0, mat ); } else { quad( b, p, 0, 1, 0, mat ); }
}

typedef struct { double c1, c2; } ihole_t;

// the doorways in the layer (axis, plane) of floor f between a1 and a2: the inner doors, the front door, the doors to the garage and the extension
static int iholes( const house_t* h, int f, int axis, double pl, double a1, double a2, ihole_t* out, int max ) {
    int n = 0;
    for ( int i = 0; i < h->ndor[f] && n < max; ++i ) {
        const hdoor_t* d = &h->dor[f][i];
        if ( d->axis != axis ) { continue; }
        double wallc = axis == 0 ? d->x : d->y, mid = axis == 0 ? d->y : d->x;
        if ( fabs( pl - wallc ) > 1.01 ) { continue; }
        if ( mid + d->w / 2 > a1 && mid - d->w / 2 < a2 ) { out[n].c1 = mid - d->w / 2; out[n].c2 = mid + d->w / 2; ++n; }
    }
    if ( f == 0 ) {
        for ( int i = 0; i < h->nwin && n < max; ++i ) {
            const hwin_t* w = &h->win[i];
            if ( w->floor != 0 || ( w->kind != 2 && w->kind != 3 ) ) { continue; }
            bool hit = false;
            if ( w->side == 0 && axis == 1 && fabs( pl - HOUSE_TW ) < 0.01 ) { hit = true; }
            if ( w->side == 1 && axis == 1 && ( fabs( pl - ( h->dy - HOUSE_TW ) ) < 0.01 || fabs( pl - h->dy ) < 0.01 ) ) { hit = true; }
            if ( w->side == 3 && axis == 0 && ( fabs( pl - ( h->lx - HOUSE_TW ) ) < 0.01 || fabs( pl - h->lx ) < 0.01 ) ) { hit = true; }
            if ( hit && w->pos + w->w / 2 > a1 && w->pos - w->w / 2 < a2 ) { out[n].c1 = w->pos - w->w / 2; out[n].c2 = w->pos + w->w / 2; ++n; }
        }
    }
    return n;
}

// the window of floor f that is a hole in the room layer (axis, plane), when there is one at i (win_hole; the layers 4 dm inside the south, north and west walls)
static int win_side( const house_t* h, const hwin_t* w, double* plane );
static bool iwinhole( const house_t* h, const hwin_t* w, int f, int axis, double pl ) {
    if ( w->floor != f || !win_hole( h, w ) ) { return false; }
    double wp;
    int sd = win_side( h, w, &wp );                                                             // (the plane of the room layer of the window's wall)
    return sd >= 0 && axis == ( sd < 2 ? 1 : 0 ) && fabs( pl - wp ) < 1.3;                      // (1.3: the wallpaper lies on the room's edge, as win_in_room)
}

// the holes of a wall layer: the doorways (z1 - 1 .. z1 + 21) and the windows one looks through; the count (at most 24)
static int ilayer_holes( const house_t* h, int f, int axis, double pl, double a1, double a2, double z1, hrect_t* hl ) {
    ihole_t dh[12];
    int nd = iholes( h, f, axis, pl, a1, a2, dh, 12 ), nh = 0;
    for ( int i = 0; i < nd; ++i ) { hl[nh].c1 = dh[i].c1; hl[nh].c2 = dh[i].c2; hl[nh].z1 = z1 - 1.0; hl[nh].z2 = z1 + 21.0; ++nh; }
    for ( int i = 0; i < h->nwin && nh < 24; ++i ) {
        const hwin_t* w = &h->win[i];
        if ( !iwinhole( h, w, f, axis, pl ) ) { continue; }
        hl[nh].c1 = w->pos - w->w / 2; hl[nh].c2 = w->pos + w->w / 2; hl[nh].z1 = h->flz[f] + w->sill; hl[nh].z2 = h->flz[f] + w->head; ++nh;
    }
    const hwin_t* gd = garage_door( h );                                                        // (the garage door: the layer at the garage's front, owner 2026-12-03)
    if ( gd != 0 && f == 0 && axis == 1 && fabs( pl - HOUSE_TW ) < 1.3 && nh < 24 ) {
        hl[nh].c1 = gd->pos - gd->w / 2; hl[nh].c2 = gd->pos + gd->w / 2; hl[nh].z1 = h->flz[0] - 1.0; hl[nh].z2 = h->flz[0] + gd->head; ++nh;
    }
    return nh;
}

// a wall layer with doorways of the height 21 dm and (owner, 2026-12-03) the holes of the windows one looks through
static void ilayer( mb_t* b, int f, int axis, double pl, double a1, double a2, double z1, double z2, int mat ) {
    hrect_t hl[24], rc[96];
    int nh = ilayer_holes( b->h, f, axis, pl, a1, a2, z1, hl );
    int n = rect_cut( a1, a2, z1, z2, hl, nh, rc, 96 );
    for ( int i = 0; i < n; ++i ) { irect( b, axis, pl, rc[i].c1, rc[i].c2, rc[i].z1, rc[i].z2, mat ); }
}

// a horizontal rectangle with a rectangular hole (the stairwell)
#define GROW 0.55                       // floors and ceilings reach half a partition (1 dm) over the wall: no gap a body could fall through
static void ifloor( mb_t* b, double x1, double y1, double x2, double y2, const double* hole, double z, int mat, bool up ) {
    if ( hole == 0 || hole[0] >= x2 || hole[2] <= x1 || hole[1] >= y2 || hole[3] <= y1 ) { hface( b, x1, y1, x2, y2, z, mat, up ); return; }
    double hx1 = fmax( hole[0], x1 ), hx2 = fmin( hole[2], x2 ), hy1 = fmax( hole[1], y1 ), hy2 = fmin( hole[3], y2 );
    if ( hy1 > y1 ) { hface( b, x1, y1, x2, hy1, z, mat, up ); }
    if ( hy2 < y2 ) { hface( b, x1, hy2, x2, y2, z, mat, up ); }
    if ( hx1 > x1 ) { hface( b, x1, hy1, hx1, hy2, z, mat, up ); }
    if ( hx2 < x2 ) { hface( b, hx2, hy1, x2, hy2, z, mat, up ); }
}

static double ifuh( double w, double hh, int c ) {              // the height of a piece of furniture (FUH of tools/house3d.bas)
    double l = fmax( w, hh ), s = fmin( w, hh );
    if ( c == 54 ) { return l >= 15 ? 5 : 8; }
    if ( c == 53 || c == 42 || c == 58 ) { return l > 1.6 * s ? 8 : 5; }
    if ( l <= 4 ) { return 9; }
    if ( s <= 4.5 ) { return 17; }
    if ( s <= 7.5 && l >= 12 ) { return 9; }
    return 7.5;
}

// -- furniture: the simple boxes and the detailed models ------------------------------------------------------------------------------------------------------------
// (owner, 2026-11-29) The generator knows a piece of furniture only as a box with a colour. fkind() tells from the type of the room, the colour and the shape what it is (sofa, bed, table,
// chair, wardrobe, bookcase, desk, counter, fridge, toilet, ...) and which way it faces (the wall it stands against is its back; chairs face the table). The detailed models are built
// from boxes in the piece's own frame (u along the wall, v from the wall into the room, z up, all in dm) and only for the rooms the player is near (house_mesh_inside_part, part 4); the
// simple boxes (part 2 for the collision, part 3 for the picture) stay what they were.

enum { HF_GENERIC, HF_SOFA, HF_ARMCHAIR, HF_BED, HF_TABLE, HF_COFFEE, HF_CHAIR, HF_WARDROBE, HF_SHELF, HF_WALLUNIT, HF_DESK, HF_DRESSER, HF_NIGHTSTAND, HF_COUNTER, HF_FRIDGE,
       HF_TOILET, HF_BASIN, HF_TUB, HF_BENCH, HF_CRATE, HF_COATS, HF_NKINDS };

// the kind of the piece u in a room of the type t
static int fkind( int t, const hfurn_t* u ) {
    double w = u->x2 - u->x1, d = u->y2 - u->y1, l = fmax( w, d ), s = fmin( w, d );
    int c = u->color;
    if ( c == 54 ) {
        if ( t == 5 ) { return l >= 15 ? HF_COUNTER : HF_FRIDGE; }
        if ( t == 9 && l >= 15 ) { return HF_TUB; }
        if ( l >= 5.5 && s >= 4.9 ) { return HF_BASIN; }
        if ( s <= 4.1 ) { return HF_BASIN; }
        return HF_TOILET;
    }
    if ( l <= 3.6 ) { return HF_CHAIR; }
    if ( c == 53 || c == 42 || c == 58 ) {
        if ( ( t == 7 || t == 8 ) && s >= 8.5 && l >= 18 ) { return HF_BED; }
        if ( l > 1.6 * s ) { return HF_SOFA; }
        return HF_ARMCHAIR;
    }
    if ( ( t == 4 || t == 5 || t == 11 ) && c == 40 && s >= 7.5 ) { return HF_TABLE; }
    if ( t == 3 && c == 41 && s >= 5.5 && l <= 10.5 ) { return HF_COFFEE; }
    if ( t == 10 && l <= 8.5 && s >= 5.5 ) { return HF_CRATE; }
    if ( s <= 4.5 && l >= 5.5 ) {                                                // tall and shallow
        if ( t == 1 && c == 39 ) { return HF_COATS; }
        if ( t == 3 && c == 40 && l >= 14 ) { return HF_WALLUNIT; }
        if ( l <= 5 ) { return HF_NIGHTSTAND; }
        if ( t == 3 || t == 6 || t == 10 || t == 11 ) { return HF_SHELF; }
        return HF_WARDROBE;
    }
    if ( l <= 4.6 ) { return HF_NIGHTSTAND; }
    if ( s <= 7.5 && l >= 12 ) {
        if ( t == 6 || t == 8 ) { return HF_DESK; }
        if ( t == 10 ) { return HF_BENCH; }
        return HF_DRESSER;
    }
    return HF_GENERIC;
}

// the furniture builder: the piece's frame (u across, v from the back wall into the room, z up from the floor) in the house's
typedef struct {
    mb_t*  b;
    double x1, y1, x2, y2, z0;
    int    dir;                         // the direction the front faces: 0 south (-y), 1 north (+y), 2 west (-x), 3 east (+x)
    int    fab;                         // the fabric / paint of the piece (HM_PAINT0 .. 5), or HM_CHAR when it is charred
    bool   burnt;
    double* lp;                         // when not 0: lamps are recorded here (x, y, z of the shade's middle) instead of nothing; lpn counts them (house_lamps)
    int*   lpn;
    int    lpmax;
} fb_t;

static void fmap( const fb_t* f, double u, double v, double* x, double* y ) {
    switch ( f->dir ) {
        case 1: *x = f->x1 + u; *y = f->y1 + v; break;
        case 0: *x = f->x2 - u; *y = f->y2 - v; break;
        case 3: *x = f->x1 + v; *y = f->y1 + u; break;
        default: *x = f->x2 - v; *y = f->y2 - u; break;
    }
}

static void fbox( const fb_t* f, double u1, double v1, double z1, double u2, double v2, double z2, int mat ) {
    double x[2], y[2];
    fmap( f, u1, v1, &x[0], &y[0] );
    fmap( f, u2, v2, &x[1], &y[1] );
    if ( f->burnt ) { mat = HM_CHAR; }
    hbox( f->b, fmin( x[0], x[1] ), fmin( y[0], y[1] ), f->z0 + z1, fmax( x[0], x[1] ), fmax( y[0], y[1] ), f->z0 + z2, mat, true );
}

// a lamp stands here (the middle of its shade); recorded only when the piece is not charred
static void flamp( const fb_t* f, double u, double v, double z ) {
    if ( f->lp == 0 || f->burnt || *f->lpn >= f->lpmax ) { return; }
    double x, y;
    fmap( f, u, v, &x, &y );
    f->lp[ 4 * *f->lpn ] = x; f->lp[ 4 * *f->lpn + 1 ] = y; f->lp[ 4 * *f->lpn + 2 ] = f->z0 + z;
    *f->lpn += 1;
}

static int fcolor( const fb_t* f, int a ) { return HM_PAINT0 + (int) floor( hr( f->b, 8100 + a, 5 ) * 6 ) % 6; }

static void mdl_sofa( const fb_t* f, double W, double D, bool chair ) {
    int fab = f->fab;
    double arm = 1.8, bk = 2.4;
    fbox( f, 0.2, 0.2, 0, 0.8, 0.8, 0.7, HM_CHAR ); fbox( f, W - 0.8, 0.2, 0, W - 0.2, 0.8, 0.7, HM_CHAR );
    fbox( f, 0.2, D - 0.8, 0, 0.8, D - 0.2, 0.7, HM_CHAR ); fbox( f, W - 0.8, D - 0.8, 0, W - 0.2, D - 0.2, 0.7, HM_CHAR );
    fbox( f, 0, 0, 0.7, W, D, 2.4, HM_WOOD );
    fbox( f, 0, 0, 2.4, W, bk, 7.6, fab );                                                     // the back
    fbox( f, 0, bk, 2.4, arm, D, 5.6, fab ); fbox( f, W - arm, bk, 2.4, W, D, 5.6, fab );      // the arms
    int n = W >= 15 ? 3 : W >= 11 ? 2 : 1;
    double cw = ( W - 2 * arm ) / n;
    for ( int i = 0; i < n; ++i ) {
        double a = arm + i * cw + 0.12, e = arm + ( i + 1 ) * cw - 0.12;
        fbox( f, a, bk, 2.4, e, D - 0.2, 4.4, fab );                                           // the seat cushion
        fbox( f, a, bk, 4.4, e, bk + 1.5, 7.0, fab );                                          // the back cushion
    }
    (void) chair;
}

static void mdl_bed( const fb_t* f, double W, double D ) {
    int fab = f->fab;
    fbox( f, 0, 0, 0, 0.8, 0.8, 1.0, HM_WOOD ); fbox( f, W - 0.8, 0, 0, W, 0.8, 1.0, HM_WOOD );
    fbox( f, 0, D - 0.8, 0, 0.8, D, 1.0, HM_WOOD ); fbox( f, W - 0.8, D - 0.8, 0, W, D, 1.0, HM_WOOD );
    fbox( f, 0, 0, 1.0, W, D, 2.6, HM_WOOD );                                                  // the frame
    fbox( f, 0, 0, 2.6, W, 1.0, 8.6, HM_WOOD );                                                // the headboard
    fbox( f, 0, D - 0.8, 2.6, W, D, 4.0, HM_WOOD );                                            // the footboard
    fbox( f, 0.4, 1.0, 2.6, W - 0.4, D - 0.8, 3.8, HM_PAINT5 );                                // the mattress
    fbox( f, 0.2, D * 0.38, 3.8, W - 0.2, D - 0.5, 4.5, fab );                                 // the blanket
    fbox( f, 0.2, D * 0.38 - 0.9, 3.8, W - 0.2, D * 0.38, 4.7, HM_PAINT5 );                    // its fold
    int np = W >= 14 ? 2 : 1;
    for ( int i = 0; i < np; ++i ) {
        double pw = ( W - 1.2 - 0.4 * ( np - 1 ) ) / np, a = 0.6 + i * ( pw + 0.4 );
        fbox( f, a, 1.2, 3.8, a + pw, 4.6, 5.0, HM_PAINT5 );                                   // a pillow
    }
}

static void mdl_table( const fb_t* f, double W, double D, double H, bool vase ) {
    fbox( f, 0, 0, H - 0.6, W, D, H, HM_WOOD );
    fbox( f, 0.3, 0.3, 0, 0.9, 0.9, H - 0.6, HM_WOOD ); fbox( f, W - 0.9, 0.3, 0, W - 0.3, 0.9, H - 0.6, HM_WOOD );
    fbox( f, 0.3, D - 0.9, 0, 0.9, D - 0.3, H - 0.6, HM_WOOD ); fbox( f, W - 0.9, D - 0.9, 0, W - 0.3, D - 0.3, H - 0.6, HM_WOOD );
    fbox( f, 0.9, 0.3, H - 1.4, W - 0.9, 0.6, H - 0.6, HM_WOOD ); fbox( f, 0.9, D - 0.6, H - 1.4, W - 0.9, D - 0.3, H - 0.6, HM_WOOD );
    if ( vase ) {
        fbox( f, W / 2 - 0.5, D / 2 - 0.5, H, W / 2 + 0.5, D / 2 + 0.5, H + 1.6, f->fab );
        fbox( f, W / 2 - 0.2, D / 2 - 0.2, H + 1.6, W / 2 + 0.2, D / 2 + 0.2, H + 2.4, HM_CHAR );
    }
}

static void mdl_chair( const fb_t* f ) {
    fbox( f, 0, 0, 4.4, 3, 3, 4.9, HM_WOOD );
    fbox( f, 0.1, 0.1, 0, 0.5, 0.5, 4.4, HM_WOOD ); fbox( f, 2.5, 0.1, 0, 2.9, 0.5, 4.4, HM_WOOD );
    fbox( f, 0.1, 2.5, 0, 0.5, 2.9, 4.4, HM_WOOD ); fbox( f, 2.5, 2.5, 0, 2.9, 2.9, 4.4, HM_WOOD );
    fbox( f, 0.1, 0, 4.9, 0.5, 0.5, 9.2, HM_WOOD ); fbox( f, 2.5, 0, 4.9, 2.9, 0.5, 9.2, HM_WOOD );
    fbox( f, 0.1, 0, 6.4, 2.9, 0.4, 7.0, HM_WOOD ); fbox( f, 0.1, 0, 8.2, 2.9, 0.4, 9.2, HM_WOOD );
}

// a row of books on a shelf board: runs of books in one colour, from u1 to u2, the board at z
static void books( const fb_t* f, double u1, double u2, double v1, double v2, double z, int seed ) {
    double u = u1 + 0.3;
    for ( int k = 0; u < u2 - 1.0; ++k ) {
        double n = 3 + floor( hr( f->b, 8200 + seed, k ) * 4 ), w = n * 0.45;
        double h = 2.2 + hr( f->b, 8300 + seed, k ) * 1.6;
        if ( u + w > u2 - 0.2 ) { w = u2 - 0.2 - u; }
        if ( w < 0.4 ) { break; }
        fbox( f, u, v1, z, u + w, v2, z + h, HM_PAINT0 + (int) floor( hr( f->b, 8400 + seed, k ) * 6 ) % 6 );
        u += w + ( hr( f->b, 8500 + seed, k ) < 0.3 ? 1.6 : 0.15 );
    }
}

static void mdl_tv( const fb_t* f, double u, double v, double z, double w, double d, double h ) {
    fbox( f, u, v, z, u + w, v + d * 0.8, z + h, HM_CONCRETE );                                // the tube's case
    fbox( f, u + w * 0.1, v + d * 0.8, z + h * 0.12, u + w * 0.9, v + d * 0.8 + 0.15, z + h * 0.9, HM_CHAR );    // the screen
}

static void mdl_shelf( const fb_t* f, double W, double D, double H, bool tv, int seed ) {
    fbox( f, 0, 0, 0, W, 0.4, H, HM_WOOD );                                                    // the back
    fbox( f, 0, 0, 0, 0.5, D, H, HM_WOOD ); fbox( f, W - 0.5, 0, 0, W, D, H, HM_WOOD );        // the sides
    int nb = 4;
    for ( int k = 0; k <= nb; ++k ) {
        double z = k * ( H - 0.5 ) / nb;
        fbox( f, 0, 0, z, W, D, z + 0.5, HM_WOOD );
        if ( k < nb && !( tv && k == 1 ) ) { books( f, 0.5, W - 0.5, 0.6, D - 0.5, z + 0.5, seed * 8 + k ); }
    }
    if ( tv ) {                                                                                // a TV set on the second board
        double z = 1 * ( H - 0.5 ) / nb + 0.5;
        mdl_tv( f, W / 2 - 3.2, 0.4, z, 6.4, D - 0.6 > 3.6 ? 3.6 : D - 0.6, 3.6 );
    }
}

static void mdl_wardrobe( const fb_t* f, double W, double D, double H ) {
    fbox( f, 0.3, 0.2, 0, W - 0.3, D - 0.5, 0.5, HM_CHAR );                                    // the plinth
    fbox( f, 0, 0, 0.5, W, D - 0.25, H, HM_WOOD );                                              // the carcass
    int n = W >= 9.5 ? 2 : 1;
    double dw = W / n;
    for ( int i = 0; i < n; ++i ) {
        fbox( f, i * dw + 0.2, D - 0.3, 0.8, ( i + 1 ) * dw - 0.2, D, H - 0.4, HM_PAINT5 );     // a door
        double hx = i == 0 && n == 2 ? dw - 1.0 : ( n == 2 ? i * dw + 0.6 : W - 1.0 );
        fbox( f, hx, D, H * 0.45, hx + 0.3, D + 0.25, H * 0.45 + 2.2, HM_CHAR );                // its handle
    }
    fbox( f, 0, 0, H, W, D - 0.25, H + 0.4, HM_WOOD );
}

static void mdl_desk( const fb_t* f, double W, double D, bool computer ) {
    fbox( f, 0, 0, 7.0, W, D, 7.7, HM_WOOD );                                                  // the top
    fbox( f, 0, 0, 0, 3.6, D, 7.0, HM_WOOD );                                                  // the drawers
    for ( int k = 0; k < 3; ++k ) {
        fbox( f, 0.3, D, 0.6 + k * 2.1, 3.3, D + 0.12, 2.5 + k * 2.1, HM_PAINT5 );
        fbox( f, 1.2, D + 0.12, 1.4 + k * 2.1, 2.4, D + 0.3, 1.7 + k * 2.1, HM_CHAR );
    }
    fbox( f, W - 0.6, 0, 0, W, D, 7.0, HM_WOOD );                                              // the right side
    fbox( f, 3.6, 0, 2.5, W - 0.6, 0.4, 7.0, HM_WOOD );                                        // the back
    if ( computer ) {                                                                          // a 1987 home computer: a CRT monitor and a keyboard
        double m = W * 0.55;
        fbox( f, m - 2.6, 0.8, 7.7, m + 2.6, D - 1.6, 11.8, HM_CONCRETE );
        fbox( f, m - 2.2, D - 1.6, 8.3, m + 2.2, D - 1.45, 11.3, HM_CHAR );
        fbox( f, m - 3.0, D - 1.3, 7.7, m + 3.0, D - 0.1, 8.1, HM_CONCRETE );
    } else {
        fbox( f, W * 0.4, 1.0, 7.7, W * 0.4 + 2.2, 3.4, 8.4, f->fab );                         // some books
        fbox( f, W * 0.7, 1.0, 7.7, W * 0.7 + 0.8, 1.8, 8.0, HM_CHAR ); fbox( f, W * 0.7 + 0.2, 1.2, 8.0, W * 0.7 + 0.6, 1.6, 11.0, HM_CHAR ); fbox( f, W * 0.7 - 0.8, 0.4, 11.0, W * 0.7 + 1.6, 2.4, 11.8, HM_PAINT5 );
        flamp( f, W * 0.7 + 0.4, 1.4, 11.4 );
    }
}

static void mdl_dresser( const fb_t* f, double W, double D ) {
    fbox( f, 0.3, 0.3, 0, 1.0, 1.0, 0.7, HM_WOOD ); fbox( f, W - 1.0, 0.3, 0, W - 0.3, 1.0, 0.7, HM_WOOD );
    fbox( f, 0.3, D - 1.0, 0, 1.0, D - 0.3, 0.7, HM_WOOD ); fbox( f, W - 1.0, D - 1.0, 0, W - 0.3, D - 0.3, 0.7, HM_WOOD );
    fbox( f, 0, 0, 0.7, W, D, 8.6, HM_WOOD );
    int nc = W >= 14 ? 3 : 2;
    for ( int c = 0; c < nc; ++c ) {
        double a = c * W / nc + 0.3, e = ( c + 1 ) * W / nc - 0.3;
        for ( int k = 0; k < 3; ++k ) {
            fbox( f, a, D, 1.0 + k * 2.5, e, D + 0.12, 3.0 + k * 2.5, HM_PAINT5 );
            fbox( f, ( a + e ) / 2 - 0.6, D + 0.12, 1.8 + k * 2.5, ( a + e ) / 2 + 0.6, D + 0.3, 2.1 + k * 2.5, HM_CHAR );
        }
    }
    fbox( f, W * 0.5 - 0.6, 1.0, 8.6, W * 0.5 + 0.6, 2.2, 9.6, f->fab );                       // a lamp
    fbox( f, W * 0.5 - 0.15, 1.45, 9.6, W * 0.5 + 0.15, 1.75, 11.0, HM_CHAR );
    fbox( f, W * 0.5 - 1.1, 0.9, 11.0, W * 0.5 + 1.1, 2.3, 12.4, HM_PAINT5 );
    flamp( f, W * 0.5, 1.6, 11.7 );
}

static void mdl_nightstand( const fb_t* f, double W, double D ) {
    fbox( f, 0, 0, 0, W, D, 4.4, HM_WOOD );
    fbox( f, 0.3, D, 0.5, W - 0.3, D + 0.12, 2.0, HM_PAINT5 ); fbox( f, 0.3, D, 2.2, W - 0.3, D + 0.12, 4.0, HM_PAINT5 );
    fbox( f, W / 2 - 0.6, D + 0.12, 2.9, W / 2 + 0.6, D + 0.3, 3.2, HM_CHAR );
    fbox( f, W / 2 - 0.6, D / 2 - 0.6, 4.4, W / 2 + 0.6, D / 2 + 0.6, 5.0, f->fab );
    fbox( f, W / 2 - 0.15, D / 2 - 0.15, 5.0, W / 2 + 0.15, D / 2 + 0.15, 6.0, HM_CHAR );
    fbox( f, W / 2 - 1.0, D / 2 - 1.0, 6.0, W / 2 + 1.0, D / 2 + 1.0, 7.2, HM_PAINT5 );
    flamp( f, W / 2, D / 2, 6.6 );
}

static void mdl_counter( const fb_t* f, double W, double D, int variant ) {
    fbox( f, 0.2, 0, 0, W - 0.2, D - 0.5, 0.6, HM_CHAR );
    fbox( f, 0, 0, 0.6, W, D - 0.1, 8.6, HM_PAINT5 );
    int nd = (int) floor( W / 5.5 );
    if ( nd < 1 ) { nd = 1; }
    for ( int k = 0; k <= nd; ++k ) { fbox( f, k * W / nd - ( k == nd ? 0.12 : 0 ), D - 0.1, 0.8, k * W / nd + ( k == nd ? 0 : 0.12 ), D, 8.4, HM_CHAR ); }
    for ( int k = 0; k < nd; ++k ) { fbox( f, ( k + 0.5 ) * W / nd - 0.15, D, 5.5, ( k + 0.5 ) * W / nd + 0.15, D + 0.25, 7.2, HM_CHAR ); }
    fbox( f, 0, 0, 8.6, W, D + 0.3, 9.1, HM_CONCRETE );                                        // the worktop
    if ( variant == 0 ) {                                                                      // the sink and the tap
        fbox( f, W / 2 - 2.4, 1.2, 9.1, W / 2 + 2.4, D - 1.0, 9.2, HM_CHAR );
        fbox( f, W / 2 - 0.2, 0.4, 9.1, W / 2 + 0.2, 0.8, 11.2, HM_CONCRETE ); fbox( f, W / 2 - 0.2, 0.4, 11.0, W / 2 + 0.2, 2.4, 11.4, HM_CONCRETE );
    } else {                                                                                   // the cooker: plates and the oven door
        for ( int i = 0; i < 2; ++i ) { for ( int j = 0; j < 2; ++j ) {
            double a = W / 2 - 3.2 + i * 3.6, v = 1.0 + j * 2.4;
            if ( v + 1.8 < D && a > 0 && a + 2.8 < W ) { fbox( f, a, v, 9.1, a + 2.8, v + 1.8, 9.3, HM_CHAR ); }
        } }
        fbox( f, W / 2 - 3.0, D, 1.2, W / 2 + 3.0, D + 0.15, 5.2, HM_CHAR );
    }
}

static void mdl_fridge( const fb_t* f, double W, double D ) {
    fbox( f, 0.2, 0.1, 0, W - 0.2, D - 0.5, 0.4, HM_CHAR );
    fbox( f, 0, 0, 0.4, W, D - 0.1, 17.4, HM_PAINT5 );
    fbox( f, 0, D - 0.1, 10.8, W, D, 11.1, HM_CHAR );                                          // the gap between the doors
    fbox( f, W - 1.0, D, 12.0, W - 0.7, D + 0.3, 15.5, HM_CHAR ); fbox( f, W - 1.0, D, 5.0, W - 0.7, D + 0.3, 9.0, HM_CHAR );
}

static void mdl_toilet( const fb_t* f, double W, double D ) {
    fbox( f, 0.3, 0, 3.2, W - 0.3, 2.2, 7.6, HM_PAINT5 );                                      // the cistern
    fbox( f, W / 2 - 0.4, 0.8, 7.6, W / 2 + 0.4, 1.4, 7.9, HM_CHAR );
    fbox( f, 0.9, 2.2, 0, W - 0.9, D * 0.7, 3.6, HM_PAINT5 );                                  // the pedestal
    fbox( f, 0.3, 2.2, 3.6, W - 0.3, D - 0.2, 4.4, HM_PAINT5 );                                // the bowl
    fbox( f, 1.0, 3.0, 4.4, W - 1.0, D - 1.0, 4.5, HM_CHAR );
}

static void mdl_basin( const fb_t* f, double W, double D ) {
    fbox( f, W / 2 - 0.9, 0.3, 0, W / 2 + 0.9, D - 1.2, 7.0, HM_PAINT5 );                      // the pedestal
    fbox( f, 0, 0, 7.0, W, D, 8.4, HM_PAINT5 );                                                // the basin
    fbox( f, 0.7, 0.9, 8.4, W - 0.7, D - 0.6, 8.5, HM_CHAR );
    fbox( f, W / 2 - 0.2, 0.2, 8.4, W / 2 + 0.2, 0.6, 10.0, HM_CONCRETE ); fbox( f, W / 2 - 0.2, 0.2, 9.8, W / 2 + 0.2, 1.8, 10.2, HM_CONCRETE );
}

static void mdl_tub( const fb_t* f, double W, double D ) {
    fbox( f, 0, 0, 0, W, D, 1.4, HM_PAINT5 );
    fbox( f, 0, 0, 1.4, W, 0.7, 5.6, HM_PAINT5 ); fbox( f, 0, D - 0.7, 1.4, W, D, 5.6, HM_PAINT5 );
    fbox( f, 0, 0.7, 1.4, 0.7, D - 0.7, 5.6, HM_PAINT5 ); fbox( f, W - 0.7, 0.7, 1.4, W, D - 0.7, 5.6, HM_PAINT5 );
    fbox( f, 0.7, 0.7, 1.4, W - 0.7, D - 0.7, 1.5, HM_CONCRETE );
    fbox( f, W - 1.8, 0.7, 5.0, W - 1.4, 1.5, 7.0, HM_CONCRETE ); fbox( f, W - 1.8, 0.7, 6.6, W - 1.4, 2.7, 7.0, HM_CONCRETE );
}

static void mdl_bench( const fb_t* f, double W, double D ) {
    fbox( f, 0, 0, 7.5, W, D, 8.3, HM_WOOD );
    for ( int k = 0; k < 2; ++k ) {
        double a = k == 0 ? 0.4 : W - 1.2;
        fbox( f, a, 0.4, 0, a + 0.8, D - 0.4, 7.5, HM_WOOD );
    }
    fbox( f, 0.4, 0.5, 2.6, W - 0.4, D - 0.5, 3.0, HM_WOOD );
    fbox( f, W * 0.2, 1.0, 8.3, W * 0.2 + 2.5, 3.0, 9.8, HM_CHAR );                            // a vice
    fbox( f, W * 0.55, 1.5, 8.3, W * 0.55 + 4, 2.1, 8.7, HM_CHAR ); fbox( f, W * 0.7, 3.0, 8.3, W * 0.7 + 1.2, 4.2, 9.5, f->fab );
}

static void mdl_crate( const fb_t* f, double W, double D, double H ) {
    fbox( f, 0, 0, 0, W, D, H, HM_WOOD );
    for ( int k = 1; k < 4; ++k ) { fbox( f, 0, D, k * H / 4, W, D + 0.12, k * H / 4 + 0.25, HM_CHAR ); fbox( f, W, 0, k * H / 4, W + 0.12, D, k * H / 4 + 0.25, HM_CHAR ); }
}

static void mdl_coats( const fb_t* f, double W, double D ) {
    fbox( f, 0, 0, 0, W, D + 0.5, 1.8, HM_WOOD );                                              // the shoe rack
    fbox( f, 0.5, 0.3, 1.8, 1.9, 1.4, 2.5, HM_CHAR ); fbox( f, 2.6, 0.3, 1.8, 4.0, 1.4, 2.5, HM_CHAR );
    fbox( f, 0, 0, 4.0, W, 0.5, 17.5, HM_WOOD );                                               // the coat board
    for ( int k = 0; k < 3; ++k ) { fbox( f, 0.8 + k * ( W - 1.6 ) / 2.0, 0.5, 15.0, 1.1 + k * ( W - 1.6 ) / 2.0, 1.2, 15.4, HM_CHAR ); }
    fbox( f, 0.4, 0.6, 7.0, 2.4, 1.6, 15.0, fcolor( f, 1 ) );                                  // a coat
    fbox( f, 3.2, 0.6, 8.0, 5.0, 1.5, 15.0, HM_CHAR );                                         // and a jacket
}

static int furn_room( const house_t* h, int f, const hfurn_t* u );
int house_furn_kind( const house_t* h, int f, int i ) {
    const hfurn_t* u = &h->fu[f][i];
    int r = furn_room( h, f, u );
    return r < 0 ? HF_GENERIC : fkind( h->rm[f][r].type, u );
}

// the detailed model of the piece u (the box it stands for is the collision); kind and frame as in fkind()
static void fdetail( fb_t* f, int kind, int tr, double W, double D, int idx ) {
    switch ( kind ) {
        case HF_SOFA: mdl_sofa( f, W, D, false ); break;
        case HF_ARMCHAIR: mdl_sofa( f, W, D, true ); break;
        case HF_BED: mdl_bed( f, W, D ); break;
        case HF_TABLE: mdl_table( f, W, D, 7.0, tr != 5 ); break;
        case HF_COFFEE: mdl_table( f, W, D, 4.2, false ); break;
        case HF_CHAIR: mdl_chair( f ); break;
        case HF_WARDROBE: mdl_wardrobe( f, W, D, 17.5 ); break;
        case HF_SHELF: mdl_shelf( f, W, D, 17.5, false, idx ); break;
        case HF_WALLUNIT: mdl_shelf( f, W, D, 17.5, true, idx ); break;
        case HF_DESK: mdl_desk( f, W, D, tr == 6 ); break;
        case HF_DRESSER: mdl_dresser( f, W, D ); break;
        case HF_NIGHTSTAND: mdl_nightstand( f, W, D ); break;
        case HF_COUNTER: mdl_counter( f, W, D, idx & 1 ); break;
        case HF_FRIDGE: mdl_fridge( f, W, D ); break;
        case HF_TOILET: mdl_toilet( f, W, D ); break;
        case HF_BASIN: mdl_basin( f, W, D ); break;
        case HF_TUB: mdl_tub( f, W, D ); break;
        case HF_BENCH: mdl_bench( f, W, D ); break;
        case HF_CRATE: mdl_crate( f, W, D, 6.5 ); break;
        case HF_COATS: mdl_coats( f, W, D ); break;
        default: fbox( f, 0, 0, 0, W, D, 7.5, HM_WOOD ); break;
    }
}

// the room (index i of the floor f) that the piece u stands in, or -1
static int furn_room( const house_t* h, int f, const hfurn_t* u ) {
    double cx = ( u->x1 + u->x2 ) / 2, cy = ( u->y1 + u->y2 ) / 2;
    for ( int i = 0; i < h->nrm[f]; ++i ) {
        const hroom_t* r = &h->rm[f][i];
        if ( cx >= r->x1 && cx <= r->x2 && cy >= r->y1 && cy <= r->y2 ) { return i; }
    }
    return -1;
}

// the detailed furniture of piece i of floor f (the frame from the walls of its room and the neighbouring pieces)
static void furn_detail( mb_t* b, int f, int i, double z0, int mat_simple, double* lp, int* lpn, int lpmax ) {
    const house_t* h = b->h;
    const hfurn_t* u = &h->fu[f][i];
    int ri_ = furn_room( h, f, u );
    if ( ri_ < 0 ) { return; }
    const hroom_t* r = &h->rm[f][ri_];
    int kind = fkind( r->type, u );
    double w = u->x2 - u->x1, d = u->y2 - u->y1;
    double gap[4] = { u->y1 - r->y1, r->y2 - u->y2, u->x1 - r->x1, r->x2 - u->x2 };
    int wall = 0;
    for ( int k = 1; k < 4; ++k ) { if ( gap[k] < gap[wall] - 0.001 ) { wall = k; } }
    int dir = wall ^ 1;
    if ( kind == HF_CHAIR || kind == HF_TABLE || kind == HF_COFFEE || kind == HF_CRATE ) {      // free standing: a chair faces the nearest table, the others are symmetric
        dir = 1;
        if ( kind == HF_CHAIR ) {
            double best = 1.0e9;
            for ( int j = 0; j < h->nfu[f]; ++j ) {
                const hfurn_t* t = &h->fu[f][j];
                if ( t == u || ( t->x2 - t->x1 ) < 6 || ( t->y2 - t->y1 ) < 6 || t->color != 40 ) { continue; }
                double dx = ( t->x1 + t->x2 ) / 2 - ( u->x1 + u->x2 ) / 2, dy = ( t->y1 + t->y2 ) / 2 - ( u->y1 + u->y2 ) / 2, dd = dx * dx + dy * dy;
                if ( dd < best ) { best = dd; dir = fabs( dx ) > fabs( dy ) ? ( dx > 0 ? 3 : 2 ) : ( dy > 0 ? 1 : 0 ); }
            }
        }
    }
    bool xw = dir < 2;                                                                         // (the piece's width runs along x when its front faces north or south)
    double W = xw ? w : d, D = xw ? d : w;
    fb_t f_ = { b, u->x1, u->y1, u->x2, u->y2, z0, dir, HM_PAINT0 + (int) floor( hr( b, 8100 + f * 64 + i, 5 ) * 6 ) % 6, mat_simple == HM_CHAR, lp, lpn, lpmax };
    fdetail( &f_, kind, r->type, W, D, i );
}

// whether the piece i of the floor f is there at all, and its material (HM_CHAR when it is charred) as in the simple model: the same decisions for both
static bool furn_present( const mb_t* b, int f, int i, int* mat ) {
    const house_t* h = b->h;
    const hfurn_t* u = &h->fu[f][i];
    double d = b->d;
    if ( f == 1 ) {
        if ( !( d < 0.55 + 0.4 * hr( b, 1000 + (int)( ( u->x1 + u->x2 ) / 24 ), (int)( ( u->y1 + u->y2 ) / 24 ) ) ) ) { return false; }
    }
    if ( d > 0.4 && hr( b, 700 + f, i ) > 1.25 - d * 0.9 ) { return false; }
    int c = u->color;
    *mat = c == 54 ? HM_PAINT5 : ( c == 41 || c == 42 || c == 58 ) ? HM_WOOD : HM_FRAME;
    if ( hr( b, 710 + f, i ) < d * 1.3 ) { *mat = HM_CHAR; }
    return true;
}

// -- what a room has: walls, a ceiling, a lamp under it (the same decisions as the shell: damage thresholds from the hash) -----------------------------------------------
static bool r_walls( const mb_t* b, int f, int i ) {            // the wall layers of room i of floor f are there
    if ( f == 2 ) { return true; }
    if ( f == 0 ) { return b->stage <= 3; }
    return b->stage <= 2 && b->d < 0.55 + 0.4 * hr( b, 6000 + i, 1 );
}
static bool r_ceil( const mb_t* b, int f, int i ) {             // its ceiling is there
    if ( f == 2 ) { return true; }
    if ( f == 0 ) { return b->stage <= 3 && b->d < 0.35 + 0.4 * hr( b, 5000 + i, 1 ); }
    return b->stage <= 2 && b->d < 0.35 + 0.4 * hr( b, 7000 + i, 1 );
}
static double r_zc( const house_t* h, int f ) { return f == 0 ? h->flz[1] - 3 : f == 2 ? h->flz[0] : h->flz[1] + ( h->flz[1] > 33 ? 27 : 26 ); }
// where the lamp under the ceiling hangs: the middle of the room, beside the stairwell in the hall and the cellar corridor
static void r_lamppos( const house_t* h, int f, int i, double* x, double* y ) {
    const hroom_t* r = &h->rm[f][i];
    *x = ( r->x1 + r->x2 ) / 2; *y = ( r->y1 + r->y2 ) / 2;
    if ( *x > h->sx1 - 1.5 && *x < h->sx2 + 1.5 && *y > h->sy1 - 1.5 && *y < h->sy2 + 1.5 && ( r->type == 1 || r->type == 12 ) ) {
        double xl = ( r->x1 + h->sx1 ) / 2, xr = ( h->sx2 + r->x2 ) / 2;
        *x = ( h->sx1 - r->x1 ) > ( r->x2 - h->sx2 ) ? xl : xr;
    }
}

// the lamps of the house (the shades' middles, four numbers each: x, y, z in dm of the house's frame and the floor 0 / 1 / 2: the ones of the furniture, then one under each ceiling): the ones of the furniture that is there and not charred at
// the stage (the same decisions as the mesh). Returns the count (at most max).
int house_lamps( const house_t* h, int stage, double* out, int max ) {
    static const double dmg[5] = { 0, 0.25, 0.5, 0.75, 1.0 };
    if ( stage < 0 ) { stage = 0; }
    if ( stage > 4 ) { stage = 4; }
    hmesh_t scratch;
    memset( &scratch, 0, sizeof(scratch) );
    mb_t b = { &scratch, h, dmg[stage], stage, 1, true };
    int n = 0;
    for ( int f = 0; f <= 1 && n < max; ++f ) {
        for ( int i = 0; i < h->nfu[f] && n < max; ++i ) {
            int mat;
            if ( !furn_present( &b, f, i, &mat ) || mat == HM_CHAR ) { continue; }
            double tmp[4 * 4];
            int tn = 0;
            const hfurn_t* u = &h->fu[f][i];
            int ri_ = furn_room( h, f, u );
            if ( ri_ < 0 ) { continue; }
            int kind = fkind( h->rm[f][ri_].type, u );
            if ( kind != HF_DRESSER && kind != HF_NIGHTSTAND && kind != HF_DESK ) { continue; }
            furn_detail( &b, f, i, h->flz[f], mat, tmp, &tn, 4 );   // (the boxes go to the scratch mesh; the lamps are recorded)
            for ( int k = 0; k < tn && n < max; ++k ) {
                out[4 * n] = tmp[4 * k]; out[4 * n + 1] = tmp[4 * k + 1]; out[4 * n + 2] = tmp[4 * k + 2]; out[4 * n + 3] = f;
                ++n;
            }
        }
    }
    for ( int f = 0; f <= 2 && n < max; ++f ) {                                                // the lamps under the ceilings
        for ( int i = 0; i < h->nrm[f] && n < max; ++i ) {
            if ( !r_ceil( &b, f, i ) ) { continue; }
            double x, y;
            r_lamppos( h, f, i, &x, &y );
            out[4 * n] = x; out[4 * n + 1] = y; out[4 * n + 2] = r_zc( h, f ) - 3.0; out[4 * n + 3] = f;
            ++n;
        }
    }
    house_mesh_free( &scratch );
    return n;
}

// the painted window of a room layer: the frame and the glass a little in front of the layer
static void iwindows( mb_t* b, int f ) {
    const house_t* h = b->h;
    if ( b->stage >= 3 ) { return; }
    for ( int i = 0; i < h->nwin; ++i ) {
        const hwin_t* w = &h->win[i];
        if ( w->floor != f || w->kind == 2 || w->kind == 3 || w->kind == 4 ) { continue; }      // (the garage door is the game's since 2026-12-03: it opens)
        int side, mat = HM_GLASS;
        double plane;
        switch ( w->side ) {
            case 0: side = 0; plane = HOUSE_TW; break;
            case 1: side = 1; plane = h->dy - HOUSE_TW; break;
            case 2: side = 2; plane = HOUSE_TW; break;
            case 3: side = 3; plane = h->lx - HOUSE_TW; break;
            case 4: side = 0; plane = HOUSE_TW; break;
            case 5: side = 3; plane = h->lx + h->ai; break;
            case 6: side = 1; plane = h->ay; break;
            case 7: side = 2; plane = h->exx1; break;
            case 8: side = 3; plane = h->exx2; break;
            default: side = 1; plane = h->dy + h->exy; break;
        }
        if ( w->side == 1 && h->type == 5 && w->pos + w->w / 2 > h->exx1 - 4 && w->pos - w->w / 2 < h->exx2 + 4 ) { continue; }
        double z1 = h->flz[f] + w->sill, z2 = h->flz[f] + w->head, c1 = w->pos - w->w / 2, c2 = w->pos + w->w / 2;
        if ( w->kind == 5 && win_hole( h, w ) ) { continue; }                  // (the bay window: an open alcove, its glass is in the outside mesh)
        if ( win_hole( h, w ) ) {                                              // a hole in the layer (ilayer): the frame picture over it and a rim round it (owner, 2026-12-03)
            wface( b, side, plane, c1 - 0.8, c1, z1 - 0.8, z2 + 0.8, HM_FRAME, -0.15 ); wface( b, side, plane, c2, c2 + 0.8, z1 - 0.8, z2 + 0.8, HM_FRAME, -0.15 );
            wface( b, side, plane, c1, c2, z1 - 0.8, z1, HM_FRAME, -0.15 ); wface( b, side, plane, c1, c2, z2, z2 + 0.8, HM_FRAME, -0.15 );
            b->glasshole = true; wface( b, side, plane, c1, c2, z1, z2, mat, -0.25 ); b->glasshole = false;
            continue;
        }
        if ( w->kind != 4 ) { wface( b, side, plane, c1 - 0.8, c2 + 0.8, z1 - 0.8, z2 + 0.8, HM_FRAME, -0.15 ); }
        wface( b, side, plane, c1, c2, z1, z2, mat, -0.25 );
    }
}

// -- the outer doors, and what hangs on the walls ------------------------------------------------------------------------------------------------------------------------
// the outer doors of the ground floor (the front door, the doors to the garage and the extension, and since 2026-12-03 the garage door), 4 numbers each: side (0 south, 1 north, 3 east;
// the garage door is on the south front: 0), position along the wall and width in dm, kind (2 front door, 3 door to an annex, 4 the garage door); the count (at most max)
int house_doors( const house_t* h, double* out, int max ) {
    int n = 0;
    for ( int i = 0; i < h->nwin && n < max; ++i ) {
        const hwin_t* w = &h->win[i];
        if ( w->floor != 0 || ( w->kind != 2 && w->kind != 3 && w->kind != 4 ) || ( w->side != 0 && w->side != 1 && w->side != 3 && w->side != 4 ) ) { continue; }
        out[4 * n] = w->side == 4 ? 0 : w->side; out[4 * n + 1] = w->pos; out[4 * n + 2] = w->w; out[4 * n + 3] = w->kind;
        ++n;
    }
    return n;
}

// a box on a wall of a room (side 0: the wall at the room's y1, 1: at y2, 2: at x1, 3: at x2), from the plane a1 .. a2 along it, the depth dep0 .. dep1 into the room
static void dbox( mb_t* b, int side, double plane, double a1, double a2, double z1, double z2, double dep0, double dep1, int mat ) {
    switch ( side ) {
        case 0: hbox( b, a1, plane + dep0, z1, a2, plane + dep1, z2, mat, true ); break;
        case 1: hbox( b, a1, plane - dep1, z1, a2, plane - dep0, z2, mat, true ); break;
        case 2: hbox( b, plane + dep0, a1, z1, plane + dep1, a2, z2, mat, true ); break;
        default: hbox( b, plane - dep1, a1, z1, plane - dep0, a2, z2, mat, true ); break;
    }
}

// the height of a piece of furniture against a wall (what a picture must clear)
static double fkind_h( int k, double simple ) {
    switch ( k ) {
        case HF_WARDROBE: return 18; case HF_SHELF: return 20; case HF_WALLUNIT: return 14; case HF_COATS: return 22; case HF_FRIDGE: return 16; case HF_BED: return 10;
        case HF_DESK: case HF_DRESSER: case HF_BASIN: case HF_COUNTER: return 12.5;
        default: return simple + 1.0;
    }
}

// the window of a wall: the side of the room it belongs to and the plane (as in iwindows), -1 when it is not drawn
static int win_side( const house_t* h, const hwin_t* w, double* plane ) {
    switch ( w->side ) {
        case 0: *plane = HOUSE_TW; return 0;
        case 1: *plane = h->dy - HOUSE_TW; return 1;
        case 2: *plane = HOUSE_TW; return 2;
        case 3: *plane = h->lx - HOUSE_TW; return 3;
        case 4: *plane = HOUSE_TW; return 0;
        case 5: *plane = h->lx + h->ai; return 3;
        case 6: *plane = h->ay; return 1;
        case 7: *plane = h->exx1; return 2;
        case 8: *plane = h->exx2; return 3;
        case 9: *plane = h->dy + h->exy; return 1;
        default: return -1;
    }
}

// whether the window w is in the wall `side` of room r
static bool win_in_room( const house_t* h, const hwin_t* w, const hroom_t* r ) {
    double pl;
    int sd = win_side( h, w, &pl );
    if ( sd < 0 || w->kind == 4 || w->kind == 5 ) { return false; }
    double edge = sd == 0 ? r->y1 : sd == 1 ? r->y2 : sd == 2 ? r->x1 : r->x2;
    if ( fabs( edge - pl ) > 1.3 ) { return false; }
    double a1 = sd < 2 ? r->x1 : r->y1, a2 = sd < 2 ? r->x2 : r->y2;
    return w->pos > a1 && w->pos < a2;
}

// a wall rectangle with a picture over it: u, v at the corners (c1, z1) and (c2, z2); the picture is the material's (M3D HOUSEPIC)
static void irect_uv( mb_t* b, int axis, double pl, double c1, double c2, double z1, double z2, int mat, double u1, double u2, double v1, double v2 ) {
    if ( c2 <= c1 + 0.001 || z2 <= z1 + 0.001 ) { return; }
    double p[4][3], uv[4][2] = { { u1, v1 }, { u2, v1 }, { u2, v2 }, { u1, v2 } };
    for ( int k = 0; k < 4; ++k ) {
        double c = k == 0 || k == 3 ? c1 : c2, z = k < 2 ? z1 : z2;
        if ( axis == 0 ) { p[k][0] = pl; p[k][1] = c; } else { p[k][0] = c; p[k][1] = pl; }
        p[k][2] = z;
    }
    if ( axis == 0 ) { quadu( b, p, uv, 1, 0, 0, mat ); } else { quadu( b, p, uv, 0, 1, 0, mat ); }
}

// wallpaper over a wall of room: the plane pl (the layer's plane, the paper lies a hair in front), doorways and (owner, 2026-12-03) the windows one looks through left out, the picture
// repeats every T dm
static void iwallpaper( mb_t* b, int f, int axis, double pl, double off, double a1, double a2, double z1, double z2, int mat, double T ) {
    hrect_t hl[24], rc[96];
    int nh = ilayer_holes( b->h, f, axis, pl, a1, a2, z1, hl );
    for ( int i = 0; i < b->h->nwin && nh < 24; ++i ) {                     // (and the painted windows with their frames: the paper 0.1 dm behind them flickered, owner 2026-12-04)
        const hwin_t* w = &b->h->win[i];
        if ( w->floor != f || ( w->kind != 0 && w->kind != 1 ) || win_hole( b->h, w ) ) { continue; }
        double wp;
        int sd = win_side( b->h, w, &wp );
        if ( sd < 0 || axis != ( sd < 2 ? 1 : 0 ) || fabs( pl - wp ) >= 1.3 ) { continue; }
        hl[nh].c1 = w->pos - w->w / 2 - 0.8; hl[nh].c2 = w->pos + w->w / 2 + 0.8; hl[nh].z1 = b->h->flz[f] + w->sill - 0.8; hl[nh].z2 = b->h->flz[f] + w->head + 0.8; ++nh;
    }
    int n = rect_cut( a1, a2, z1, z2, hl, nh, rc, 96 );
    for ( int i = 0; i < n; ++i ) {
        irect_uv( b, axis, pl + off, rc[i].c1, rc[i].c2, rc[i].z1, rc[i].z2, mat, ( rc[i].c1 - a1 ) / T, ( rc[i].c2 - a1 ) / T, ( z2 - rc[i].z1 ) / T, ( z2 - rc[i].z2 ) / T );
    }
}

// wallpaper, curtains at the windows, pictures on the walls, the lamp under the ceiling: what makes a room look lived in; made with the detailed furniture of the room (part 4)
static void idecor( mb_t* b, int f, int i ) {
    const house_t* h = b->h;
    const hroom_t* r = &h->rm[f][i];
    const double d = b->d, z0 = h->flz[f], zc = r_zc( h, f );
    const int salt = f * 32 + i;
    if ( r_ceil( b, f, i ) ) {                                                                  // the lamp: a cord and a shade (a bare bulb in the cellar)
        double x, y;
        r_lamppos( h, f, i, &x, &y );
        if ( f == 2 ) {
            hbox( b, x - 0.12, y - 0.12, zc - 1.6, x + 0.12, y + 0.12, zc, HM_CHAR, true );
            hbox( b, x - 0.35, y - 0.35, zc - 2.6, x + 0.35, y + 0.35, zc - 1.6, HM_PAINT5, true );
        } else {
            hbox( b, x - 0.1, y - 0.1, zc - 2.2, x + 0.1, y + 0.1, zc, HM_CHAR, true );
            hbox( b, x - 1.3, y - 1.3, zc - 3.8, x + 1.3, y + 1.3, zc - 2.2, HM_PAINT5, true );
        }
    }
    if ( !r_walls( b, f, i ) ) { return; }
    const double wallp[4] = { r->y1, r->y2, r->x1, r->x2 };
    // curtains
    if ( f < 2 ) {
        for ( int wi = 0; wi < h->nwin; ++wi ) {
            const hwin_t* w = &h->win[wi];
            if ( w->floor != f || !win_in_room( h, w, r ) ) { continue; }
            if ( !( hr( b, 8400 + salt * 40 + wi, 1 ) > d * 1.1 ) ) { continue; }
            double pl = 0;
            int sd = win_side( h, w, &pl );
            int fab = HM_PAINT0 + (int) floor( hr( b, 8300 + salt, 3 ) * 6 ) % 6;
            if ( hr( b, 8500 + salt * 40 + wi, 1 ) < d * 1.3 ) { fab = HM_CHAR; }
            double zb = w->kind == 1 ? z0 + 0.4 : z0 + w->sill - 3.0, zt = z0 + w->head + 2.0, hw = w->w / 2;
            dbox( b, sd, pl, w->pos - hw - 1.4, w->pos - hw + 0.8, zb, zt, 0.3, 0.9, fab );
            dbox( b, sd, pl, w->pos + hw - 0.8, w->pos + hw + 1.4, zb, zt, 0.3, 0.9, fab );
            dbox( b, sd, pl, w->pos - hw - 1.8, w->pos + hw + 1.8, zt, zt + 0.7, 0.25, 1.1, HM_WOOD );
        }
    }
    // wallpaper (owner: "I meant wallpaper"; the designs are his generated pictures, 32 x 32, M3D HOUSEPIC 18 .. 25): over all four walls of the living rooms, bedrooms, the hall, the study and the
    // children's room, doorways left out
    if ( ( r->type == 1 || r->type == 3 || r->type == 4 || r->type == 6 || r->type == 7 || r->type == 8 ) && hr( b, 9700 + salt, 1 ) < 0.8 && hr( b, 9710 + salt, 1 ) > d * 1.2 ) {
        int wp = HM_WALL0 + (int) floor( hr( b, 9720 + salt, 1 ) * HM_NWALL ) % HM_NWALL;
        for ( int sd = 0; sd < 4; ++sd ) {
            double a1 = sd < 2 ? r->x1 : r->y1, a2 = sd < 2 ? r->x2 : r->y2;
            iwallpaper( b, f, sd < 2 ? 1 : 0, wallp[sd], sd == 0 || sd == 2 ? 0.04 : -0.04, a1, a2, z0, zc - 0.3, wp, 9.0 );
        }
    }
    // pictures, at most one on each wall
    for ( int sd = 0; sd < 4; ++sd ) {
        double a1 = sd < 2 ? r->x1 : r->y1, a2 = sd < 2 ? r->x2 : r->y2, len = a2 - a1;
        double pl = wallp[sd];
        double pr = r->type == 13 || r->type == 12 ? 0.2 : r->type == 2 || r->type == 9 ? 0.35 : 0.6;
        if ( !( hr( b, 8600 + salt * 8 + sd, 1 ) < pr ) || !( hr( b, 8700 + salt * 8 + sd, 1 ) > d * 1.2 ) ) { continue; }
        double W = 4.0 + hr( b, 8900 + salt * 8 + sd, 1 ) * 2.5, H = W, zb = z0 + 13.5;
        if ( W + 6 > len ) { continue; }
        ihole_t hl[12];
        int nh = iholes( h, f, sd < 2 ? 1 : 0, pl, a1, a2, hl, 12 );
        for ( int t = 0; t < 5; ++t ) {                                                         // five tries at a free place along the wall
            double c = a1 + 3 + W / 2 + hr( b, 9000 + salt * 64 + sd * 8 + t, 1 ) * ( len - 6 - W );
            double c1 = c - W / 2, c2 = c + W / 2;
            bool bad = false;
            for ( int k = 0; k < nh; ++k ) { if ( hl[k].c2 + 1.2 > c1 && hl[k].c1 - 1.2 < c2 ) { bad = true; } }
            for ( int wi = 0; wi < h->nwin && !bad; ++wi ) {
                const hwin_t* w = &h->win[wi];
                double wp;
                int ws = win_side( h, w, &wp );
                if ( w->floor == f && ws == sd && fabs( wp - pl ) < 1.3 && w->pos + w->w / 2 + 2.8 > c1 && w->pos - w->w / 2 - 2.8 < c2 ) { bad = true; }
            }
            if ( !bad && ( ( sd < 2 && c2 > h->sx1 - 1.5 && c1 < h->sx2 + 1.5 && fabs( pl - h->sy1 ) < 40 && pl > h->sy1 - 1.5 && pl < h->sy2 + 1.5 ) ||
                           ( sd >= 2 && c2 > h->sy1 - 1.5 && c1 < h->sy2 + 1.5 && ( fabs( pl - h->sx1 ) < 1.5 || fabs( pl - h->sx2 ) < 1.5 ) ) ) ) { bad = true; }
            for ( int k = 0; k < h->nfu[f] && !bad; ++k ) {
                const hfurn_t* u = &h->fu[f][k];
                double near_ = sd == 0 ? u->y1 - pl : sd == 1 ? pl - u->y2 : sd == 2 ? u->x1 - pl : pl - u->x2;
                double ua = sd < 2 ? u->x1 : u->y1, ub = sd < 2 ? u->x2 : u->y2;
                if ( near_ > 1.6 || near_ < -0.6 || ub + 0.5 < c1 || ua - 0.5 > c2 ) { continue; }
                int fr = furn_room( h, f, u );
                int kd = fr >= 0 ? fkind( h->rm[f][fr].type, u ) : 0;
                if ( z0 + fkind_h( kd, ifuh( u->x2 - u->x1, u->y2 - u->y1, u->color ) ) > zb ) { bad = true; }
            }
            if ( bad ) { continue; }
            int art = HM_ART0 + (int) floor( hr( b, 9300 + salt * 8 + sd, 1 ) * HM_NART ) % HM_NART;
            if ( hr( b, 9600 + salt * 8 + sd, 1 ) < d * 1.2 ) { art = HM_CHAR; }
            double pq = pl + ( sd == 0 || sd == 2 ? 0.33 : -0.33 );
            dbox( b, sd, pl, c1 - 0.25, c2 + 0.25, zb - 0.25, zb + H + 0.25, 0.02, 0.3, HM_WOOD );              // the frame behind the picture
            bool rv = sd == 0 || sd == 3;                                                                         // (u runs to the right as the viewer sees it)
            irect_uv( b, sd < 2 ? 1 : 0, pq, c1, c2, zb, zb + H, art, rv ? 1.0 : 0.0, rv ? 0.0 : 1.0, 1.0, 0.0 );
            break;
        }
    }
}

// the finds in a house (owner, 2026-11-29): 3 .. 6 places on the floors of its rooms, the cellars included, each 5 numbers: x, y, z (dm of the house's frame), the floor and the
// number k of the find (the game decides from the house's seed and k what lies there). A place is free floor: not near furniture, the stairs or a doorway, and the room has its floor
// at the stage.
int house_finds( const house_t* h, int stage, double* out, int max ) {
    static const double dmg[5] = { 0, 0.25, 0.5, 0.75, 1.0 };
    if ( stage < 0 ) { stage = 0; }
    if ( stage > 4 ) { stage = 4; }
    hmesh_t scratch;
    memset( &scratch, 0, sizeof(scratch) );
    mb_t b = { &scratch, h, dmg[stage], stage, 1, true };
    int nr = h->nrm[0] + h->nrm[1] + h->nrm[2], want = 3 + (int) floor( hr( &b, 9900, 1 ) * 4 ), n = 0;
    for ( int k = 0; k < want && n < max && nr > 0; ++k ) {
        for ( int a = 0; a < 8; ++a ) {                                                         // eight tries at a room, and in it
            int idx = (int) floor( hr( &b, 9910 + k * 16 + a, 1 ) * nr ) % nr, f = 0;
            if ( k % 3 == 2 && h->nrm[2] > 0 ) { idx = h->nrm[0] + h->nrm[1] + (int) floor( hr( &b, 9910 + k * 16 + a, 2 ) * h->nrm[2] ) % h->nrm[2]; }   // (every third find lies in the cellar)
            int i = idx;
            while ( f < 2 && i >= h->nrm[f] ) { i -= h->nrm[f]; ++f; }
            if ( f == 1 && !( stage <= 3 && b.d < 0.55 + 0.4 * hr( &b, 6000 + i, 1 ) ) ) { continue; }
            const hroom_t* r = &h->rm[f][i];
            if ( r->x2 - r->x1 < 8 || r->y2 - r->y1 < 8 ) { continue; }
            bool placed = false;
            for ( int t = 0; t < 24 && !placed; ++t ) {
                double x = r->x1 + 3.5 + hr( &b, 9950 + k * 64 + a * 8 + t % 8, 3 + t / 8 ) * ( r->x2 - r->x1 - 7 );
                double y = r->y1 + 3.5 + hr( &b, 9950 + k * 64 + a * 8 + t % 8, 6 + t / 8 ) * ( r->y2 - r->y1 - 7 );
                bool bad = x > h->sx1 - 3 && x < h->sx2 + 3 && y > h->sy1 - 3 && y < h->sy2 + 3;
                for ( int q = 0; q < h->nfu[f] && !bad; ++q ) {
                    const hfurn_t* u = &h->fu[f][q];
                    if ( x > u->x1 - 3 && x < u->x2 + 3 && y > u->y1 - 3 && y < u->y2 + 3 ) { bad = true; }
                }
                for ( int q = 0; q < h->ndor[f] && !bad; ++q ) {
                    const hdoor_t* dd = &h->dor[f][q];
                    if ( fabs( x - dd->x ) < 4 && fabs( y - dd->y ) < 4 ) { bad = true; }
                }
                for ( int q = 0; q < h->nwin && !bad; ++q ) {
                    const hwin_t* w = &h->win[q];
                    if ( w->floor == f && ( w->kind == 2 || w->kind == 3 ) && fabs( x - ( w->side == 3 ? h->lx : w->pos ) ) < 5 && fabs( y - ( w->side == 0 ? 0 : w->side == 1 ? h->dy : w->pos ) ) < 5 ) { bad = true; }
                }
                if ( bad ) { continue; }
                out[5 * n] = x; out[5 * n + 1] = y; out[5 * n + 2] = h->flz[f]; out[5 * n + 3] = f; out[5 * n + 4] = k;
                ++n; placed = true;
            }
            if ( placed ) { break; }
        }
    }
    house_mesh_free( &scratch );
    return n;
}

int house_nrooms( const house_t* h ) { return h->nrm[0] + h->nrm[1] + h->nrm[2]; }

// the room k (the rooms of the ground floor, then the upper floor, then the cellar): its floor 0 .. 2, or -1
int house_room_floor( const house_t* h, int k ) {
    if ( k < 0 ) { return -1; }
    for ( int f = 0; f < 3; ++f ) { if ( k < h->nrm[f] ) { return f; } k -= h->nrm[f]; }
    return -1;
}

// the distance (dm) of the point (x, y) from the footprint of room k (0 inside), or 1e9 without such a room
double house_room_dist( const house_t* h, int k, double x, double y ) {
    int f = house_room_floor( h, k );
    if ( f < 0 ) { return 1.0e9; }
    for ( int q = 0; q < f; ++q ) { k -= h->nrm[q]; }
    const hroom_t* r = &h->rm[f][k];
    double dx = fmax( fmax( r->x1 - x, x - r->x2 ), 0.0 ), dy = fmax( fmax( r->y1 - y, y - r->y2 ), 0.0 );
    return hypot( dx, dy );
}

bool house_mesh_inside( const house_t* h, int stage, hmesh_t* m ) { return house_mesh_inside_part( h, stage, 0, 0, m ); }

// part 0: everything (the shell and the simple furniture), 1: the shell (walls, floors, ceilings, stairs, doors) without furniture, 2: all furniture as simple boxes (the collision), 3: the
// simple furniture of room `room`, 4: the detailed furniture of room `room`
bool house_mesh_inside_part( const house_t* h, int stage, int part, int room, hmesh_t* m ) {
    static const double dmg[5] = { 0, 0.25, 0.5, 0.75, 1.0 };
    const bool doshell = part == 0 || part == 1, dofurn = part != 1;
    memset( m, 0, sizeof(*m) );
    if ( stage < 0 ) { stage = 0; }
    if ( stage > 4 ) { stage = 4; }
    mb_t b = { m, h, dmg[stage], stage, 1, true };
    double d = b.d;
    {
        m->plaster = (int) floor( hr( &b, 40, 1 ) * 6 );
        if ( m->plaster > 5 ) { m->plaster = 5; }
        m->roofc = (int) floor( hr( &b, 40, 2 ) * 3 );
        if ( m->roofc > 2 ) { m->roofc = 2; }
    }
    const double hole[4] = { h->sx1, h->sy1, h->sx2, h->sy2 };
    const bool cellar = h->nrm[2] > 0;
    for ( int f = 0; f <= ( cellar ? 2 : 1 ); ++f ) {
        double z0 = h->flz[f], zc = f == 0 ? h->flz[1] - 3 : f == 2 ? h->flz[0] : h->flz[1] + ( h->flz[1] > 33 ? 27 : 26 );
        bool layers = f == 0 ? stage <= 3 : f == 2 ? true : stage <= 2;
        for ( int i = 0; doshell && i < h->nrm[f]; ++i ) {
            const hroom_t* r = &h->rm[f][i];
            int pc = r->color - 20;
            if ( pc < 0 ) { pc = 0; }
            if ( pc > 5 ) { pc = 5; }
            bool floorok = f != 1 || d < 0.55 + 0.4 * hr( &b, 6000 + i, 1 );
            bool ceilok = f == 2 ? true : f == 0 ? d < 0.35 + 0.4 * hr( &b, 5000 + i, 1 ) : d < 0.35 + 0.4 * hr( &b, 7000 + i, 1 );
            if ( layers && ( f == 0 || floorok ) ) {
                ilayer( &b, f, 0, r->x1, r->y1, r->y2, z0, zc, HM_PAINT0 + pc );
                ilayer( &b, f, 0, r->x2, r->y1, r->y2, z0, zc, HM_PAINT0 + pc );
                ilayer( &b, f, 1, r->y1, r->x1, r->x2, z0, zc, HM_PAINT0 + pc );
                ilayer( &b, f, 1, r->y2, r->x1, r->x2, z0, zc, HM_PAINT0 + pc );
            }
            // (the hall's floor has the hole of the stairs: upstairs for the stairwell, on the ground floor for the cellar stairs that go down under the stairs up; the cellar's ceiling is a
            // face a little under the ground floor's floor, with the same hole over the corridor)
            bool hh = ( r->type == 1 && ( f == 1 || ( f == 0 && cellar ) ) ) || ( r->type == 12 && f == 2 );
            if ( floorok ) { ifloor( &b, r->x1 - GROW, r->y1 - GROW, r->x2 + GROW, r->y2 + GROW, f != 2 && hh ? hole : 0, z0, f == 2 ? HM_CONCRETE : HM_WOOD, true ); }
            if ( ceilok && layers ) { ifloor( &b, r->x1 - GROW, r->y1 - GROW, r->x2 + GROW, r->y2 + GROW, ( r->type == 1 && f == 0 ) || ( r->type == 12 && f == 2 ) ? hole : 0, f == 2 ? zc - 0.3 : zc, HM_PAINT5, false ); }
        }
        if ( doshell && layers && f <= 1 ) { iwindows( &b, f ); }
        const int roombase = f == 0 ? 0 : f == 1 ? h->nrm[0] : h->nrm[0] + h->nrm[1];
        for ( int i = 0; part == 4 && i < h->nrm[f]; ++i ) { if ( roombase + i == room ) { idecor( &b, f, i ); } }
        for ( int i = 0; dofurn && i < h->nfu[f]; ++i ) {
            const hfurn_t* u = &h->fu[f][i];
            int mat;
            if ( !furn_present( &b, f, i, &mat ) ) { continue; }
            if ( part >= 3 ) {
                int ri_ = furn_room( h, f, u );
                if ( ri_ < 0 || roombase + ri_ != room ) { continue; }
            }
            if ( part == 4 ) { furn_detail( &b, f, i, z0, mat, 0, 0, 0 ); continue; }
            hbox( &b, u->x1, u->y1, z0, u->x2, u->y2, z0 + ifuh( u->x2 - u->x1, u->y2 - u->y1, u->color ), mat, true );
        }
    }
    // the stairs: 16 steps along y from the ground floor to the upper floor
    for ( int i = 0; doshell && i < 16; ++i ) {
        double y1 = h->sy1 + i * ( h->sy2 - h->sy1 ) / 16, y2 = h->sy1 + ( i + 1 ) * ( h->sy2 - h->sy1 ) / 16;
        double zt = h->flz[0] + ( i + 1 ) * ( h->flz[1] - h->flz[0] ) / 16;
        hface( &b, h->sx1, y1, h->sx2, y2, zt, HM_WOOD, true );
        wface( &b, 0, y1, h->sx1, h->sx2, zt - ( h->flz[1] - h->flz[0] ) / 16, zt, HM_WOOD, 0 );
        wface( &b, 2, h->sx1, y1, y2, h->flz[0], zt, HM_WOOD, 0 );
        wface( &b, 3, h->sx2, y1, y2, h->flz[0], zt, HM_WOOD, 0 );
    }
    // the cellar stairs: 16 steps along y from the cellar floor up to the ground floor (the foot at sy1, the top at sy2), under the stairs up; solid sides
    if ( cellar && doshell ) {
        double rd = ( h->flz[0] - h->flz[2] ) / 16;
        for ( int i = 0; i < 16; ++i ) {
            double y1 = h->sy1 + i * ( h->sy2 - h->sy1 ) / 16, y2 = h->sy1 + ( i + 1 ) * ( h->sy2 - h->sy1 ) / 16;
            double zt = h->flz[2] + ( i + 1 ) * rd;
            hface( &b, h->sx1, y1, h->sx2, y2, zt, HM_WOOD, true );
            wface( &b, 0, y1, h->sx1, h->sx2, zt - rd, zt, HM_WOOD, 0 );
            wface( &b, 2, h->sx1, y1, y2, h->flz[2], zt, HM_WOOD, 0 );
            wface( &b, 3, h->sx2, y1, y2, h->flz[2], zt, HM_WOOD, 0 );
        }
        wface( &b, 1, h->sy2, h->sx1, h->sx2, h->flz[2], h->flz[0], HM_WOOD, 0 );       // (the cavity under the stairs is closed at the top end)
    }
    // the stoop in front of the front door: three steps down from the floor into the ground (the ground in front of the door is 3 .. 17 units below the floor), so one can walk in
    for ( int i = 0; doshell && i < h->nwin; ++i ) {
        const hwin_t* w = &h->win[i];
        if ( w->floor != 0 || w->kind != 2 || w->side != 0 ) { continue; }
        for ( int k = 1; k <= 3; ++k ) {
            hbox( &b, w->pos - w->w / 2 - 2, -7.0 * k, -HOUSE_SKIRT, w->pos + w->w / 2 + 2, -7.0 * ( k - 1 ), h->flz[0] - 1.8 * k, HM_CONCRETE, true );
        }
        // the threshold: the ground is cut away inside the outer walls' inner face, so the doorway needs its own floor
        hface( &b, w->pos - w->w / 2, 0, w->pos + w->w / 2, TW + 0.6, h->flz[0], HM_CONCRETE, true );
    }
    // the thresholds of the doors to the garage and the extension (the outer wall is thick, the floors of the rooms stop at its inner face and the annex begins at its outer face)
    for ( int i = 0; i < h->nwin && doshell; ++i ) {
        const hwin_t* w = &h->win[i];
        if ( w->floor != 0 || w->kind != 3 ) { continue; }
        if ( w->side == 3 ) { hface( &b, h->lx - TW - 0.6, w->pos - w->w / 2, h->lx + 0.6, w->pos + w->w / 2, h->flz[0], HM_CONCRETE, true ); }
        if ( w->side == 1 ) { hface( &b, w->pos - w->w / 2, h->dy - TW - 0.6, w->pos + w->w / 2, h->dy + 0.6, h->flz[0], HM_CONCRETE, true ); }
    }
    // the garage door (owner, 2026-12-03: it opens): the threshold through the wall and three wide steps down in front, like the stoop
    const hwin_t* gd = garage_door( h );
    if ( gd != 0 && doshell ) {
        hface( &b, gd->pos - gd->w / 2, 0, gd->pos + gd->w / 2, TW + 0.6, h->flz[0], HM_CONCRETE, true );
        for ( int k = 1; k <= 3; ++k ) {
            hbox( &b, gd->pos - gd->w / 2 - 1, -7.0 * k, -HOUSE_SKIRT, gd->pos + gd->w / 2 + 1, -7.0 * ( k - 1 ) - 0.6, h->flz[0] - 1.8 * k, HM_CONCRETE, true );
        }
    }
    m->w = h->lx * UNIT; m->d = h->dy * UNIT; m->h = ( h->zr + 5 ) * UNIT;
    if ( !b.ok ) { house_mesh_free( m ); return false; }
    return true;
}
