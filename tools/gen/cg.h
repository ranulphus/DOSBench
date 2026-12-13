/* cg.h - canyongen's pieces (tools/gen/canyongen.c): GCANY's content made on the host and written to GCANY.PAK
 * (src/glbench/gcany.h has the pack's layout and what the test shares). All of it is ours and CC0.
 *
 *   cgterrain.c  the heightfield (the plateau, the canyon carved along the river, mesas and buttes), its meshes
 *                (an error-driven right-triangle network, chunked, two levels of detail), the far ring
 *   cgbake.c     the light: the sun's shadows (the heightfield and every caster), the sky the ground sees, the
 *                rock's warm bounce; into vertex colours, the plants' light, the ground grid for the test
 *   cgpaint.c    the textures, painted by code
 *   cgmodel.c    the craft, the train, the hawks; the arch, the hoodoos, the trestle, the ranch
 *   canyongen.c  the layout of the props, the sky, the plants; then the pack */
#ifndef CG_H
#define CG_H
#include "gcany.h"
#include <stdint.h>

#define CG_PI 3.14159265358979f

/* ---- Small maths ---------------------------------------------------------------------------------------- */
static inline void v3(float *r, float x, float y, float z) { r[0] = x; r[1] = y; r[2] = z; }
static inline float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void  cross3(float *r, const float *a, const float *b);
float norm3(float *v);
float clampf(float v, float lo, float hi);
float lerpf(float a, float b, float t);
float smooth01(float t);
uint32_t hash32(uint32_t x);
float hashf(uint32_t a, uint32_t b);    /* 0..1, repeatable */
float vnoise(float x, float y, int cells, uint32_t seed);   /* tiling value noise, 0..1, over `cells` lattice cells */
float fbm(float x, float y, int octaves, uint32_t seed);    /* non-tiling value noise, about 0..1 (x, y in cells) */
float vnoise1(float x, uint32_t seed);  /* 1-D value noise, 0..1 */
typedef struct rng { uint32_t s; } rng;
uint32_t rng_u32(rng *r);
float rng_f(rng *r);
float rng_range(rng *r, float lo, float hi);
int   rng_int(rng *r, int n);
uint32_t rgb_mix(uint32_t a, uint32_t b, float t);
void  rgb_f(uint32_t c, float *out);

#define NSTRIP_MAX 40
/* ---- Batches -------------------------------------------------------------------------------------------- */
typedef struct cvert {
    float p[3], n[3];
    float alb[3];               /* albedo (to be lit by the baker), or the colour itself when lit is set */
    float uv[2];
    uint8_t alpha;
    uint8_t lit;                /* the colour is final (the sky, models: lit by the test) */
    uint8_t pad[2];
    int gi;                     /* the heightfield sample it stands on (its light is the grid's), or -1 */
} cvert;

typedef struct cbatch {
    int cell, mat, lod, part;           /* part: GC_BF_* (a canyon segment's interior, by side), else 0 */
    cvert *v;
    int nv, capv;
    uint16_t *ix;
    int ni, capi;
} cbatch;

extern cbatch *batches;
extern int nbatches;

cbatch *cb_get(int cell, int mat, int lod);
cbatch *cb_get_part(int cell, int mat, int lod, int part);
extern float seg_rims[NSTRIP_MAX][2][4];    /* each canyon segment's rims, south then north (cgterrain.c) */
int  cv(cbatch *b, const float *p, const float *n, const float *alb, float u, float v);
void ctri(cbatch *b, int a, int c, int d);
/* a quad a b c d anticlockwise from its front, its own normal, uv[4][2] */
void cquad(cbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float uv[4][2],
           const float *alb);
/* an atlas rectangle u0 v0 u1 v1 over a quad (p0 bottom left from its front) */
void cquad_r(cbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float *uvr,
             const float *alb);
/* Everything added between occ_begin and occ_end also casts the sun's shadow (cgbake's ray tracer). */
void occ_begin(void);
void occ_end(void);
extern int occ_on;
void occ_tri(const float *a, const float *b, const float *c);

/* Shapes (smooth normals unless said): a box lo..hi (faces bit 0 -x, 1 +x, 2 -y, 3 +y, 4 -z, 5 +z), turned by
 * yaw about y round its middle; a frustum from radius r0 at y0 to r1 at y1 (n sides; caps bit 0 bottom, 1 top);
 * an ellipsoid. uvr: the atlas rectangle they span. */
void s_box(cbatch *b, const float *lo, const float *hi, int faces, float yaw, const float *alb, const float *uvr);
void s_frustum(cbatch *b, const float *c, float r0, float r1, float y0, float y1, int n, int caps, const float *alb,
               const float *uvr);
void s_ellipsoid(cbatch *b, const float *c, const float *r, int n, int rows, const float *alb, const float *uvr);
/* A loft along x: rings (x, cy, cz, half height, half width) with their points round a profile of n points
 * (z, y in -1..1, closed); caps at either end (1 first, 2 last). */
typedef struct loft_ring { float x, cy, cz, hh, hw; } loft_ring;
void s_loft(cbatch *b, const loft_ring *rings, int nrings, const float (*prof)[2], int n, int caps, const float *alb,
            const float *uvr);
/* A wing (or fin) along z (its span) from z0 to z1 at (x, y): chord along x (leading edge at -chord/2), thickness
 * along y; tapering; n points round its section. axis 1: a fin, its span along y. */
void s_wing(cbatch *b, float x, float y, float z0, float z1, float chord0, float chord1, float thick, int n,
            int axis, const float *alb, const float *uvr);
/* a cylinder between two points (struts, posts), n sides, no caps */
void s_rod(cbatch *b, const float *a, const float *c, float r, int n, const float *alb, const float *uvr);
/* the alpha of vertices from `from` on (the models' glint mark) */
void c_alpha(cbatch *b, int from, uint8_t a);
/* recompute smooth normals from the triangles for vertices from `from` on (shared vertices only) */
void c_smooth(cbatch *b, int from);
/* turn every triangle from index `from` on to face the way its vertices' normals say (outward shapes) */
void c_orient(cbatch *b, int from_index);

/* ---- The terrain (cgterrain.c) -------------------------------------------------------------------------- */
extern float *hgt;                      /* GC_GRID x GC_GRID heights, row z, column x */
extern uint8_t *gkind;                  /* what the ground is there: GK_* */
enum { GK_SAND, GK_ROCK, GK_BENCH, GK_FLOOD, GK_BANK, GK_BED, GK_ROAD, GK_SCREE, GK_WASH, GK_SLICK };
float height_at(float x, float z);      /* bilinear over the grid; the far ring's beyond it */
void  normal_at(float x, float z, float *n);
void  terrain_build(void);              /* the heightfield, kinds, the river's line */
/* the meshes: the core chunks outside the canyon (cells 0 .. GC_CHUNKS^2 - 1, near and far), the canyon's strip
 * in segments along it (STRIP0..), the far ring (RING0..) */
#define NCORE (GC_CHUNKS * GC_CHUNKS)
#define STRIP0 NCORE
#define NSTRIP 40
#define RING0 (STRIP0 + NSTRIP)
#define NRING 56                       /* the ring's ground in 4 x 4 squares (16), then a cell a far mesa */
#define NRING_GROUND 16
#define SKY0 (RING0 + NRING)
#define NSKY 9
#define MESAC0 (SKY0 + NSKY)                    /* the core's mesas, a cell each (three levels of detail) */
#define NMESAC 32
#define ALLCELLS (MESAC0 + NMESAC)
#define MODEL0 1000
void  terrain_meshes(const float *light);   /* light: GC_GRID^2 x 3, the baked light (for the error metric) */
void  ring_build(void);
float ring_height(float x, float z);
/* the ground's albedo at a grid sample and the plants' choices */
void  ground_albedo(int i, int j, float *alb);
void  rock_albedo(float y, float x, float z, float *alb);
void  river_ribbon(void);               /* the water's surface into the core cells */
void  sandbars(void);                   /* pale lenses of sand on it at the bends */

/* ---- Light (cgbake.c) -------------------------------------------------------------------------------- */
void  bake_grid(float *light, float *sun_y);  /* per sample: light rgb, and the height above which the sun shines */
void  bake_vertices(void);              /* every batch's colours: the grid's for terrain, traced for props */
void  bake_point(const float *p, const float *n, float *out);  /* the light at a point with normal n */
int   sun_blocked(const float *p);      /* the heightfield or a caster hides the sun from p */
float sky_seen(const float *p, const float *n);
void  occluders_ready(void);            /* index the casters (after the props are built) */
float tri_dist(const float *p, const float *a, const float *b, const float *c);    /* p to a triangle */
float casters_dist(const float *p, float maxd);    /* p to the nearest caster (the arch, hoodoos, deck, buildings) */
extern float *grid_light;               /* bake_grid's, kept for the props near the ground */

/* ---- Textures (cgpaint.c) -------------------------------------------------------------------------------- */
typedef struct cimage { int w, h, bpp, flags; uint8_t *px; } cimage;
extern cimage images[GC_T_COUNT];
void paint_textures(void);
/* where things are in the atlases (u0 v0 u1 v1) */
enum { WD_PLANK_RED, WD_PLANK_GREY, WD_TIN, WD_FRONT0, WD_FRONT1, WD_FRONT2, WD_FRONT3, WD_WINDOW, WD_DOOR, WD_TIES,
       WD_DECK, WD_TANK, WD_ROOF, WD_SHINGLE, WD_BARN, WD_ADOBE, WD_COUNT };
void wood_uv(int what, float *uv);
enum { PR_SAGUARO, PR_SAGE, PR_PEAR, PR_COTTONWOOD, PR_JOSHUA, PR_WHEEL, PR_FENCE, PR_VANE, PR_CLUMP, PR_SAGE2, PR_BARREL,
       PR_SAGUARO2, PR_COUNT };
void props_uv(int what, float *uv);
void sprites_get(gc_sprite *out);
enum { CR_FABRIC, CR_FABRIC_WING, CR_ROUNDEL, CR_PILOT, CR_PROP, CR_METAL, CR_TYRE, CR_WOOD, CR_BOILER, CR_CAB,
       CR_COACH, CR_FREIGHT, CR_WHEEL, CR_FEATHER, CR_WHITE, CR_DARK, CR_RED_STRIPE, CR_BARK, CR_BRASS, CR_COUNT };
void craft_uv(int what, float *uv);

/* ---- Models and props (cgmodel.c) ------------------------------------------------------------------------- */
void models_build(gc_model *models);    /* into cells MODEL0 + GC_MOD_* */
void arch_build(void);                  /* the natural bridge over the gorge at GC_S_ARCH */
void hoodoos_build(void);
void trestle_build(float (*track)[3], int ntrack);   /* the trestle under the track where it crosses the gorge */
void ranch_build(void);
int  core_cell(float x, float z);       /* the chunk a point is in */
int  canyon_cell(float x, float z);     /* the canyon's strip segment a point is by (its props go there) */
/* the fixed cut-outs */
extern gc_quad *quads;
extern int nquads;
gc_quad *quad_add(const float *p0, const float *p1, const float *p2, const float *p3, const float *uvr, int tex,
                  const float *alb);
/* the plants */
extern gc_inst *insts;
extern int ninsts;
gc_inst *inst_add(int kind, float x, float y, float z, float size);
/* the railway */
extern float (*track)[3];
extern int ntrack;
void track_build(void);                 /* its ties and rails, on the meshes (after terrain_meshes) */

#endif
