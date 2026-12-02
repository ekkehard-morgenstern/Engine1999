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

#ifndef M3DPRIV_H
#define M3DPRIV_H   1

#include "m3d.h"
#include "house.h"
#include "roadnet.h"

/*
Private to m3d.c and the renderers (m3dsoft.c, later m3dgl.c): the world model and the interface between the model and a renderer. A renderer draws
the model's current state (objects, things, lamps, camera, fog, sky, textures, palette) into a picture; the model keeps everything that behavior
depends on (collision, queries), so it is the same whatever renderer is in use.
*/

typedef struct _m3drend_t {
    const char* name;
    bool argb;                                                    // the picture is 32 bit ARGB (m3d_render32()), not a palette bitmap (m3d_render())
    void* (*create)( m3d_t* m );                                  // the renderer's own state (0: out of memory)
    void  (*destroy)( m3d_t* m, void* rd );
    bool  (*resize)( m3d_t* m, void* rd, int bw, int bh );        // the picture becomes bw x bh (before m->bw / m->bh change); false: out of memory, nothing changed
    void  (*palette)( m3d_t* m, void* rd );                       // m->pal changed
    const void* (*render)( m3d_t* m, void* rd );                  // draws one frame; the picture (m->bw x m->bh pixels: bytes of palette indices, or uint32_t ARGB when `argb`) or 0
    long  (*drawn)( m3d_t* m, void* rd );                         // the number of triangles of the last frame, when the renderer does not count them while drawing (0: m->drawn is kept by render)
    int   (*msaamax)( void );                                     // the most samples of full-scene antialiasing the renderer can do (0 none; the field is 0 for a renderer without)
} m3drend_t;

extern const m3drend_t m3d_soft_renderer;

// -- types ----------------------------------------------------------------------------------------------------------------------

#define NONE_VAL(v)     ( (v) < -1.0e8 )
#define DEG2RAD         0.017453292519943295
#define NEARZ           2.0

typedef struct { double x, y, z; } v3_t;

typedef struct {
    double x, y, z;                         // local coordinates
    double u, v;                            // picture coordinates (texels); GFX_NONE: derived from the face
} mv_t;

typedef struct {
    int a, b, c, tex;
    double u[3], v[3];
} mt_t;

typedef struct {
    bool    used, shown, dirty;
    uint32_t gen;                           // the generation of the mesh: a new number whenever the vertices or triangles change (a moved object keeps it): a renderer that keeps
                                            // the mesh in its own memory (m3dgl.c: a vertex buffer) builds it again only when this differs from the number it saw
    int     flags, light;
    mv_t*   v;  int nv, capv;
    mt_t*   t;  int nt, capt;
    float*  mf;                             // M3D RING with a morph range: the height of every vertex as it was made (mf) and as the coarser ring has it (mc): M3D MORPH blends them by the distance
    float*  mc;
    double  mx0, my0, mx1, my1;             // the rectangle the mesh covers (M3D RING): which vertices can be inside the morph band
    int     msat;                           // -1 new (morphed at once), 0 partly blended, 1 all vertices as made (w = 0), 2 all blended (w = 1)
    double  ma, mb;                         // the distances (Chebyshev, from the camera) where the blend starts (0) and is complete (1)
    int*    mref;                           // not 0: v and t are shared with other objects (M3D INSTANCE); *mref counts the sharers, the last one frees them (copy on write)
    double  scale;                          // the size (1 = as the mesh is; the picture coordinates do not change)
    double  px, py, pz, yaw, cs, sn;
    v3_t*   wv;                             // world coordinates of the vertices (valid when !dirty)
    double  minx, miny, minz, maxx, maxy, maxz;
    double  cx, cy, cz, rad;                // bounding sphere
} obj_t;

typedef struct {
    bool on, trans;
    int  tex, light;
    double x, y, z, w, h;
} thing_t;

typedef struct { int w, h; uint8_t* col; unsigned gen; } tex_t;     // col[ u * h + v ]; gen: counts the times the picture was set (a hardware renderer uploads again when it changed)

typedef struct { double x, y, z, r, amount, dx, dy, dz, cc; bool spot; } lamp_t;     // spot: a cone along (dx,dy,dz) (unit length) with the cosine cc of its half angle

typedef struct { int id, tag; double x1, y1, x2, y2, z1, z2; } zone_t;

typedef struct { bool on; uint64_t seed; double scale, amp, lo, hi, r0, r1; int oct; } mnt_t;      // ridged noise where a slow noise is above lo .. hi

// the ground height function (M3D GROUND, GROUNDFLAT): base + amp * FBM(seed, x / scale, y / scale), times (1 - flatten) for every flat box
typedef struct {
    bool     on;
    uint64_t seed;
    double   scale, amp, base, gain, lac;
    int      oct;
    rnet_t   net;                                                          // the road network (M3D ROADNET): hills keep away from dirt roads, tarred roads cut across everything, lakes and mountains keep away from roads
    mnt_t    mnt[2];                                                                // mountains [0] and hills [1]
    struct { bool on; uint64_t seed; double scale, depth, lo, hi; } lake;           // lakes: the ground sinks by depth where a noise is above lo .. hi
    struct { bool on; double cx, cy, rx, ry, margin; } flat[8];
    struct { bool on; double cx, cy, rx, ry, margin; } quiet;                       // mountains and lakes fade out towards this box
} ground_t;

double m3d_ground_eval( const ground_t* g, double x, double y );         // the ground function without an M3D object (used by world.c)
void   m3d_ground_sync_roads( ground_t* g );
struct _world;
const ground_t* world_ground( const struct _world* w );                // the ground function of a static world (world.c): the same layers, for the ground jobs                            // after the mountain layer or the road network changed

// M3D SUN: terrain cells get a picture shaded by their slope. A shaded picture is made from the cell's own picture t (palette indices mapped to the nearest
// darker color) and has the number t + k * stride for the shade step k = 1 .. steps - 1; lvl[n] is that k for a picture the engine made (0: not made), src[n] the t.
typedef struct {
    bool     on;
    double   lx, ly, lz, ambient;           // the direction to the sun (unit vector, lz > 0) and the brightness of the darkest step (0 .. 1)
    int      steps, stride;
    uint16_t src[M3D_MAXTEX];
    uint8_t  lvl[M3D_MAXTEX];
} sun_t;

// M3D RINGPIC: the pictures and thresholds of the ground jobs (M3D RING)
typedef struct {
    int    water, rock, grass, tar, tarfar, mud, meadow, field, forest, dirt;
    int    bark, leaf[3];                   // the pictures of the trees (M3D TREEPIC)
    bool   posts;                           // reflector posts beside the tarred roads (M3D POSTPIC): the post, the white and the red reflector
    int    post[3];
    bool   bales;                           // hay bales in the fields (the 4th argument of M3D POSTPIC)
    int    bale;
    bool   houses;                          // settlements along the tarred roads (set by M3D HOUSEPIC): the pictures of the materials (-1: a plain colour) and the sizes of those that are pictures
    int    hpic[HOUSE_PICSLOTS], hpw[HOUSE_PICSLOTS], hph[HOUSE_PICSLOTS];
    double level, rockh;                    // the water level and the height above which ground is rock
} ringpic_t;

struct _tjobs;                              // the asynchronous ground jobs and their worker thread (m3d.c)

// the sky's bodies and stars (M3D SKYBODY, M3D STAR, M3D STARS; drawn after the sky picture and before the world, not darkened by the daylight)
#define M3D_MAXBODIES   8
#define M3D_MAXSTARS    1024
typedef struct {
    bool   on, lit;                         // lit: a light direction was given (the side away from it is the dark colour, or not drawn)
    double x, y, z;                         // the direction from the eye (unit; the world's x east, y north, z up)
    double rad, halo;                       // the radius in degrees; the halo's radius in radii (0 or > 1: a ring mixed half and half with the colour)
    double lx, ly, lz;                      // the direction toward the light (unit)
    int    col, dark;                       // palette indices of the lit and the dark side (dark -1: not drawn)
} skybody_t;
// one thing to draw on the sky: a disc at a place of the picture (shared by both renderers, m3d_sky_sprites())
typedef struct {
    double sx, sy, rpx, halo;               // the middle in pixels (x right, y down), the radius in pixels, the halo in radii (0: none)
    double lx, ly, lz;                      // the light in the disc's own frame (x right, y up, z toward the eye); (0, 0, 1) fully lit
    int    col, dark;
} skyspr_t;

struct _m3d_t {
    tex_t*   texs;
    obj_t*   objs;     int nobjs;
    thing_t* things;
    lamp_t   lamps[M3D_MAXLAMPS];
    zone_t*  zones;    int nzones;
    double   pbox[4][7];                    // M3D PASSBOX: boxes (x1, y1, z1, x2, y2, z2, angle) in which solid surfaces do not push a body (x2 <= x1: off); the box is turned by the angle (degrees) about its middle
    uint32_t pal[256];
    bool     havepal;
    int      vx, vy, vw, vh, scale, bw, bh;
    double   fov, fog, far;
    void*    hcache;  int hc_ty;  int64_t hc_sd;   // the house of the last M3D HOUSEINT (the generator runs once for the parts of one house)
    double   hsite2[19];                    // the same for M3D("HOUSESITE",20): the nearest footprint (read with k = 20 + the number; the stairs' search of the game keeps hsite)
    double   hsite[19];                     // M3D("HOUSESITE"): the house found by the last search
    double   ambient;                       // M3D AMBIENT: the daylight, a factor 0 .. 1 on every object's light (not those with M3D_OF_GLOW), the things' and the sky's
    double   fogstart;                      // M3D FOG d,haze,start: nothing before this distance (the fog is the quadratic part from start to d)
    int      msaa;                          // M3D MSAA: the samples of full-scene antialiasing wanted (0 or 2 .. 16), used by the hardware renderer
    int      hazecol;                       // M3D FOG d, haze: the palette index the fog fades to (-1: the fog darkens)
    const m3drend_t* hw;                       // the hardware renderer the host offered, or 0
    const m3drend_t* rend;  void* rdata;       // the renderer in use (m3dsoft.c: the software one)
    int      skytex;  double skyrep, skyshift, skyturn;     // skyturn: M3D SKY's 4th number, the picture turned by that many degrees
    skybody_t body[M3D_MAXBODIES];
    float    star[M3D_MAXSTARS][4];         // M3D STAR: the unit vector in the frame of the celestial equator (x to right ascension 0 h, z to the north pole), the magnitude (>= 90: none)
    int      nstar;                         // one above the highest star set
    double   slat, slst, slevel;            // M3D STARS: the latitude and the local sidereal time (degrees) that turn the stars, their brightness 0 .. 1 (0: none)
    int      sramp, scov1, scov2;           // the palette index of the darkest of 16 star shades; the sky picture's indices scov1 .. scov2 cover the stars and bodies (clouds; -1: none)
    // the player
    double   x, y, z, yaw, pitch, roll, lift;
    double   radius, height, eye, step;
    int      hit;
    // the last shot
    int      shotkind, shotobj;
    double   shotdist, shotx, shoty, shotz;
    int      drawn;
    double   smallpx;  bool nearsort, occlude;            // M3D CULL: objects below smallpx pixels are skipped; opaque objects are drawn nearest first
    int      hpic[HOUSE_PICSLOTS];                         // M3D HOUSEPIC: the pictures of the materials of M3D HOUSE (-1: the plain palette colour)
    int      cull[8];                         // the counts of the last frame (M3D("CULL", k))
    // frame scratch
    int*     order;  double* odist;
    ground_t gnd;
    sun_t    sun;
    ringpic_t rpic;
    struct _tjobs* jobs;
    struct _wl*    wl;                      // the static world's tiles (M3D WORLDOPEN, m3d.c)
    struct _wmake* wmake;                   // the world being made in the background (M3D WORLDMAKE)
    double   mlx, mly;                      // the camera of the last M3D MORPH
    bool     mvalid, mpass;          // mpass: a morph pass is going over the objects (m3d_morph(), a third of them per call), mpos how far
    int      mpos;
    int*     ul;  int nul;  bool ulok;      // the numbers of the objects in use (m3d_used())
    int      top;                           // one above the highest object number in use (the loops stop there)
    unsigned presepoch;                     // counts the times a picture number got or lost its picture (the renderer's kept meshes group the triangles by that)
};

// the discs of the sky bodies and stars for a camera (eye frame r, up, fw; f, cx, cy in pixels of a W x H picture); the count (at most max)
int m3d_sky_sprites( const m3d_t* m, double f, double cx, double cy, v3_t r, v3_t up, v3_t fw, int W, int H, skyspr_t* out, int max );

// the palette index nearest to color i of the palette darkened to 'scale' (0 .. 1); used by the software color map and by the shaded terrain pictures
int m3d_shade_index( const uint32_t* argb, int i, double scale );
// the palette index (1 .. 255) nearest to the color (r, g, b: 0 .. 255) with the weights of the shading; used by the fog's haze table
int m3d_nearest_rgb( const uint32_t* argb, double r, double g, double b );

// the numbers of the objects that are in use, ascending: the loops over all objects run over these (a world of 300 chunks has some 1500 objects in a table of 28000 numbers)
const int* m3d_used( m3d_t* m, int* n );

// -- shared helpers -------------------------------------------------------------------------------------------------------------

void m3d_soft_set_simd( int on );                                  // m3dsoft.c: the span kernel of the software rasteriser: 1 vectors, 0 scalar twin (same bits), -1 by the environment

static inline int imod( int a, int n ) {
    int r = a % n;
    return r < 0 ? r + n : r;
}

static inline int iclamp( int v, int lo, int hi ) {
    return v < lo ? lo : v > hi ? hi : v;
}

static inline double eye_z( const m3d_t* m ) {
    return m->z + m->eye;
}

static inline const tex_t* tex_get( const m3d_t* m, int n ) {
    return n >= 0 && n < M3D_MAXTEX && m->texs[n].col != 0 ? &m->texs[n] : 0;
}

static inline v3_t vsub( v3_t a, v3_t b ) { v3_t r = { a.x - b.x, a.y - b.y, a.z - b.z }; return r; }
static inline v3_t vadd( v3_t a, v3_t b ) { v3_t r = { a.x + b.x, a.y + b.y, a.z + b.z }; return r; }
static inline v3_t vmul( v3_t a, double s ) { v3_t r = { a.x * s, a.y * s, a.z * s }; return r; }
static inline double vdot( v3_t a, v3_t b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3_t vcross( v3_t a, v3_t b ) { v3_t r = { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; return r; }

void m3d_obj_update( obj_t* o );                                  // world coordinates of the vertices, bounds (m3d.c)

#endif
