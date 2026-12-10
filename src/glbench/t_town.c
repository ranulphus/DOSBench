/* t_town.c - GTOWN, "Toy Town": GLBENCH's DX6-tier game test (docs/tests.md). A toy town at dusk in its
 * farmland, made and lit on the host by tools/gen/towngen.c (GTOWN.PAK beside the program; gtown.h), driven
 * through for 35 s at 25 story frames a second: the camera follows a yellow car round the square at street
 * level, swings round the square to the church, then rises into an overview of the town and its fields. Frame n
 * is a pure function of n.
 *
 * The DX6 look, within the G400's combiner (two units, MODULATE only):
 *   world      the base texture on unit 0 and the cell's baked lightmap on unit 1, both modulated over a tint;
 *              on one unit (the base tier) the lightmap is a second pass, GL_DST_COLOR x GL_ZERO, its fog white.
 *              The farmland's pages hold its fields' colours with their light, under a pale detail texture
 *   props      lamps, fences, planters, stalls, farms: the props atlas over baked vertex colours (cut-out alpha)
 *   trees and people   by their distance: a smooth model near, a plainer one further, a billboard (alpha-tested,
 *              turned to the camera about the vertical) far; lit on the CPU by the sun and sky the baker found
 *   vehicles   toy cars, vans, trucks and a bus on lanes round the blocks (each keeps to its own lane: no two
 *              cross), lit on the CPU from the same sun and sky, darker in the buildings' shadows; wheels turning,
 *              the front ones steering; people walking the square's paths; the windmill's sails turning
 *   haze       GL linear fog in the sky's colour at the horizon in each cell's direction; cells nearer than the
 *              fog's start draw without it
 *   glows      lamps and their pools on the ground, headlights and theirs, tail lamps, the sun: additive sprites
 * Frustum culling a cell at a time (the sky by sectors); draws batched by cell and texture. Higher tiers draw it
 * the same way. */
#include "gb.h"
#include "gtown.h"
#include "dgk/gfx.h"
#include "dgk/log.h"
#include "dgk/pak.h"
#include "dgk/path.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define CAPTURE 450                     /* the fixed frame: the square, the church across it */
#define ZNEAR 1.0f
#define ZFAR 900.0f
#define NEAR_LOD 42.0f                  /* cells nearer than this draw their props' near models */
#define CAR_LOD 45.0f                   /* nearer: the round model; further: the plain one */
#define CAR_WHEELS 110.0f               /* further still: no wheels (less than a pixel) */
#define TREE_NEAR 34.0f                 /* trees: the smooth model nearer, the plain one to TREE_MID, then billboards */
#define TREE_MID 44.0f
#define PERSON_NEAR 16.0f
#define PERSON_MID 40.0f
#define DYN_V 12288
#define DYN_I 24576
#define SPR_MAX 200

typedef struct tbatch {
    r_mesh mesh;
    int mat, lod;
} tbatch;

typedef struct tmodel {
    gt_model m;
    gt_vtx *v;
    uint16_t *ix;
} tmodel;

typedef struct town {
    gt_head head;
    gt_cell *cells;
    tbatch *b;
    int nb;
    GLuint tex[GT_T_COUNT];
    GLuint *page;
    int npages;
    gt_lamp lamps[64];
    int nlamps;
    tmodel models[GT_MODELS];
    uint8_t *sunvis;
    gt_inst *insts;
    int ninsts;
    gt_sprite sprite[GT_SPRITES];
    /* per frame: vehicles and people, trees and billboards, the same past the haze's start (drawn hazed: only
     * those leave the Matrox's fast set-up for DOS-GL's fog slicing), glows, the vehicles' shadows */
    r_mesh dyn, dprops, dyn_far, dprops_far, spr, blob;
    int two_pass;                       /* one texture unit: the lightmap a second pass */
    float fog_start, fog_end, fog_view[3];
    /* the timed frames' work */
    double draws;
    int frames, draws_max, tris_max;
    int log, t_sky, t_world, t_dyn, mat_tris[GT_M_COUNT];
} town;

/* ---- Loading -------------------------------------------------------------------------------------------- */
static GLuint upload(const uint8_t *base, const gt_image *im)
{
    const uint8_t *src = base + im->offset;
    size_t n = (size_t)im->w * im->h, k;
    uint8_t *rgba = (uint8_t *)malloc(n * 4);
    GLuint t;
    int flags = 0;
    if (!rgba)
        return 0;
    for (k = 0; k < n; k++) {
        rgba[k * 4] = src[k * im->bpp];
        rgba[k * 4 + 1] = src[k * im->bpp + 1];
        rgba[k * 4 + 2] = src[k * im->bpp + 2];
        rgba[k * 4 + 3] = im->bpp == 4 ? src[k * im->bpp + 3] : 255;
    }
    if (im->flags & GT_IMG_MIPMAP)
        flags |= R_TEX_MIPMAP;
    if (im->flags & GT_IMG_CUTOUT)
        flags |= R_TEX_CUTOUT;
    if (im->flags & GT_IMG_CLAMP)
        flags |= R_TEX_CLAMP;
    t = r_tex_make(rgba, im->w, im->h, flags);
    free(rgba);
    return t;
}

/* a mesh from the pack's vertices and indices, split for the 256 slots and uploaded */
static int mesh_from(r_mesh *m, const gt_vtx *v, int nv, const uint16_t *ix, int ni)
{
    int k;
    if (rm_init(m, nv, ni) < 0)
        return -1;
    memcpy(m->v, v, (size_t)nv * sizeof *v);
    m->nv = nv;
    for (k = 0; k < ni; k += 3)
        rm_tri(m, ix[k], ix[k + 1], ix[k + 2]);
    if (m->overflow || rm_windows(m) < 0 || r_mesh_upload(m) < 0)
        return -1;
    return 0;
}

static int load(town *s, tctx *t)
{
    dgk_pak pak;
    const gt_head *h;
    const gt_cell *cells;
    const gt_batch *bt;
    const gt_vtx *vx;
    const uint16_t *ix;
    const uint8_t *im;
    const gt_lamp *lamps;
    const gt_model *mods;
    const uint8_t *sv;
    const gt_inst *in;
    const gt_sprite *sp;
    uint32_t sz[11];
    int k;
    if (dgk_pak_load(&pak, dgk_path(DGK_DATA, GT_PACK)) != 0) {
        snprintf(t->note, sizeof t->note, "why=no_%s", GT_PACK);
        return -1;
    }
    h = (const gt_head *)dgk_pak_section(&pak, GT_SEC_HEAD, &sz[0]);
    cells = (const gt_cell *)dgk_pak_section(&pak, GT_SEC_CELLS, &sz[1]);
    bt = (const gt_batch *)dgk_pak_section(&pak, GT_SEC_BATCHES, &sz[2]);
    vx = (const gt_vtx *)dgk_pak_section(&pak, GT_SEC_VERTS, &sz[3]);
    ix = (const uint16_t *)dgk_pak_section(&pak, GT_SEC_INDICES, &sz[4]);
    im = (const uint8_t *)dgk_pak_section(&pak, GT_SEC_IMAGES, &sz[5]);
    lamps = (const gt_lamp *)dgk_pak_section(&pak, GT_SEC_LAMPS, &sz[6]);
    mods = (const gt_model *)dgk_pak_section(&pak, GT_SEC_MODELS, &sz[7]);
    sv = (const uint8_t *)dgk_pak_section(&pak, GT_SEC_SUNVIS, &sz[8]);
    in = (const gt_inst *)dgk_pak_section(&pak, GT_SEC_INSTS, &sz[9]);
    sp = (const gt_sprite *)dgk_pak_section(&pak, GT_SEC_SPRITES, &sz[10]);
    if (!h || !cells || !bt || !vx || !ix || !im || !lamps || !mods || !sv || !in || !sp || sz[0] < sizeof *h ||
        h->version != GT_VERSION || sz[1] < h->ncells * sizeof *cells || sz[2] < h->nbatches * sizeof *bt ||
        sz[3] < h->nverts * sizeof *vx || sz[4] < h->nindices * 2 || sz[7] < GT_MODELS * sizeof *mods ||
        sz[8] < GT_SV_N * GT_SV_N || h->nlamps > 64 || h->nimages < GT_T_COUNT || sz[9] < h->ninsts * sizeof *in ||
        sz[10] < GT_SPRITES * sizeof *sp) {
        dgk_pak_free(&pak);
        snprintf(t->note, sizeof t->note, "why=bad_%s", GT_PACK);
        return -1;
    }
    s->head = *h;
    s->cells = (gt_cell *)malloc(h->ncells * sizeof *cells);
    s->b = (tbatch *)calloc(h->nbatches, sizeof *s->b);
    s->sunvis = (uint8_t *)malloc(GT_SV_N * GT_SV_N);
    s->npages = (int)(h->nimages - h->first_page);
    s->page = (GLuint *)calloc((size_t)s->npages + 1, sizeof *s->page);
    s->insts = (gt_inst *)malloc((h->ninsts + 1) * sizeof *in);
    if (!s->cells || !s->b || !s->sunvis || !s->page || !s->insts) {
        dgk_pak_free(&pak);
        return -1;
    }
    memcpy(s->cells, cells, h->ncells * sizeof *cells);
    memcpy(s->sunvis, sv, GT_SV_N * GT_SV_N);
    memcpy(s->insts, in, h->ninsts * sizeof *in);
    s->ninsts = (int)h->ninsts;
    memcpy(s->sprite, sp, sizeof s->sprite);
    s->nlamps = (int)h->nlamps;
    memcpy(s->lamps, lamps, h->nlamps * sizeof *lamps);
    for (k = 0; k < GT_T_COUNT; k++)
        if (!(s->tex[k] = upload(im, (const gt_image *)im + k)))
            break;
    for (k = 0; k < s->npages; k++)
        s->page[k] = upload(im, (const gt_image *)im + h->first_page + k);
    for (k = 0; k < (int)h->nbatches; k++) {
        const gt_batch *b = &bt[k];
        s->b[k].mat = b->material;
        s->b[k].lod = b->lod;
        if (b->first_vertex + b->nverts > h->nverts || b->first_index + b->nindices > h->nindices ||
            mesh_from(&s->b[k].mesh, vx + b->first_vertex, (int)b->nverts, ix + b->first_index, (int)b->nindices) < 0)
            break;
        s->nb++;
    }
    for (k = 0; k < GT_MODELS; k++) {
        tmodel *m = &s->models[k];
        m->m = mods[k];
        m->v = (gt_vtx *)malloc(m->m.nverts * sizeof *m->v + 1);
        m->ix = (uint16_t *)malloc(m->m.nindices * 2 + 1);
        if (!m->v || !m->ix || m->m.first_vertex + m->m.nverts > h->nverts ||
            m->m.first_index + m->m.nindices > h->nindices)
            break;
        memcpy(m->v, vx + m->m.first_vertex, m->m.nverts * sizeof *m->v);
        memcpy(m->ix, ix + m->m.first_index, m->m.nindices * 2);
    }
    dgk_pak_free(&pak);
    if (k < GT_MODELS || s->nb != (int)s->head.nbatches || !s->tex[GT_T_COUNT - 1])
        return -1;
    for (k = 0; k < s->npages; k++)
        if (!s->page[k])
            return -1;
    return 0;
}

/* ---- Traffic: each vehicle on a lane round a block (clockwise, the block on its right), the bus and two more
 * round the ring road the other way in its outer lane; no two lanes cross. ------------------------------------ */
typedef struct loop { float cx, cz, h, r; int cw; } loop;

/* At arc length s: position, heading (unit), and curvature to the right. */
static void loop_at(const loop *L, float s, float *x, float *z, float *dx, float *dz, float *kr)
{
    static const float dirs[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
    float side = 2 * (L->h - L->r), arc = 0.5f * PI_F * L->r, seg = side + arc, len = 4 * seg, u, sx, sz;
    float fx, fz, rx, rz;
    int k;
    s = fmodf(s, len);
    if (s < 0)
        s += len;
    if (!L->cw)
        s = len - s;
    k = (int)(s / seg);
    if (k > 3)
        k = 3;
    u = s - k * seg;
    fx = dirs[k][0], fz = dirs[k][1];
    rx = -fz, rz = fx;                  /* the right of the way */
    /* each side starts r past a corner, clockwise from the north side's west end */
    sx = L->cx + (k == 0 ? -L->h + L->r : k == 1 ? L->h : k == 2 ? L->h - L->r : -L->h);
    sz = L->cz + (k == 0 ? -L->h : k == 1 ? -L->h + L->r : k == 2 ? L->h : L->h - L->r);
    if (u < side) {
        *x = sx + fx * u;
        *z = sz + fz * u;
        *dx = fx;
        *dz = fz;
        *kr = 0;
    } else {
        float a = (u - side) / L->r, cx = sx + fx * side + rx * L->r, cz = sz + fz * side + rz * L->r;
        *x = cx - rx * L->r * cosf(a) + fx * L->r * sinf(a);
        *z = cz - rz * L->r * cosf(a) + fz * L->r * sinf(a);
        *dx = fx * cosf(a) + rx * sinf(a);
        *dz = fz * cosf(a) + rz * sinf(a);
        *kr = 1.0f / L->r;
    }
    if (!L->cw) {
        *dx = -*dx;
        *dz = -*dz;
        *kr = -*kr;
    }
}

#define BLOCK_LANE (GT_PITCH * 0.5f - GT_LANE)          /* 24.25: a block's own lane */
#define NLOOPS 10
static const loop loops[NLOOPS] = {
    { 0, 0, BLOCK_LANE, 3.5f, 1 },                                          /* round the square */
    { -GT_PITCH, -GT_PITCH, BLOCK_LANE, 3.5f, 1 }, { 0, -GT_PITCH, BLOCK_LANE, 3.5f, 1 },
    { GT_PITCH, -GT_PITCH, BLOCK_LANE, 3.5f, 1 }, { -GT_PITCH, 0, BLOCK_LANE, 3.5f, 1 },
    { GT_PITCH, 0, BLOCK_LANE, 3.5f, 1 }, { -GT_PITCH, GT_PITCH, BLOCK_LANE, 3.5f, 1 },
    { 0, GT_PITCH, BLOCK_LANE, 3.5f, 1 }, { GT_PITCH, GT_PITCH, BLOCK_LANE, 3.5f, 1 },
    { 0, 0, GT_TOWN_HALF + GT_LANE, 5.0f, 0 },                               /* the ring road, its outer lane */
};

enum { V_CAR, V_BUS, V_VAN, V_TRUCK };
typedef struct vehicle { int loop; float s0, v; uint32_t paint; int kind; } vehicle;
#define NVEH 14
#define HERO_S0 160.0f
#define HERO_V 7.5f
static const vehicle fleet[NVEH] = {
    { 0, HERO_S0, HERO_V, 0xFFC21Eu, V_CAR },       /* the hero: yellow */
    { 0, HERO_S0 + 64, HERO_V, 0x3A7AE8u, V_CAR },
    { 0, HERO_S0 + 126, HERO_V, 0xE8403Au, V_VAN },
    { 1, 20, 6.8f, 0x3AB85Au, V_CAR }, { 2, 120, 7.2f, 0xFF8A2Au, V_VAN }, { 3, 60, 7.0f, 0x9A5AD8u, V_CAR },
    { 4, 150, 6.5f, 0x2AB8B0u, V_TRUCK }, { 5, 95, 7.6f, 0xFF6AAAu, V_CAR }, { 6, 30, 6.9f, 0xF4F2ECu, V_VAN },
    { 7, 170, 7.3f, 0x6AC8FFu, V_CAR }, { 8, 80, 7.1f, 0xA8D838u, V_TRUCK },
    { 9, 40, 9.0f, 0xD8343Au, V_BUS },              /* the bus */
    { 9, 260, 9.0f, 0xFFD24Au, V_CAR }, { 9, 430, 9.0f, 0x3A9AE8u, V_TRUCK },
};

static void veh_at(const vehicle *ve, float t, float *x, float *z, float *dx, float *dz, float *steer, float *dist)
{
    const loop *L = &loops[ve->loop];
    float s = ve->s0 + ve->v * t, k, kk = 0, ddx, ddz, xx, zz;
    int i;
    loop_at(L, s, x, z, dx, dz, &k);
    for (i = -2; i <= 2; i++) {         /* the steering eases in and out of a bend */
        loop_at(L, s + 1.2f * i, &xx, &zz, &ddx, &ddz, &k);
        kk += k / 5.0f;
    }
    *steer = kk;
    *dist = s;
}

/* ---- People walking the square: round the compass rose, and round the square inside its border ----------- */
typedef struct walker { int path; float s0, v; uint32_t top, legs; int hair; float size; } walker;
#define NWALK 6
static const walker walkers[NWALK] = {
    { 0, 0.0f, 1.05f, 0xE84A3Au, 0x3A4A6Au, 0, 1.0f }, { 0, 23.0f, -0.95f, 0x30C0C0u, 0x5A3A2Au, 2, 0.95f },
    { 1, 0.0f, 1.20f, 0xF0B020u, 0x2A3A5Au, 1, 1.0f }, { 1, 34.0f, 1.10f, 0xC060E0u, 0x3A3A44u, 3, 0.92f },
    { 1, 70.0f, -1.15f, 0x3A7AE8u, 0x6A5A4Au, 0, 1.02f }, { 1, 101.0f, 1.0f, 0x2EA85Au, 0x4A4A54u, 2, 0.88f },
};

static void walker_at(const walker *w, float t, float *x, float *z, float *dx, float *dz)
{
    float s = w->s0 + w->v * t;
    if (w->path == 0) {                 /* a circle on the rose */
        const float r = 7.1f;
        float a = s / r;
        *x = r * cosf(a), *z = r * sinf(a);
        *dx = -sinf(a), *dz = cosf(a);
    } else {                            /* the square inside its border, its corners rounded */
        static const loop L = { 0, 0, 16.9f, 1.6f, 1 };
        float k;
        loop_at(&L, s, x, z, dx, dz, &k);
    }
    if (w->v < 0)
        *dx = -*dx, *dz = -*dz;
}

/* ---- The camera ------------------------------------------------------------------------------------------- */
#define KEY_T0 12.0f
#define KEY_DT 2.0f
#define NKEYS 13
static const float keys[NKEYS][6] = {   /* eye, then what it looks at, every KEY_DT seconds from KEY_T0 */
    { 24.2f, 3.0f, -13.0f, 24.25f, 1.1f, 0.0f },
    { 21.5f, 3.8f, -2.0f, 6.0f, 2.0f, 6.0f },
    { 15.5f, 4.8f, 10.5f, 0.0f, 2.2f, 0.0f },
    { 6.5f, 5.4f, 16.0f, 0.0f, 3.0f, -6.0f },
    { -2.0f, 6.0f, 16.0f, 0.0f, 7.0f, -25.0f },
    { -8.5f, 7.0f, 11.0f, 0.0f, 11.0f, -36.0f },
    { -12.0f, 9.5f, 2.0f, 0.0f, 15.0f, -40.0f },
    { -17.0f, 15.0f, -6.0f, -1.0f, 14.0f, -40.0f },
    { -28.0f, 26.0f, 0.0f, 0.0f, 9.0f, -30.0f },
    { -50.0f, 44.0f, 22.0f, 2.0f, 4.0f, -20.0f },
    { -78.0f, 64.0f, 52.0f, 12.0f, 0.0f, -18.0f },
    { -102.0f, 84.0f, 82.0f, 24.0f, 0.0f, -32.0f },
    { -114.0f, 94.0f, 96.0f, 30.0f, 0.0f, -44.0f },
};

static void chase(float t, float *eye, float *at)
{
    const vehicle *h = &fleet[0];
    float x, z, dx, dz, k;
    int i;
    eye[0] = eye[2] = at[0] = at[2] = 0;
    for (i = 0; i < 5; i++) {           /* where the car was 6.5 to 10.5 m back, smoothed: no jerks at the corners */
        loop_at(&loops[h->loop], h->s0 + h->v * t - 6.5f - i, &x, &z, &dx, &dz, &k);
        eye[0] += x / 5, eye[2] += z / 5;
        loop_at(&loops[h->loop], h->s0 + h->v * t + 4.0f + i, &x, &z, &dx, &dz, &k);
        at[0] += x / 5, at[2] += z / 5;
    }
    eye[1] = 3.1f;
    at[1] = 1.0f;
}

static void camera(float t, float *eye, float *at, float *fovy)
{
    float e[3], a[3], w = (t - (KEY_T0 - 1.0f)) / 2.0f;
    int k;
    chase(t, eye, at);
    if (w > 0) {
        float u = (t - KEY_T0) / KEY_DT;
        int i = (int)floorf(u), j;
        const float *p[4];
        if (u < 0)
            u = 0, i = 0;
        if (i > NKEYS - 2)
            i = NKEYS - 2, u = (float)i + 1;
        for (j = 0; j < 4; j++) {
            int q = i - 1 + j;
            p[j] = keys[q < 0 ? 0 : q > NKEYS - 1 ? NKEYS - 1 : q];
        }
        v3_catmull(e, p[0], p[1], p[2], p[3], u - i);
        v3_catmull(a, p[0] + 3, p[1] + 3, p[2] + 3, p[3] + 3, u - i);
        w = w > 1 ? 1 : w * w * (3 - 2 * w);
        for (k = 0; k < 3; k++) {
            eye[k] += (e[k] - eye[k]) * w;
            at[k] += (a[k] - at[k]) * w;
        }
    }
    *fovy = t < 26.0f ? 56.0f : t > 35.0f ? 46.0f : 56.0f - 10.0f * (t - 26.0f) / 9.0f;
}

/* ---- Culling ---------------------------------------------------------------------------------------------- */
static void planes_of(const mat4 *proj, const mat4 *view, float pl[6][4])
{
    mat4 m;
    int i, k;
    m4_mul(&m, proj, view);
    for (i = 0; i < 6; i++) {
        int row = i / 2;
        float sgn = (i & 1) ? -1.0f : 1.0f, l;
        for (k = 0; k < 4; k++)
            pl[i][k] = m.m[k * 4 + 3] + sgn * m.m[k * 4 + row];
        l = sqrtf(pl[i][0] * pl[i][0] + pl[i][1] * pl[i][1] + pl[i][2] * pl[i][2]);
        for (k = 0; k < 4; k++)
            pl[i][k] /= l;
    }
}

static int box_visible(const float pl[6][4], const float *lo, const float *hi)
{
    int i;
    for (i = 0; i < 6; i++) {
        float x = pl[i][0] >= 0 ? hi[0] : lo[0], y = pl[i][1] >= 0 ? hi[1] : lo[1], z = pl[i][2] >= 0 ? hi[2] : lo[2];
        if (pl[i][0] * x + pl[i][1] * y + pl[i][2] * z + pl[i][3] < 0)
            return 0;
    }
    return 1;
}

static int sphere_visible(const float pl[6][4], const float *c, float r)
{
    int i;
    for (i = 0; i < 6; i++)
        if (pl[i][0] * c[0] + pl[i][1] * c[1] + pl[i][2] * c[2] + pl[i][3] < -r)
            return 0;
    return 1;
}

static float maxf(float a, float b) { return a > b ? a : b; }   /* (DJGPP's libm has no fmaxf) */

static float box_dist(const float *e, const float *lo, const float *hi, int farthest)
{
    float d = 0;
    int k;
    for (k = 0; k < 3; k++) {
        float v = farthest ? maxf(fabsf(e[k] - lo[k]), fabsf(e[k] - hi[k]))
                           : (e[k] < lo[k] ? lo[k] - e[k] : e[k] > hi[k] ? e[k] - hi[k] : 0);
        d += v * v;
    }
    return sqrtf(d);
}

/* ---- Setup ------------------------------------------------------------------------------------------------ */
static int dyn_init(r_mesh *m, int nv, int ni, int nspan)
{
    if (rm_init(m, nv, ni) < 0)
        return -1;
    m->span = (r_span *)malloc((size_t)nspan * sizeof *m->span);
    return m->span ? 0 : -1;
}

static int town_setup(tctx *t)
{
    town *s = (town *)calloc(1, sizeof *s);
    t->p = s;
    if (!s)
        return -1;
    if (load(s, t) < 0)
        return -1;
    if (dyn_init(&s->dyn, DYN_V, DYN_I, 96) < 0 || dyn_init(&s->dprops, DYN_V, DYN_I, 96) < 0 ||
        dyn_init(&s->dyn_far, DYN_V / 2, DYN_I / 2, 48) < 0 || dyn_init(&s->dprops_far, DYN_V / 2, DYN_I / 2, 48) < 0 ||
        dyn_init(&s->spr, SPR_MAX * 4, SPR_MAX * 6, 16) < 0 || dyn_init(&s->blob, NVEH * 4, NVEH * 6, 4) < 0)
        return -1;
    s->two_pass = caps.units < 2;
    s->log = getenv("GTOWN_LOG") && atoi(getenv("GTOWN_LOG")) > 0;
    t->frames = GT_FRAMES;
    t->capture_frame = CAPTURE;
    snprintf(t->note, sizeof t->note, "passes=%d", s->two_pass ? 2 : 1);
    return 0;
}

static void town_done(tctx *t)
{
    town *s = (town *)t->p;
    int k;
    if (s) {
        for (k = 0; k < s->nb; k++)
            r_mesh_release(&s->b[k].mesh);
        for (k = 0; k < GT_T_COUNT; k++)
            r_tex_free(&s->tex[k]);
        for (k = 0; k < s->npages; k++)
            r_tex_free(&s->page[k]);
        for (k = 0; k < GT_MODELS; k++) {
            free(s->models[k].v);
            free(s->models[k].ix);
        }
        rm_free(&s->dyn);
        rm_free(&s->dprops);
        rm_free(&s->dyn_far);
        rm_free(&s->dprops_far);
        rm_free(&s->spr);
        rm_free(&s->blob);
        free(s->cells);
        free(s->b);
        free(s->page);
        free(s->sunvis);
        free(s->insts);
    }
    free(s);
    t->p = NULL;
}

/* ---- Drawing ---------------------------------------------------------------------------------------------- */
static void fog_rgb(const float *rgb)
{
    GLfloat c[4];
    c[0] = rgb[0], c[1] = rgb[1], c[2] = rgb[2], c[3] = 1;
    glFogfv(GL_FOG_COLOR, c);
}

static void fog(const town *s, int on)
{
    if (on) {
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogf(GL_FOG_START, s->fog_start);
        glFogf(GL_FOG_END, s->fog_end);
        glEnable(GL_FOG);
    } else
        glDisable(GL_FOG);
}

static GLuint base_tex(const town *s, int mat)
{
    switch (mat) {
    case GT_M_GRASS: return s->tex[GT_T_GRASS];
    case GT_M_ROAD: return s->tex[GT_T_ROAD];
    case GT_M_PAVE: return s->tex[GT_T_PAVE];
    case GT_M_COBBLE: return s->tex[GT_T_COBBLE];
    case GT_M_HOUSE: return s->tex[GT_T_HOUSE];
    case GT_M_CIVIC: return s->tex[GT_T_CIVIC];
    case GT_M_ROOF: return s->tex[GT_T_ROOF];
    case GT_M_ROSE: return s->tex[GT_T_ROSE];
    case GT_M_FIELD: case GT_M_FAR: return s->tex[GT_T_FIELD];
    case GT_M_CLOUDS: return s->tex[GT_T_CLOUD];
    default: return s->tex[GT_T_PROPS];
    }
}

static int is_sky(const town *s, int c)
{
    return c >= (int)s->head.sky_cell && c < (int)(s->head.sky_cell + s->head.nsky);
}

/* the sky by sectors round the eye: the dome and hills of those in view (pass 0), or their clouds (pass 1) */
static void draw_sky(town *s, const r_cam *cam, const float *eye, const float pl[6][4], int pass)
{
    mat4 m;
    int c, k;
    m4_identity(&m);
    m4_translate(&m, eye[0], eye[1], eye[2]);
    r_cam_load(cam, &m);
    r_depth(0, 0);
    r_cull(0);
    fog(s, 0);
        for (c = (int)s->head.sky_cell; c < (int)(s->head.sky_cell + s->head.nsky); c++) {
            const gt_cell *cell = &s->cells[c];
            float lo[3], hi[3];
            for (k = 0; k < 3; k++)
                lo[k] = cell->min[k] + eye[k], hi[k] = cell->max[k] + eye[k];
            if (!box_visible(pl, lo, hi))
                continue;
            for (k = 0; k < cell->nbatch; k++) {
                tbatch *b = &s->b[cell->first_batch + k];
                if (b->mat == GT_M_SKY && pass == 0) {
                    r_blend(R_BLEND_OFF);
                    r_tex(0, 0);
                    r_tex(1, 0);
                    r_mesh_draw_map(&b->mesh, -1, -1, 0, 1);
                } else if (b->mat == GT_M_CLOUDS && pass == 1) {
                    r_blend(R_BLEND_ALPHA);
                    r_tex(0, s->tex[GT_T_CLOUD]);
                    r_tex(1, 0);
                    r_texenv(0, GL_MODULATE);
                    r_mesh_draw_map(&b->mesh, 0, -1, 0, 1);
                }
            }
        }
    r_blend(R_BLEND_OFF);
    r_cull(1);
    r_depth(1, 1);
}

static void draw_cells(town *s, const r_cam *cam, const float pl[6][4], const float *eye)
{
    int c, k;
    r_cam_load(cam, NULL);
    for (c = 0; c < (int)s->head.ncells; c++) {
        const gt_cell *cell = &s->cells[c];
        int near_, fogged, pass;
        float haze[3];
        if (is_sky(s, c) || !cell->nbatch || !box_visible(pl, cell->min, cell->max))
            continue;
        near_ = box_dist(eye, cell->min, cell->max, 0) < NEAR_LOD;
        fogged = box_dist(eye, cell->min, cell->max, 1) > s->fog_start;
        fog(s, fogged);
        if (fogged) {                   /* the haze in the sky's colour where the cell lies */
            gt_horizon(gt_toward(0.5f * (cell->min[0] + cell->max[0]) - eye[0],
                                 0.5f * (cell->min[2] + cell->max[2]) - eye[2]), haze);
            fog_rgb(haze);
        }
        for (pass = 0; pass < (s->two_pass ? 2 : 1); pass++) {
            if (fogged && s->two_pass && pass == 1) {
                static const float white[3] = { 1, 1, 1 };
                fog_rgb(white);
            }
            for (k = 0; k < cell->nbatch; k++) {
                tbatch *b = &s->b[cell->first_batch + k];
                int lit = b->mat <= GT_M_LIT_LAST && cell->page >= 0;
                if ((b->lod == GT_LOD_NEAR && !near_) || (b->lod == GT_LOD_FAR && near_))
                    continue;
                if (pass == 1 && !lit)
                    continue;
                if (b->mat == GT_M_PROPS) {
                    glEnable(GL_ALPHA_TEST);
                    glAlphaFunc(GL_GEQUAL, 0.5f);
                }
                if (lit && !s->two_pass) {
                    r_tex(0, base_tex(s, b->mat));
                    r_tex(1, s->page[cell->page]);
                    r_texenv(0, GL_MODULATE);
                    r_texenv(1, GL_MODULATE);
                    r_mesh_draw_map(&b->mesh, 0, 1, 0, 1);
                } else if (pass == 1) {
                    /* the lightmap over what the first pass drew: dst x lightmap */
                    r_tex(0, s->page[cell->page]);
                    r_blend(R_BLEND_MUL);
                    r_depth(1, 0);
                    r_mesh_draw_map(&b->mesh, 1, -1, 0, 0);
                } else {
                    r_tex(0, base_tex(s, b->mat));
                    r_tex(1, 0);
                    r_texenv(0, GL_MODULATE);
                    r_mesh_draw_map(&b->mesh, 0, -1, 0, 1);
                }
                if (b->mat == GT_M_PROPS)
                    glDisable(GL_ALPHA_TEST);
                if (s->log)
                    s->mat_tris[b->mat] += b->mesh.ni / 3;
            }
            r_blend(R_BLEND_OFF);
            r_depth(1, 1);
        }
    }
    fog(s, 0);
}

/* close the dynamic mesh's open span when the next n vertices would not fit its 256-vertex window */
static void span_room(r_mesh *d, int n)
{
    r_span *sp = &d->span[d->nspan - 1];
    if (d->nv + n - sp->vmin > R_WINDOW && d->nv > sp->vmin) {
        sp->count = d->ni - sp->first;
        sp->vmax = d->nv - 1;
        d->nspan++;
        sp = &d->span[d->nspan - 1];
        sp->first = d->ni;
        sp->vmin = d->nv;
    }
}

static void span_close(r_mesh *d)
{
    r_span *sp = &d->span[d->nspan - 1];
    sp->count = d->ni - sp->first;
    sp->vmax = d->nv > sp->vmin ? d->nv - 1 : sp->vmin;
    if (sp->count == 0)
        d->nspan--;
}

/* the sun on the ground at (x, z): 0..1 */
static float sun_at(const town *s, float x, float z)
{
    float gx = (x + GT_SV_HALF) * GT_SV_N / (2 * GT_SV_HALF) - 0.5f, gz = (z + GT_SV_HALF) * GT_SV_N / (2 * GT_SV_HALF) - 0.5f;
    int ix = (int)floorf(gx), iz = (int)floorf(gz);
    float fx = gx - ix, fz = gz - iz, v[4];
    int k;
    if (ix < 0 || iz < 0 || ix >= GT_SV_N - 1 || iz >= GT_SV_N - 1)
        return 1.0f;
    for (k = 0; k < 4; k++)
        v[k] = s->sunvis[(iz + (k >> 1)) * GT_SV_N + ix + (k & 1)] / 255.0f;
    return (v[0] * (1 - fx) + v[1] * fx) * (1 - fz) + (v[2] * (1 - fx) + v[3] * fx) * fz;
}

static void v3(float *r, float x, float y, float z)
{
    r[0] = x;
    r[1] = y;
    r[2] = z;
}

static uint8_t c8(float v) { return (uint8_t)(v <= 0 ? 0 : v >= 255 ? 255 : v + 0.5f); }

/* the light on a surface with normal n where the sun's share is sun and the sky's sky: the baker's, at most 1 */
static void light_at(const float *n, float sun, float sky, float *light)
{
    float cn = n[0] * GT_SUN_X + n[1] * GT_SUN_Y + n[2] * GT_SUN_Z, f = gt_facing(cn) * sun;
    float a = sky * (0.80f + 0.30f * n[1]), b = n[1] < 0 ? -n[1] : 0;
    light[0] = GT_AMB_R * a + GT_SUN_R * f + 0.12f * b;
    light[1] = GT_AMB_G * a + GT_SUN_G * f + 0.10f * b;
    light[2] = GT_AMB_B * a + GT_SUN_B * f + 0.10f * b;
    gt_fit(light);
}

/* Append a model's vertices, placed: p' = at + R (part (v)), lit. Returns 0, or -1 when full. */
typedef struct place {
    float at[3], fwd[3], right[3];      /* the model's frame in the world: x forward, z right */
    float part_rot[9], part_at[3], scale;   /* a part's own turn (a wheel's), then where it sits on the model */
    uint32_t paint, paint2, hair;
    float sun, sky, spec, view[3];
} place;

static int append(r_mesh *d, const tmodel *m, const place *pl)
{
    static const float L[3] = { GT_SUN_X, GT_SUN_Y, GT_SUN_Z };
    int base = d->nv, k;
    float hx = L[0] + pl->view[0], hy = L[1] + pl->view[1], hz = L[2] + pl->view[2], hl = sqrtf(hx * hx + hy * hy + hz * hz);
    if (d->nv + (int)m->m.nverts > d->max_v || d->ni + (int)m->m.nindices > d->max_i)
        return -1;
    span_room(d, (int)m->m.nverts);
    base = d->nv;
    hx /= hl, hy /= hl, hz /= hl;
    for (k = 0; k < (int)m->m.nverts; k++) {
        const gt_vtx *v = &m->v[k];
        r_vtx *o = &d->v[d->nv++];
        float p[3], n[3], q[3], wn[3], light[3], spec = 0;
        uint32_t col;
        int j;
        for (j = 0; j < 3; j++) {       /* the part's turn, scale and place on the model */
            q[j] = pl->part_rot[j * 3] * v->pos[0] + pl->part_rot[j * 3 + 1] * v->pos[1] + pl->part_rot[j * 3 + 2] * v->pos[2];
            n[j] = pl->part_rot[j * 3] * v->nrm[0] + pl->part_rot[j * 3 + 1] * v->nrm[1] + pl->part_rot[j * 3 + 2] * v->nrm[2];
            p[j] = q[j] * pl->scale + pl->part_at[j];
        }
        for (j = 0; j < 3; j++) {       /* then the model's: x forward, y up, z right */
            o->pos[j] = pl->at[j] + pl->fwd[j] * p[0] + (j == 1 ? p[1] : 0) + pl->right[j] * p[2];
            wn[j] = pl->fwd[j] * n[0] + (j == 1 ? n[1] : 0) + pl->right[j] * n[2];
            o->nrm[j] = wn[j];
        }
        o->uv0[0] = v->uv0[0];
        o->uv0[1] = v->uv0[1];
        o->uv1[0] = o->uv1[1] = 0;
        if (v->rgba[3] == 2) {          /* a lamp: its own colour */
            memcpy(o->rgba, v->rgba, 3);
            o->rgba[3] = 255;
            continue;
        }
        light_at(wn, pl->sun, pl->sky, light);
        if (pl->spec > 0) {             /* a toy's plastic glint */
            spec = wn[0] * hx + wn[1] * hy + wn[2] * hz;
            spec = spec > 0 ? spec : 0;
            spec *= spec;
            spec *= spec;
            spec *= spec;
            spec *= spec;
            spec *= pl->spec * pl->sun;
        }
        col = v->rgba[3] == 1 ? pl->paint : v->rgba[3] == 3 ? pl->paint2 : v->rgba[3] == 4 ? pl->hair
            : ((uint32_t)v->rgba[0] << 16 | (uint32_t)v->rgba[1] << 8 | v->rgba[2]);
        if (v->rgba[3] == 1 && pl->paint == 0xFFFFFFFFu)
            col = (uint32_t)v->rgba[0] << 16 | (uint32_t)v->rgba[1] << 8 | v->rgba[2];
        o->rgba[0] = c8(((col >> 16) & 255) * light[0] + spec);
        o->rgba[1] = c8(((col >> 8) & 255) * light[1] + spec);
        o->rgba[2] = c8((col & 255) * light[2] + spec);
        o->rgba[3] = 255;
    }
    for (k = 0; k < (int)m->m.nindices; k++)
        d->idx[d->ni++] = (uint16_t)(base + m->ix[k]);
    return 0;
}

/* empty, its first span open */
static void dyn_reset(r_mesh *d)
{
    d->nv = d->ni = 0;
    d->nspan = 1;
    d->span[0].first = d->span[0].vmin = 0;
    d->span[0].count = d->span[0].vmax = 0;
}

static void sprite(r_mesh *d, const float *c, const float *rx, const float *ry, float w, float h, const uint8_t *rgb)
{
    int k, base;
    if (d->nv + 4 > d->max_v || d->ni + 6 > d->max_i)
        return;
    span_room(d, 4);
    base = d->nv;
    for (k = 0; k < 4; k++) {
        r_vtx *o = &d->v[d->nv++];
        float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, sy = k >= 2 ? 1.0f : -1.0f;
        int j;
        for (j = 0; j < 3; j++)
            o->pos[j] = c[j] + rx[j] * sx * w + ry[j] * sy * h;
        o->nrm[0] = o->nrm[2] = 0, o->nrm[1] = 1;
        memcpy(o->rgba, rgb, 3);
        o->rgba[3] = 255;
        o->uv0[0] = sx > 0 ? 1.0f : 0.0f;
        o->uv0[1] = sy > 0 ? 0.0f : 1.0f;
        o->uv1[0] = o->uv1[1] = 0;
    }
    d->idx[d->ni++] = (uint16_t)base;
    d->idx[d->ni++] = (uint16_t)(base + 1);
    d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)base;
    d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)(base + 3);
}

static void place_upright(place *p, const float *at, float yaw, float scale)
{
    memset(p, 0, sizeof *p);
    memcpy(p->at, at, sizeof p->at);
    v3(p->fwd, cosf(yaw), 0, sinf(yaw));
    v3(p->right, -sinf(yaw), 0, cosf(yaw));
    p->part_rot[0] = p->part_rot[4] = p->part_rot[8] = 1;
    p->scale = scale;
    p->sun = 1;
    p->sky = 1;
}

static uint32_t rgb3(const uint8_t *c) { return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]; }
static const uint32_t hairs[4] = { 0x3A2A20u, 0x8A5A30u, 0xE0B860u, 0x26262Cu };

/* A billboard: a quad from a foot, turned to the camera about the vertical, its corners lit by where they face;
 * a person's in two (the body in its clothes' colour, the head as painted). */
static void billboard(r_mesh *d, const gt_sprite *sp, const float *foot, float size, const float *rxh, const float *tocam,
                      uint32_t tint, float sun, float sky, float split, uint32_t tint2)
{
    float w = sp->half_w * size, h = sp->h * size;
    int part;
    for (part = 0; part < (split > 0 ? 2 : 1); part++) {
        float y0 = part ? split : 0, y1 = split > 0 && !part ? split : 1;
        uint32_t col = part ? tint2 : tint;
        int k, base;
        if (d->nv + 4 > d->max_v || d->ni + 6 > d->max_i)
            return;
        span_room(d, 4);
        base = d->nv;
        for (k = 0; k < 4; k++) {
            r_vtx *o = &d->v[d->nv++];
            float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, fy = k >= 2 ? y1 : y0, n[3], light[3], l;
            int j;
            for (j = 0; j < 3; j++)
                o->pos[j] = foot[j] + rxh[j] * sx * w + (j == 1 ? fy * h : 0);
            /* the corner's face: out to its side, towards the camera, up at the top */
            for (j = 0; j < 3; j++)
                n[j] = rxh[j] * sx * 0.75f + tocam[j] * 0.55f;
            n[1] = fy > 0.5f ? 0.65f : -0.05f;
            l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            n[0] /= l, n[1] /= l, n[2] /= l;
            memcpy(o->nrm, n, sizeof o->nrm);
            light_at(n, sun, sky, light);
            o->rgba[0] = c8(((col >> 16) & 255) * light[0]);
            o->rgba[1] = c8(((col >> 8) & 255) * light[1]);
            o->rgba[2] = c8((col & 255) * light[2]);
            o->rgba[3] = 255;
            o->uv0[0] = sx > 0 ? sp->uv[2] : sp->uv[0];
            o->uv0[1] = sp->uv[3] + (sp->uv[1] - sp->uv[3]) * fy;
            o->uv1[0] = o->uv1[1] = 0;
        }
        d->idx[d->ni++] = (uint16_t)base;
        d->idx[d->ni++] = (uint16_t)(base + 1);
        d->idx[d->ni++] = (uint16_t)(base + 2);
        d->idx[d->ni++] = (uint16_t)base;
        d->idx[d->ni++] = (uint16_t)(base + 2);
        d->idx[d->ni++] = (uint16_t)(base + 3);
    }
}

/* The trees and people placed by the town and the farmland: into s->dprops (trees: the props atlas) and s->dyn
 * (people: the vehicle atlas); billboards past the haze's start into s->dprops_far. */
static void build_insts(town *s, const float pl[6][4], const float *eye, const float *rxh, const float *fwdh)
{
    int i;
    float tocam[3];
    v3(tocam, -fwdh[0], 0, -fwdh[2]);
    for (i = 0; i < s->ninsts; i++) {
        const gt_inst *in = &s->insts[i];
        int person = in->kind == GT_IN_PERSON, spr = in->kind;
        const gt_sprite *sp = &s->sprite[spr];
        float c[3], d, h = sp->h * in->size, sun = in->sun / 255.0f, sky = in->sky / 255.0f;
        v3(c, in->pos[0], in->pos[1] + 0.5f * h, in->pos[2]);
        d = sqrtf((c[0] - eye[0]) * (c[0] - eye[0]) + (c[1] - eye[1]) * (c[1] - eye[1]) + (c[2] - eye[2]) * (c[2] - eye[2]));
        if (d > s->fog_end + 20 || !sphere_visible(pl, c, 0.5f * h + sp->half_w * in->size))
            continue;
        if ((in->flags & GT_INF_FAR) || d > (person ? PERSON_MID : TREE_MID)) {
            r_mesh *m = d + 0.5f * h > s->fog_start ? &s->dprops_far : &s->dprops;
            if (person)
                billboard(m, sp, in->pos, in->size, rxh, tocam, rgb3(in->rgb), sun, sky, 0.75f, 0xFFFFFFu);
            else
                billboard(m, sp, in->pos, in->size, rxh, tocam, rgb3(in->rgb), sun, sky, 0, 0);
        } else {
            static const int near_m[GT_IN_KINDS] = { GT_MOD_LOLLY, GT_MOD_CONE, GT_MOD_OAK, GT_MOD_PERSON };
            static const int mid_m[GT_IN_KINDS] = { GT_MOD_LOLLY_MID, GT_MOD_CONE_MID, GT_MOD_OAK_MID, GT_MOD_PERSON_MID };
            int near_ = d < (person ? PERSON_NEAR : TREE_NEAR);
            place p;
            place_upright(&p, in->pos, in->yaw, in->size);
            p.paint = rgb3(in->rgb);
            p.paint2 = rgb3(in->rgb2);
            p.hair = hairs[in->rgb[3] & 3];
            p.sun = sun;
            p.sky = sky;
            append(person ? &s->dyn : &s->dprops, &s->models[near_ ? near_m[spr] : mid_m[spr]], &p);
        }
    }
}

/* the people walking the square */
static void build_walkers(town *s, float t, const float pl[6][4], const float *eye, const float *rxh, const float *fwdh)
{
    int i;
    float tocam[3];
    v3(tocam, -fwdh[0], 0, -fwdh[2]);
    for (i = 0; i < NWALK; i++) {
        const walker *w = &walkers[i];
        float x, z, dx, dz, at[3], c[3], d, ph = (w->s0 + fabsf(w->v) * t) * 5.2f;
        place p;
        walker_at(w, t, &x, &z, &dx, &dz);
        v3(at, x, GT_KERB + 0.04f * fabsf(sinf(ph)), z);
        v3(c, x, 0.8f, z);
        d = sqrtf((c[0] - eye[0]) * (c[0] - eye[0]) + (c[1] - eye[1]) * (c[1] - eye[1]) + (c[2] - eye[2]) * (c[2] - eye[2]));
        if (!sphere_visible(pl, c, 1.0f))
            continue;
        if (d > PERSON_MID) {
            billboard(d > s->fog_start ? &s->dprops_far : &s->dprops, &s->sprite[GT_SPR_PERSON], at, w->size, rxh,
                      tocam, w->top, sun_at(s, x, z), 0.95f, 0.75f, 0xFFFFFFu);
            continue;
        }
        place_upright(&p, at, atan2f(dz, dx), w->size);
        /* a toy's waddle: a sway side to side as it goes */
        {
            float sw = 0.07f * sinf(ph * 0.5f), cs = cosf(sw), sn = sinf(sw);
            p.part_rot[0] = 1, p.part_rot[1] = 0, p.part_rot[2] = 0;
            p.part_rot[3] = 0, p.part_rot[4] = cs, p.part_rot[5] = -sn;
            p.part_rot[6] = 0, p.part_rot[7] = sn, p.part_rot[8] = cs;
        }
        p.paint = w->top;
        p.paint2 = w->legs;
        p.hair = hairs[w->hair & 3];
        p.sun = sun_at(s, x, z);
        p.sky = 0.95f;
        append(&s->dyn, &s->models[d < PERSON_NEAR ? GT_MOD_PERSON : GT_MOD_PERSON_MID], &p);
    }
}

/* The vehicles, their shadows and lamps: into s->dyn, s->blob and (lamps, pools) s->spr. */
static void build_vehicles(town *s, float t, const float pl[6][4], const float *eye, const float *rx, const float *ry)
{
    static const int body_near[4] = { GT_MOD_CAR, GT_MOD_BUS, GT_MOD_VAN, GT_MOD_TRUCK };
    static const int body_far[4] = { GT_MOD_CAR_FAR, GT_MOD_BUS_FAR, GT_MOD_VAN_FAR, GT_MOD_TRUCK_FAR };
    int i, k;
    r_mesh *d;
    for (i = 0; i < NVEH; i++) {
        const vehicle *ve = &fleet[i];
        float x, z, dx, dz, steer, dist, c[3], dd, sun;
        int body, wheel, nwheels;
        place p;
        veh_at(ve, t, &x, &z, &dx, &dz, &steer, &dist);
        v3(c, x, 1.0f, z);
        dd = sqrtf((x - eye[0]) * (x - eye[0]) + (z - eye[2]) * (z - eye[2]) + (1 - eye[1]) * (1 - eye[1]));
        if (!sphere_visible(pl, c, ve->kind == V_BUS ? 5.5f : 3.0f))
            continue;
        d = dd + 5.0f > s->fog_start ? &s->dyn_far : &s->dyn;
        body = dd < CAR_LOD ? body_near[ve->kind] : body_far[ve->kind];
        wheel = dd < CAR_LOD ? GT_MOD_WHEEL : GT_MOD_WHEEL_FAR;
        sun = sun_at(s, x, z);
        memset(&p, 0, sizeof p);
        v3(p.at, x, 0, z);
        v3(p.fwd, dx, 0, dz);
        v3(p.right, -dz, 0, dx);
        p.paint = ve->paint;
        p.sun = sun;
        p.sky = 1;
        p.spec = 110.0f;
        v3(p.view, eye[0] - x, eye[1] - 1, eye[2] - z);
        {
            float l = sqrtf(p.view[0] * p.view[0] + p.view[1] * p.view[1] + p.view[2] * p.view[2]);
            p.view[0] /= l, p.view[1] /= l, p.view[2] /= l;
        }
        nwheels = dd < CAR_WHEELS ? (int)s->models[body].m.nwheels : 0;
        p.part_rot[0] = p.part_rot[4] = p.part_rot[8] = 1;
        p.scale = 1;
        if (append(d, &s->models[body], &p) < 0)
            break;
        for (k = 0; k < nwheels; k++) {
            const gt_model *m = &s->models[body].m;
            /* the wheel: spun about its axle, turned to the left side's outward face, steered (front ones) */
            float right = m->wheel[k][2] > 0 ? 1.0f : -1.0f, spin = -right * dist / m->wr;
            float st = k < 2 ? -0.9f * atanf(2.3f * steer) : 0, yaw = st + (right > 0 ? 0 : PI_F);
            float cs = cosf(spin), ss = sinf(spin), cy = cosf(yaw), sy = sinf(yaw);
            /* R = Ry(yaw) Rz(spin) */
            p.part_rot[0] = cy * cs, p.part_rot[1] = -cy * ss, p.part_rot[2] = sy;
            p.part_rot[3] = ss, p.part_rot[4] = cs, p.part_rot[5] = 0;
            p.part_rot[6] = -sy * cs, p.part_rot[7] = sy * ss, p.part_rot[8] = cy;
            memcpy(p.part_at, m->wheel[k], sizeof p.part_at);
            p.scale = m->wr;
            if (append(d, &s->models[wheel], &p) < 0)
                break;
        }
        /* its shadow: a soft dark patch, pushed a little away from the low sun */
        if (dd < 90.0f) {
            r_mesh *b = &s->blob;
            const gt_model *m = &s->models[body].m;
            float hl = m->half_len + 0.5f, hw = m->half_wid + 0.45f, ox = -GT_SUN_X * 0.5f, oz = -GT_SUN_Z * 0.5f;
            int base, j;
            span_room(b, 4);
            base = b->nv;
            for (j = 0; j < 4; j++) {
                r_vtx *o = &b->v[b->nv++];
                float a = (j == 1 || j == 2) ? hl : -hl, w = j >= 2 ? hw : -hw;
                o->pos[0] = x + dx * a - dz * w + ox;
                o->pos[1] = 0.05f;
                o->pos[2] = z + dz * a + dx * w + oz;
                o->nrm[0] = o->nrm[2] = 0, o->nrm[1] = 1;
                o->rgba[0] = o->rgba[1] = o->rgba[2] = o->rgba[3] = 255;
                o->uv0[0] = (j == 1 || j == 2) ? 1.0f : 0.0f;
                o->uv0[1] = j >= 2 ? 1.0f : 0.0f;
                o->uv1[0] = o->uv1[1] = 0;
            }
            b->idx[b->ni++] = (uint16_t)base, b->idx[b->ni++] = (uint16_t)(base + 2), b->idx[b->ni++] = (uint16_t)(base + 1);
            b->idx[b->ni++] = (uint16_t)base, b->idx[b->ni++] = (uint16_t)(base + 3), b->idx[b->ni++] = (uint16_t)(base + 2);
        }
        /* head and tail lamps, the pool ahead on the road: dusk, so they show */
        {
            const gt_model *m = &s->models[body].m;
            float fade = 1.0f - (dd - s->fog_start) / (s->fog_end - s->fog_start), q[3];
            uint8_t head[3], tail[3], pool[3];
            int j;
            fade = fade > 1 ? 1 : fade < 0 ? 0 : fade;
            head[0] = c8(255 * fade), head[1] = c8(240 * fade), head[2] = c8(200 * fade);
            tail[0] = c8(240 * fade), tail[1] = c8(44 * fade), tail[2] = c8(30 * fade);
            pool[0] = c8(130 * fade), pool[1] = c8(112 * fade), pool[2] = c8(74 * fade);
            for (j = 0; j < 2; j++) {
                for (k = 0; k < 3; k++)
                    q[k] = p.at[k] + p.fwd[k] * m->head[j][0] + (k == 1 ? m->head[j][1] : 0) + p.right[k] * m->head[j][2];
                sprite(&s->spr, q, rx, ry, 0.75f, 0.75f, head);
                for (k = 0; k < 3; k++)
                    q[k] = p.at[k] + p.fwd[k] * m->tail[j][0] + (k == 1 ? m->tail[j][1] : 0) + p.right[k] * m->tail[j][2];
                sprite(&s->spr, q, rx, ry, 0.38f, 0.38f, tail);
            }
            if (dd < 80.0f) {
                float fwd[3], side[3];
                v3(q, x + dx * (m->half_len + 5.0f), 0.07f, z + dz * (m->half_len + 5.0f));
                v3(fwd, dx, 0, dz);
                v3(side, -dz, 0, dx);
                sprite(&s->spr, q, side, fwd, m->half_wid + 1.0f, 5.0f, pool);
            }
        }
    }
}

/* the windmill's sails, turning */
static void build_sails(town *s, float t, const float pl[6][4], const float *eye)
{
    const float *h = s->head.mill;
    float a = t * 0.85f, cs = cosf(a), sn = sinf(a), c[3], d;
    place p;
    v3(c, h[0], h[1], h[2]);
    d = sqrtf((c[0] - eye[0]) * (c[0] - eye[0]) + (c[1] - eye[1]) * (c[1] - eye[1]) + (c[2] - eye[2]) * (c[2] - eye[2]));
    if (d > s->fog_end + 20 || !sphere_visible(pl, c, 9.0f))
        return;
    place_upright(&p, c, h[3], 1.0f);
    p.part_rot[0] = 1, p.part_rot[1] = 0, p.part_rot[2] = 0;     /* about x, the hub's axis */
    p.part_rot[3] = 0, p.part_rot[4] = cs, p.part_rot[5] = -sn;
    p.part_rot[6] = 0, p.part_rot[7] = sn, p.part_rot[8] = cs;
    p.paint = 0xFFFFFFFFu;
    p.sun = 1;
    p.sky = 1;
    append(d + 9.0f > s->fog_start ? &s->dyn_far : &s->dyn, &s->models[GT_MOD_SAILS], &p);
}

static void town_frame(tctx *t, int f)
{
    town *s = (town *)t->p;
    float time = f / GT_FPS, eye[3], at[3], fovy, pl[6][4], rx[3], ry[3], rxh[3], fwdh[3], l;
    static const float up[3] = { 0, 1, 0 };
    uint32_t draws0 = dgk_gfx_draws, tris0 = dgk_gfx_tris;
    r_cam cam;
    int k;
    camera(time, eye, at, &fovy);
    s->fog_start = 150.0f + 0.6f * eye[1];      /* (the haze thins as the camera rises: the town stays clear) */
    s->fog_end = 470.0f + 1.6f * eye[1];
    r_cam_persp(&cam, fovy, (float)gb.w / (float)gb.h, ZNEAR, ZFAR);
    r_cam_look(&cam, eye, at, up);
    planes_of(&cam.proj, &cam.view, pl);
    v3(rx, cam.view.m[0], cam.view.m[4], cam.view.m[8]);
    v3(ry, cam.view.m[1], cam.view.m[5], cam.view.m[9]);
    v3(fwdh, at[0] - eye[0], 0, at[2] - eye[2]);
    l = sqrtf(fwdh[0] * fwdh[0] + fwdh[2] * fwdh[2]);
    fwdh[0] /= l, fwdh[2] /= l;
    v3(rxh, -fwdh[2], 0, fwdh[0]);
    gt_horizon(gt_toward(fwdh[0], fwdh[2]), s->fog_view);
    r_clear(s->fog_view[0], s->fog_view[1], s->fog_view[2], 1);
    fog_rgb(s->fog_view);
    r_texenv(0, GL_MODULATE);
    r_texenv(1, GL_MODULATE);
    draw_sky(s, &cam, eye, pl, 0);
    /* the sun: a disc and a wide glow, low in the west-south-west, drawn with the sky (the clouds over it) */
    {
        static const uint8_t disc[3] = { 255, 220, 150 }, glow[3] = { 190, 104, 50 }, halo[3] = { 70, 40, 30 };
        float c[3];
        mat4 m;
        dyn_reset(&s->spr);
        v3(c, GT_SUN_X * 450.0f, GT_SUN_Y * 450.0f, GT_SUN_Z * 450.0f);
        sprite(&s->spr, c, rx, ry, 260.0f, 170.0f, halo);
        sprite(&s->spr, c, rx, ry, 110.0f, 110.0f, glow);
        sprite(&s->spr, c, rx, ry, 18.0f, 18.0f, disc);
        m4_identity(&m);
        m4_translate(&m, eye[0], eye[1], eye[2]);
        r_cam_load(&cam, &m);
        r_depth(0, 0);
        r_blend(R_BLEND_ADD);
        r_tex(0, s->tex[GT_T_GLOW]);
        r_tex(1, 0);
        span_close(&s->spr);
        r_mesh_draw_map(&s->spr, 0, -1, 0, 1);
        r_blend(R_BLEND_OFF);
        r_depth(1, 1);
    }
    draw_sky(s, &cam, eye, pl, 1);
    s->t_sky = (int)(dgk_gfx_tris - tris0);
    draw_cells(s, &cam, pl, eye);
    s->t_world = (int)(dgk_gfx_tris - tris0) - s->t_sky;
    /* what moves or turns to the camera: trees, people, vehicles, the sails */
    r_cam_load(&cam, NULL);
    dyn_reset(&s->dyn);
    dyn_reset(&s->dprops);
    dyn_reset(&s->dyn_far);
    dyn_reset(&s->dprops_far);
    dyn_reset(&s->blob);
    dyn_reset(&s->spr);
    build_insts(s, pl, eye, rxh, fwdh);
    build_walkers(s, time, pl, eye, rxh, fwdh);
    build_vehicles(s, time, pl, eye, rx, ry);
    build_sails(s, time, pl, eye);
    span_close(&s->dprops);
    span_close(&s->dyn);
    span_close(&s->dprops_far);
    span_close(&s->dyn_far);
    fog_rgb(s->fog_view);
    for (k = 0; k < 2; k++) {           /* the near ones clear, those past the haze's start in it */
        r_mesh *dp = k ? &s->dprops_far : &s->dprops, *dv = k ? &s->dyn_far : &s->dyn;
        fog(s, k);
        if (dp->ni) {
            r_tex(0, s->tex[GT_T_PROPS]);
            r_tex(1, 0);
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GEQUAL, 0.5f);
            r_mesh_draw_map(dp, 0, -1, 0, 1);
            glDisable(GL_ALPHA_TEST);
        }
        if (dv->ni) {
            r_tex(0, s->tex[GT_T_VEHICLE]);
            r_tex(1, 0);
            r_mesh_draw_map(dv, 0, -1, 0, 1);
        }
    }
    fog(s, 0);
    span_close(&s->blob);
    if (s->blob.ni) {
        r_depth(1, 0);
        r_blend(R_BLEND_MUL);
        r_tex(0, s->tex[GT_T_BLOB]);
        r_mesh_draw_map(&s->blob, 0, -1, 0, 0);
    }
    /* the glows: street lamps and their pools on the ground, then the vehicles' lamps and pools (already in spr) */
    for (k = 0; k < s->nlamps; k++) {
        const gt_lamp *lp = &s->lamps[k];
        float d = sqrtf((lp->pos[0] - eye[0]) * (lp->pos[0] - eye[0]) + (lp->pos[1] - eye[1]) * (lp->pos[1] - eye[1]) +
                        (lp->pos[2] - eye[2]) * (lp->pos[2] - eye[2]));
        float fade = 1.0f - (d - s->fog_start) / (s->fog_end - s->fog_start), g[3];
        uint8_t c[3];
        if (!sphere_visible(pl, lp->pos, 6.0f))
            continue;
        fade = (fade > 1 ? 1 : fade < 0 ? 0 : fade) * 0.9f;
        c[0] = c8(lp->rgba[0] * fade), c[1] = c8(lp->rgba[1] * fade), c[2] = c8(lp->rgba[2] * fade);
        sprite(&s->spr, lp->pos, rx, ry, 1.7f, 1.7f, c);
        if (d < 90.0f) {                /* its pool of light on the ground */
            static const float gx[3] = { 1, 0, 0 }, gz[3] = { 0, 0, 1 };     /* (z then x: facing up) */
            float k2 = fade * (d < 60.0f ? 1.0f : (90.0f - d) / 30.0f);
            v3(g, lp->pos[0], lp->ground + 0.06f, lp->pos[2]);
            c[0] = c8(185 * k2), c[1] = c8(132 * k2), c[2] = c8(66 * k2);
            sprite(&s->spr, g, gz, gx, 5.5f, 5.5f, c);
        }
    }
    span_close(&s->spr);
    if (s->spr.ni) {
        r_depth(1, 0);
        r_blend(R_BLEND_ADD);
        r_tex(0, s->tex[GT_T_GLOW]);
        r_mesh_draw_map(&s->spr, 0, -1, 0, 1);
    }
    r_blend(R_BLEND_OFF);
    r_depth(1, 1);
    /* the frame's work: the timed frames' sums, then the note when the timing is over */
    {
        int draws = (int)(dgk_gfx_draws - draws0), tris = (int)(dgk_gfx_tris - tris0);
        if (s->log)                     /* GTOWN_LOG=1: each frame's work, to find the busiest views */
        {
            int lit = 0, m;
            for (m = 0; m <= GT_M_LIT_LAST; m++)
                lit += s->mat_tris[m];
            dgk_log("GT-FRAME %d tris=%d draws=%d sky=%d world=%d rest=%d (lit %d props %d far %d dyn %d+%d)", f, tris,
                    draws, s->t_sky, s->t_world, tris - s->t_sky - s->t_world, lit, s->mat_tris[GT_M_PROPS],
                    s->mat_tris[GT_M_FAR], (s->dprops.ni + s->dprops_far.ni) / 3, (s->dyn.ni + s->dyn_far.ni) / 3);
            memset(s->mat_tris, 0, sizeof s->mat_tris);
        }
        if (gb.phase == GB_PHASE_TIMED) {
            s->draws += draws;
            s->frames++;
            if (draws > s->draws_max)
                s->draws_max = draws;
            if (tris > s->tris_max)
                s->tris_max = tris;
            t->tris_drawn += tris;
        } else if (gb.phase == GB_PHASE_AFTER && s->frames)
            snprintf(t->note, sizeof t->note, "passes=%d draws=%.1f draws_max=%d tris_max=%d", s->two_pass ? 2 : 1,
                     s->draws / s->frames, s->draws_max, s->tris_max);
    }
}

const test_impl impl_gbtown = { town_setup, town_frame, town_done };
