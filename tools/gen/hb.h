/* hb.h - harbgen's pieces (tools/gen/harbgen.c): GHARB's content made on the host and written to GHARB.PAK
 * (src/glbench/gharb.h has the pack's layout and what the test shares). All of it is ours and CC0.
 *
 *   hbmesh.c   maths, batches (a cell's triangles of one material), shapes (boxes, prisms, members of a truss,
 *              lofted hulls), the shadow casters and the lightmap charts
 *   hbpaint.c  the base textures and the normal maps, painted by code
 *   hbdxt.c    the mipmap levels and their S3TC blocks (DXT1, DXT5: a range-fit encoder)
 *   hbbake.c   the light: a ray tracer over everything that casts a shadow, the lightmap pages, the props' and the
 *              far land's vertex colours, the bumped surfaces' sun vectors, the reflection's cube and sphere maps
 *   hbmodel.c  the boats, the ship and the terminal's machines (the models the test moves)
 *   harbgen.c  the harbour: quays, breakwater, lighthouse, terminal, cranes, containers, the town on the hill,
 *              the sky; then the pack */
#ifndef HB_GEN_H
#define HB_GEN_H
#include "gharb.h"
#include <stdint.h>

#define HB_PI 3.14159265358979f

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
float vnoise(float x, float y, int cells, uint32_t seed);  /* tiling value noise, 0..1, period cells */
float fbm(float x, float y, int cells, uint32_t seed, int octaves);

typedef struct rng { uint32_t s; } rng;
uint32_t rng_u32(rng *r);
float rng_f(rng *r);
float rng_range(rng *r, float lo, float hi);
int   rng_int(rng *r, int n);

uint32_t rgb_scale(uint32_t c, float k);
uint32_t rgb_mix(uint32_t a, uint32_t b, float t);

/* ---- Batches -------------------------------------------------------------------------------------------- */
typedef struct gvert {
    float p[3], n[3];
    float tan[3], bit[3];       /* the bumped materials' tangent frame: along uv's u and v */
    uint32_t rgb;               /* tint (lightmapped), base colour (vertex-lit), or the model's paint */
    uint8_t alpha;              /* 255; a model's gloss; 254 marks a vertex-lit colour that glows as painted */
    float uv[2];
    int chart;                  /* its lightmap chart (-1: none) */
    float uv1[2];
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
/* A quad p0 p1 p2 p3 (anticlockwise from outside), its normal from its corners, uv from uv[4][2] (its tangent
 * frame from them); chart for every corner (-1 none). */
void gquad(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float uv[4][2],
           uint32_t rgb, int chart);
void gtri3(gbatch *b, const float *p0, const float *p1, const float *p2, const float uv[3][2], uint32_t rgb,
           int chart);

/* Vertex-lit shapes (no charts); uvr: the atlas rectangle u0 v0 u1 v1 their coordinates span. */
/* A box from lo to hi, its faces (bit 0 -x, 1 +x, 2 -y, 3 +y, 4 -z, 5 +z). */
void g_box(gbatch *b, const float *lo, const float *hi, int faces, uint32_t rgb, const float *uvr);
/* A box along any axis: centre c, half sizes along the unit axes ax (forward), ay (up-ish), az = ax x ay. */
void g_obox(gbatch *b, const float *c, const float *ax, const float *ay, float hx, float hy, float hz, int faces,
            uint32_t rgb, const float *uvr);
/* A truss member from a to b: n sides (3 or 4) of radius r, open ends. */
void g_member(gbatch *b, const float *a, const float *bb, float r, int n, uint32_t rgb, const float *uvr);
/* An upright prism (cylinder) of n sides round c from y0 to y1; a top cap when top. */
void g_prism(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
             const float *uvr, int top);
void g_cone(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
            const float *uvr, int bottom);
void g_blob(gbatch *b, const float *c, const float *r, int n, int rows, uint32_t rgb, const float *uvr,
            uint32_t seed, float lumpy);

/* A hull lofted along x (forward): stations from the stern (x0) to the bow (x1), each a section from the keel up
 * the side to the sheer (the deck's edge), mirrored; the deck closes it. Colours by height: below wl the bottom
 * colour, a boot-top stripe, the topsides; alpha the paint's gloss. Returns nothing: into b in the model's frame. */
typedef struct hull_spec {
    float len, beam, depth;     /* overall length, beam, keel to sheer amidships */
    float draft;                /* the waterline over the keel */
    float sheer_bow, sheer_stern;   /* the sheer's rise at the ends */
    float flare;                /* the topsides' outward lean */
    float entry;                /* the bow's fineness (1 plain, 2 sharp) */
    float transom;              /* the stern's width at the deck, a share of the beam */
    float deadrise;             /* the bottom's V */
    uint32_t bottom, boot, top, deck, rail;    /* rail: the topmost band, under the sheer (0: the topsides') */
    uint8_t gloss;
    int stations, sides;        /* rings along, points up each side */
    /* (0 by default:) */
    float bulwark;              /* the deck this far under the sheer, the topsides' inside a bulwark */
    float bow_flare;            /* more flare forward (from the middle to the stem) */
    float boot_h;               /* the boot-top's height over the waterline (0: g_hull's own) */
    const float *side_uvr;      /* the sides' texture (an atlas rectangle a station's quad), else the white */
    uint32_t inner;             /* the bulwark's inside (0: the rail's colour) */
    float rail_h;               /* the rail's band under the sheer (0: 6% of the depth) */
    int coarse;                 /* a far model's: no rows of its own at the paint's lines */
} hull_spec;
void g_hull(gbatch *b, const hull_spec *h, const float *deck_uvr);
/* the hull's half-breadth at xn (-1 stern .. 1 bow) and height y (for what goes on its side: names, marks) */
float hull_z(const hull_spec *h, float xn, float y);
/* the deck's height at xn */
float hull_deck(const hull_spec *h, float xn);
void hull_waterline(const hull_spec *h, float *half_len, float *mid, float *half_beam, float *transom);

/* Everything added between occ_begin and occ_end also casts shadows and shows in the reflection, as one object
 * (hbbake's tracer), in the colour occ_rgb holds (an albedo; 0: the vertex colours). */
enum { OCC_SOLID = 1, OCC_SOFT = 2 };
extern int occ_on;
extern uint32_t occ_rgb;
void occ_begin(int kind, uint32_t albedo);
void occ_end(void);
void occ_add(const float *a, const float *b, const float *c, uint32_t albedo);

/* ---- Lightmap charts ------------------------------------------------------------------------------------ */
typedef struct chart {
    int cell;
    float o[3], s[3], t[3], n[3];   /* origin, unit axes across and up, the face's normal */
    float ls, lt;               /* size along s and t, metres */
    int ground;                 /* the cell's ground: positions and normals from the terrain */
    int x, y, w, h;             /* in the page, texels, with the gutter */
    float dens;                 /* texels a metre */
    float want;                 /* its density's weight (1; walls seen close more) */
} chart;

extern chart *charts;
extern int ncharts;
int  chart_new(int cell, const float *o, const float *s, const float *t, const float *n, float ls, float lt);
extern int page_w[32], page_h[32];
extern float page_ground_share[32];     /* a ground chart's share of its page's side (0: a half) */
/* Pack every cell's charts into its page (a ground chart at its share of the page, the rest as dense as fits) and
 * set every vertex's uv1. */
void charts_pack(int ncells);

/* ---- Textures ------------------------------------------------------------------------------------------- */
#define IMG_NORMAL 64                   /* gimage.flags (harbgen's own): a normal map, its levels renormalised */
#define IMG_MINMIP 128                  /* its levels half way between the mean and the least of each 2 x 2 */
typedef struct gimage {
    int w, h, bpp, flags, fmt;  /* fmt: HB_FMT_* it is stored as */
    uint8_t *px;                /* RGB or RGBA, rows top first */
} gimage;
extern gimage images[64];
extern int nimages;
void paint_textures(void);              /* HB_T_* into images[0..HB_T_COUNT) (the sphere map's later) */
float tex_albedo(int tex, float *rgb);  /* a texture's mean colour (for the tracer's reflection) */
/* Atlas places (u0 v0 u1 v1). */
enum { FS_BLUE, FS_GREEN, FS_STONE, FS_SIDE, FS_COUNT };      /* the facade atlas's strips */
void facade_uv(int strip, float uv[4]);     /* u 0..1 the strip's 8 bays (it wraps), v its two storeys */
enum { SH_DOORS, SH_SIGN_FISH, SH_SIGN_HARBOUR, SH_SIGN_FERRY, SH_PLAIN, SH_SIGN_CARGO, SH_ROOF, SH_GLASS };
void shed_uv(int cell, float uv[4]);
enum { PR_WHITE, PR_METAL, PR_RUST, PR_RUBBER, PR_WOOD, PR_ROPE, PR_LEAVES, PR_BARK, PR_PINE, PR_GLASS,
       PR_WINDOWS, PR_PORTHOLES, PR_DECK, PR_AWNING0, PR_AWNING1, PR_AWNING2, PR_LANTERN, PR_SAIL, PR_FUNNEL,
       PR_CRANE, PR_HAZARD, PR_RAIL,
       /* the boats' (hbmodel.c): the ship's plating, names (cut out), draught marks (cut out), small wheelhouses'
          windows, a door, a bridge's glass, hatch covers, a net, the ship's funnel, its name at the stern */
       PR_PLATE, PR_SHIPNAME, PR_FERRYNAME, PR_NAME0, PR_NAME1, PR_NAME2, PR_DRAUGHT, PR_WHEEL, PR_DOOR, PR_BRIDGE,
       PR_HATCH, PR_NET, PR_FUNNEL2, PR_STERNNAME,
       /* the land's (harbgen.c): a pine and an olive as cut-outs (the woods, the terraces), stone, a clock's face */
       PR_TREE, PR_OLIVE, PR_STONE, PR_CLOCK, PR_COUNT };
void props_uv(int what, float uv[4]);
/* The container liveries: 8 cells, each a 40-foot side. */
void container_uv(int livery, float uv[4]);
#define CONTAINER_LIVERIES 8

/* ---- S3TC (hbdxt.c) ------------------------------------------------------------------------------------- */
/* The levels' bytes of an image as fmt (every level when mip): malloc'd, its size in *size, the levels in *levels. */
uint8_t *encode_levels(const gimage *im, int fmt, int mip, uint32_t *size, int *levels);
void dxt1_block(const uint8_t rgba[16][4], uint8_t out[8]);
void dxt5_block(const uint8_t rgba[16][4], uint8_t out[16]);

/* ---- Light (hbbake.c) ----------------------------------------------------------------------------------- */
extern float (*bake_ground_h)(float x, float z);
extern void (*bake_ground_n)(float x, float z, float *n);
/* the ground's broad colour at (x, z), a factor about 1 (the town's ground charts take it in their light) */
extern void (*bake_ground_tint)(int cell, float x, float z, float *f);
void bake_init(void);                   /* the tracer over everything occ_* collected */
void bake_pages(int ncells);            /* the lightmap pages into images[] from HB_T_COUNT on */
void bake_vertices(void);               /* the vertex-lit batches' colours */
void bake_bump_vectors(void);           /* the bumped batches' colours: the sun in tangent space */
void bake_point(const float *p, const float *n, int samples, float *out);
float sun_visible(const float *p, const float *n, int rays);
int  ray_blocked(const float *o, const float *d, float maxd);
/* The reflection seen from the water's middle: the sky, the clouds, the sun and the harbour's skyline. */
void bake_cube(uint8_t *faces, int n, const float *eye);   /* 6 x n x n RGB, GL's face order */
void bake_sphere(gimage *out, int n, const float *eye);    /* n x n RGB, the boats' without cube maps */
void bake_hemi(gimage *out, int n, const float *eye);      /* n x n RGB: the water's without cube maps */
/* What the water and the paint reflect in direction d (unit) from eye: the sky, a thin band of the far skyline. */
void env_colour(const float *eye, const float *d, float *out);
/* The sky's colour in direction d (unit), with the sun and the clouds (harbgen's list). */
void sky_colour(const float *d, float *out, int with_clouds);

/* harbgen.c's clouds, for the sky's colour and the dome's quads. */
typedef struct cloud { float az, el, w, h; uint32_t seed; } cloud;
extern cloud clouds[16];
extern int nclouds;

/* ---- Models (hbmodel.c) --------------------------------------------------------------------------------- */
#define MODEL0 1000                     /* the models' batches: cell MODEL0 + HB_MOD_* */
void build_models(hb_model *models);    /* every model's batch; radius and length into models[] */

#endif
