/* gt.h - towngen's pieces (tools/gen/towngen.c): GTOWN's content made on the host and written to GTOWN.PAK
 * (src/glbench/gtown.h has the pack's layout and what the test shares). All of it is ours and CC0.
 *
 *   gtmesh.c   batches (a cell's triangles of one material), the shapes they are built of, lightmap charts
 *   gtpaint.c  the base textures, painted by code
 *   gtbake.c   the light: a small ray tracer over everything that casts a shadow, the lightmap pages (and the
 *              farmland's colours in its pages), the props' and the far land's vertex colours
 *   gtland.c   the farmland: hills, fields, hedgerows, a river and its bridge, a lane, farms, a windmill, woods
 *   gtmodel.c  the models built each frame by the test: vehicles, trees, people, the windmill's sails
 *   towngen.c  the town: streets, houses, shops, the church, the square, trees, lamps; the sky; then the pack */
#ifndef GT_GEN_H
#define GT_GEN_H
#include "gtown.h"
#include <stdint.h>

#define GT_PI 3.14159265358979f

/* ---- Small maths ---------------------------------------------------------------------------------------- */
static inline void v3(float *r, float x, float y, float z) { r[0] = x; r[1] = y; r[2] = z; }
static inline float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void  cross3(float *r, const float *a, const float *b);
float norm3(float *v);                  /* normalises in place, returns the old length */
float clampf(float v, float lo, float hi);
float lerpf(float a, float b, float t);
float smooth01(float t);
uint32_t hash32(uint32_t x);
float hashf(uint32_t a, uint32_t b);    /* 0..1, repeatable */
/* Tiling value noise in 0..1 over a period of `cells` lattice cells (x, y in cells). */
float vnoise(float x, float y, int cells, uint32_t seed);

/* A deterministic generator (for the layout's choices). */
typedef struct rng { uint32_t s; } rng;
uint32_t rng_u32(rng *r);
float rng_f(rng *r);                    /* 0..1 */
float rng_range(rng *r, float lo, float hi);
int   rng_int(rng *r, int n);           /* 0..n-1 */

/* Colours: 0xRRGGBB. */
uint32_t rgb_scale(uint32_t c, float k);
uint32_t rgb_mul(uint32_t a, uint32_t b);
uint32_t rgb_mix(uint32_t a, uint32_t b, float t);
void rgb_f(uint32_t c, float *out);     /* 0..1 each */

/* ---- Batches -------------------------------------------------------------------------------------------- */
typedef struct gvert {
    float p[3], n[3];
    uint32_t rgb;               /* tint (lightmapped) or base colour (vertex-lit: lit by gtbake) */
    uint8_t alpha;
    float uv[2];
    int chart;                  /* its lightmap chart (-1: none) */
    float uv1[2];               /* set when the charts are packed */
} gvert;

typedef struct gbatch {
    int cell, mat, lod;
    gvert *v;
    int nv, capv;
    uint16_t *ix;
    int ni, capi;
} gbatch;

extern gbatch *batches;
extern int nbatches;

gbatch *gb_get(int cell, int mat, int lod);
int  gv(gbatch *b, const float *p, const float *n, uint32_t rgb, float u, float v);
void gtri(gbatch *b, int a, int c, int d);
/* A quad p0 p1 p2 p3 (anticlockwise from outside), its normal from its corners, uv from uv[4][2]; chart for every
 * corner (-1 none). Its two triangles cast shadows when occluding is on (occ_begin). */
void gquad(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float uv[4][2],
           uint32_t rgb, int chart);
void gtri3(gbatch *b, const float *p0, const float *p1, const float *p2, const float uv[3][2], uint32_t rgb,
           int chart);
/* A quad over the atlas rectangle uvr (u0 v0 u1 v1): p0 its bottom left as seen from outside */
void gquad_r(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float *uvr,
             uint32_t rgb);
/* the alpha of the last n vertices (the models' paint and lamp marks) */
void g_alpha(gbatch *b, int from, uint8_t a);

/* Shapes for the vertex-lit props and the models (no charts). uvr: the atlas rectangle u0 v0 u1 v1 their
 * texture coordinates span. */
void g_prism(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
             const float *uvr, int top);
/* a prism narrowing from r0 at y0 to r1 at y1 (a windmill's tower, a planter, a person); caps: 1 the top */
void g_frustum(gbatch *b, const float *c, float r0, float r1, float y0, float y1, int n, float twist, uint32_t rgb,
               const float *uvr, int caps);
void g_cone(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
            const float *uvr, int bottom);
/* An ellipsoid crown: centre c, radii r, n round, rows bands from bottom to top; smooth normals. */
void g_blob(gbatch *b, const float *c, const float *r, int n, int rows, uint32_t rgb, const float *uvr,
            uint32_t seed, float lumpy);
/* the upper half of one (a mound of flowers, a dome): rows bands from its rim up */
void g_dome(gbatch *b, const float *c, const float *r, int n, int rows, uint32_t rgb, const float *uvr);
/* A box from lo to hi, its faces (bit 0 -x, 1 +x, 2 -y, 3 +y, 4 -z, 5 +z). */
void g_box(gbatch *b, const float *lo, const float *hi, int faces, uint32_t rgb, const float *uvr);
/* The same turned by yaw about y round (cx, cz) (a market stall, a phone box) */
void g_box_yaw(gbatch *b, const float *lo, const float *hi, int faces, uint32_t rgb, const float *uvr, float cx,
               float cz, float yaw);
/* A loft: rings of n points along x (rising x), each ring (x, cy, cz, half height, half width) with its points at
 * profile[n][2] (z, y in -1..1, from the +z side's foot up over the top and down the -z side); open at the ends
 * unless caps (1 the first ring's, 2 the last's). Per band (n - 1 of them, then one for the caps): a colour, an
 * alpha (the vehicles' paint and lamp marks) and an atlas rectangle. */
typedef struct loft_ring { float x, cy, cz, hh, hw; } loft_ring;
void g_loft(gbatch *b, const loft_ring *rings, int nrings, const float (*profile)[2], int n,
            const uint32_t *band_rgb, const uint8_t *band_alpha, int caps, const float (*band_uvr)[4]);
/* the loft's normals averaged across its bands (a rounded body: no facets across it) */
void g_smooth(gbatch *b, int from);

/* Everything added between occ_begin and occ_end (gquad, gtri3 and the shapes) also casts shadows, as one
 * object (gtbake's ray tracer). kind: OCC_SOLID (buildings: they hide lamps), OCC_SOFT (trees). */
enum { OCC_SOLID = 1, OCC_SOFT = 2 };
extern int occ_on;
void occ_begin(int kind);
void occ_end(void);
void occ_add(const float *a, const float *b, const float *c);
/* a shadow caster only (not drawn): an octahedron, the trees' crowns, which the test draws itself */
void occ_blob(const float *c, float rx, float ry);

/* ---- Lightmap charts ------------------------------------------------------------------------------------ */
typedef struct chart {
    int cell;
    float o[3], s[3], t[3], n[3];   /* origin, unit axes across and up, the face's normal */
    float ls, lt;               /* size along s and t, metres */
    int ground;                 /* the cell's ground: positions from the plan's heights */
    int x, y, w, h;             /* in the page, texels, with the gutter */
    float dens;                 /* texels a metre */
    int win0, nwin;             /* lit or dark windows on it, and doors (gt_window) */
    float tint[3];              /* the wall's paint, in the light (its windows and doors left untinted) */
    int land;                   /* the farmland's: its colours (land_albedo) in the page as well */
} chart;

typedef struct gt_window {
    float u0, v0, u1, v1;       /* on its chart, metres */
    int lit;                    /* -1: a door or a frame: untinted, never lit */
    float centre[3], n[3];      /* in the world: the light it throws (lit ground-floor windows) */
    int throws;
} gt_window;

extern chart *charts;
extern int ncharts;
extern gt_window *windows;
extern int nwindows;

int  chart_new(int cell, const float *o, const float *s, const float *t, const float *n, float ls, float lt);
void chart_window(int chart, float u0, float v0, float u1, float v1, int lit, int throws);
/* Each cell's page size (0: none), set by towngen before packing. */
#define MAXCELLS 48
extern int page_w[MAXCELLS], page_h[MAXCELLS];
/* Pack every cell's charts into its page (the ground chart at its fixed density, the rest as dense as fits) and
 * set every vertex's uv1. */
void charts_pack(int ncells);

/* ---- Textures ------------------------------------------------------------------------------------------- */
typedef struct gimage {
    int w, h, bpp, flags;
    uint8_t *px;
} gimage;
extern gimage images[64];
extern int nimages;
void paint_textures(void);              /* GT_T_* into images[0..GT_T_COUNT) */
/* The house and civic atlases' cells: 4 x 2 cells of 128 x 256 in 512 x 512, each a bay two storeys tall; the
 * house atlas's gables in the lower right quarter, two of 256 x 128. Windows and doors in each, in the cell's
 * 0..1 (u across, v up), for the baker's glow and its tint (windows and doors keep their own colours). */
enum { HC_PLASTER_WIN, HC_PLASTER_DOOR, HC_BRICK_WIN, HC_BRICK_DOOR, HC_PLASTER_SIDE, HC_BRICK_SIDE,
       HC_PLASTER_GABLE, HC_BRICK_GABLE };
enum { CC_SHOP_WIN, CC_SHOP_DOOR, CC_CHURCH_WIN, CC_STONE, CC_CLOCK, CC_CHURCH_DOOR, CC_STONE_GABLE, CC_SHOP_SIDE };
typedef struct cell_win {
    float u0, v0, u1, v1;               /* what keeps its own colours: the window, its frame, sill, lintel, shutters */
    float gu0, gv0, gu1, gv1;           /* the glass (lit or dark) */
    int ground, lit_ok;                 /* on the ground floor (it throws light); a window (not a door) */
} cell_win;
int  cell_windows(int atlas, int cell, cell_win *out);   /* atlas GT_T_HOUSE or GT_T_CIVIC; how many (<= 4) */
void cell_uv(int atlas, int cell, float uv[4]);   /* the cell's u0 v0 u1 v1 in its atlas (a little inside its edges) */
/* a gable's window in its triangle's 0..1 (u across the base, v up to the apex) */
void gable_window(int cell, cell_win *out);
/* The props atlas (256 x 512): where things are (u0 v0 u1 v1). */
enum { PR_LEAVES, PR_BARK, PR_WOOD, PR_WHITE, PR_FENCE, PR_FLOWERS, PR_HUB, PR_AWNING0, PR_AWNING1, PR_AWNING2,
       PR_AWNING3, PR_SIGN0, PR_SIGN7 = PR_SIGN0 + 7, PR_WATER, PR_GLASS, PR_RUBBER, PR_LANTERN, PR_METAL,
       PR_SPR_LOLLY, PR_SPR_CONE, PR_SPR_OAK, PR_SPR_PERSON, PR_BIKE, PR_PHONE, PR_CRATE, PR_BARN, PR_BARN_DOOR,
       PR_STONE, PR_BRONZE, PR_HAY, PR_BOARDS, PR_SILO, PR_FARM_WIN, PR_FARM_DOOR, PR_PARASOL, PR_POSTBOX,
       PR_FRUIT, PR_PAVING, PR_COUNT };
void props_uv(int what, float uv[4]);
/* The vehicle atlas (256 x 256). */
enum { VH_SIDE_GLASS, VH_WINDSCREEN, VH_REAR_GLASS, VH_BUS_WINDOWS, VH_BUS_FRONT, VH_VAN_SIDE, VH_CRATES,
       VH_WHITE, VH_HUB, VH_TYRE, VH_HEADLAMP, VH_TAILLAMP, VH_GRILLE, VH_PLATE_REAR, VH_PLATE_FRONT, VH_SKIN,
       VH_SAIL, VH_DARK, VH_CHROME, VH_BUS_REAR, VH_TRUCK_GLASS, VH_COUNT };
void veh_uv(int what, float uv[4]);
/* the billboards (gtown.h's gt_sprite) as painted */
void sprites_get(gt_sprite *out);

/* ---- Light ---------------------------------------------------------------------------------------------- */
typedef struct gt_light {       /* a point light: a lamp, or a lit window's glow */
    float p[3], n[3];           /* n: a window's outward normal (zero for a lamp: all round) */
    float rgb[3], radius;
} gt_light;
extern gt_light *lights;
extern int nlights;
void light_add(const float *p, const float *n, float r, float g, float b, float radius);

void bake_init(void);                   /* the ray tracer over everything occ_* collected */
void bake_pages(int ncells);            /* the lightmap pages into images[] from GT_T_COUNT on */
void bake_vertices(void);               /* the vertex-lit batches' colours */
void bake_sunvis(uint8_t *out);         /* GT_SV_N x GT_SV_N */
void bake_insts(gt_inst *in, int n);    /* the sun and sky at each tree's crown, each person's head */
/* What reaches a point with normal n: rgb out (gt_fit'ed by the callers). */
void bake_point(const float *p, const float *n, int samples, float *out, int ignore_lights);
int  ray_blocked(const float *o, const float *d, float maxd, int solid_only);
extern float (*bake_ground_h)(float x, float z);

/* ---- The farmland (gtland.c) --------------------------------------------------------------------------- */
float land_h(float x, float z);         /* the ground's height anywhere outside the town (0 in it) */
/* what the farmland's ground is at (x, z): its colour (0..1 each, to multiply its light) and whether it is water */
void land_albedo(float x, float z, float *rgb, int *water);
/* the cells: the strips round the ring road (strip0..+3: N E S W), the eight squares of farmland (land0..+7),
 * the hazy land past them (far0..+3); their ground, the props on it, its trees (into the instances) */
void land_build(int strip0, int land0, int far0);
/* the cell of a point outside the town (strip, farmland, far) */
int  land_cell(float x, float z, int strip0, int land0, int far0);
extern float land_mill[4];              /* the windmill's sails' hub and facing (gt_head.mill) */

/* ---- Instances (trees, people) and the models ------------------------------------------------------------ */
extern gt_inst *insts;
extern int ninsts;
gt_inst *inst_add(int kind, float x, float y, float z, float size, uint32_t rgb);
/* a tree's crown for the shadows (the instance's), by kind and size */
void inst_occluder(const gt_inst *in);
/* every model into its batch (cell MODEL0 + GT_MOD_*), gt_model filled */
#define MODEL0 1000
void models_build(gt_model *models);

#endif
