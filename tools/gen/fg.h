/* fg.h - forestgen's pieces (tools/gen/forestgen.c): GFORS's content made on the host and written to GFORS.PAK
 * (src/glbench/gfors.h has the pack's layout and what the test shares). All of it is ours and CC0.
 *
 *   fgpaint.c   the textures, painted by code: the ground's details, rock, bark, stone, the foliage atlas, ripples
 *   fgmodel.c   the models: three trees at three levels of detail, a fern, patches of grass and meadow; the rocks,
 *               the chapel, the footbridge, the wall and its stile, fallen logs
 *   forestgen.c the valley: its land, stream, path and clearing; where everything stands; the far land, the sky;
 *               the macro texture; then the pack */
#ifndef FG_GEN_H
#define FG_GEN_H
#include "gfors.h"
#include <stdint.h>

#define FG_PI 3.14159265358979f

/* ---- Small maths ---------------------------------------------------------------------------------------- */
static inline void v3(float *r, float x, float y, float z) { r[0] = x; r[1] = y; r[2] = z; }
static inline float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void  cross3(float *r, const float *a, const float *b);
float norm3(float *v);                  /* normalises in place, returns the old length */
float clampf(float v, float lo, float hi);
float lerpf(float a, float b, float t);
float smoothstepf(float e0, float e1, float x);
uint32_t hash32(uint32_t x);
float hashf(uint32_t a, uint32_t b);    /* 0..1, repeatable */
/* Value noise in 0..1: tiling over `period` lattice cells (0: not tiling); x, y in cells. */
float vnoise(float x, float y, int period, uint32_t seed);
/* fractal sums of it, 0..1 around 0.5 */
float fbm(float x, float y, int octaves, int period, uint32_t seed);
/* Cellular noise: the distances to the nearest two points (f1, f2, in cells) and the nearest's id, tiling. */
void  worley(float x, float y, int period, uint32_t seed, float *f1, float *f2, uint32_t *id);
void  worley_p(float x, float y, int px, int py, uint32_t seed, float *f1, float *f2, uint32_t *id);  /* periods apart */

typedef struct rng { uint32_t s; } rng;
uint32_t rng_u32(rng *r);
float rng_f(rng *r);                    /* 0..1 */
float rng_range(rng *r, float lo, float hi);
int   rng_int(rng *r, int n);

/* ---- Images --------------------------------------------------------------------------------------------- */
typedef struct gimage {
    int w, h, bpp, flags;
    uint8_t *px;
} gimage;
extern gimage images[GF_T_COUNT];
extern float fa_cells[GF_FA_COUNT][4];  /* the foliage atlas's cells, u0 v0 u1 v1 */
void paint_textures(void);              /* every GF_T_* but the macro (forestgen.c's) */

/* ---- Meshes --------------------------------------------------------------------------------------------- */
typedef struct fmesh {
    gf_vtx *v;
    int nv, capv;
    uint16_t *ix;
    int ni, capi;
    int kind, mat, model, flags, chunk;
} fmesh;
extern fmesh *meshes;
extern int nmeshes;
fmesh *fm_new(int kind, int mat, int model, int flags, int chunk);
/* a vertex: position, normal, colour 0xRRGGBBAA, uv; its aux zero (fm_aux sets the last one's) */
int  fm_v(fmesh *m, const float *p, const float *n, uint32_t rgba, float u, float v);
void fm_aux(fmesh *m, int vi, float a0, float a1, float a2, float a3);
void fm_tri(fmesh *m, int a, int b, int c);
void fm_quad(fmesh *m, int a, int b, int c, int d);    /* a b c d anticlockwise from the front */

/* ---- The models (fgmodel.c) ----------------------------------------------------------------------------- */
/* Trees: each species' bark and leaf parts at three levels (GF_MOD_* + 3 lod), unit size (a tree of scale 1 is the
 * species' own height), then the fern and the patches. */
void models_build(void);
/* A boulder or a stream stone into m at c, radii r, turned by yaw; its moss (0..1) and wetness (0..1). */
void rock_add(fmesh *m, const float *c, const float *r, float yaw, int detail, float moss, float wet, uint32_t seed);
/* the same with cuts flat planes cut into it (an angular boulder or outcrop, flat-shaded facets); 0 a rounded stone */
void rock_shape(fmesh *m, const float *c, const float *rad, float yaw, int detail, int cuts, float moss, float wet,
                uint32_t seed);
/* a fallen log from a to b, radius r */
void log_add(fmesh *bark, const float *a, const float *b, float r, uint32_t seed);
/* The ruined chapel (stone; its timbers wood; ivy and grass leafy) at (cx, cy, cz), its length along yaw */
void chapel_add(fmesh *stone, fmesh *wood, fmesh *leafy, float cx, float cy, float cz, float yaw,
                float (*ground)(float, float));
/* The footbridge (wood) between a and b (its deck's ends) */
void bridge_add(fmesh *wood, const float *a, const float *b, float width);
/* The dry-stone wall along pts (n points on the ground), and a stile (wood) at point k's middle */
void wall_add(fmesh *wall, const float (*pts)[3], int n, float h, float (*ground)(float, float));
void stile_add(fmesh *wood, const float *at, float yaw, float h);

#endif
