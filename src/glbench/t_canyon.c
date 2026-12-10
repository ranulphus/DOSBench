/* t_canyon.c - GCANY, "Canyon": GLBENCH's base-tier (DX5) game test (docs/tests.md). A desert canyon at midday,
 * made and lit on the host by tools/gen/canyongen.c (GCANY.PAK beside the program; gcany.h), flown through for
 * 35 s at 25 story frames a second behind a red biplane: low over the desert, a dive into the canyon, under a
 * natural bridge, between hoodoos, under a timber trestle as a little train crosses it, past a ranch on the
 * river, a climb out over the mesas into a panorama. Frame n is a pure function of n.
 *
 * The DX5 look, within what every one-unit card draws (the G100, the ViRGE's limits):
 *   land       one texture over baked vertex colours (MODULATE): banded strata up the cliffs, sand and grit on
 *              the flats; chunks with a near and a far level of detail (the far one skirted), the far ring past
 *              them; culled by the frustum and, from inside the canyon, the plateau's flat chunks by the rim
 *   haze       no GL fog: past GC_HAZE_START the vertex colours are drawn towards the horizon's on the CPU, the
 *              hazed batches copied into a few shared windows of 256 vertices (fewer draws)
 *   craft      the biplane, its propeller, the train, the hawks: built each frame on the CPU from the pack's
 *              models, lit there by the sun (in the canyon's shadow where the ground grid says so), the sky and
 *              the rock's bounce, with a glint
 *   cut-outs   cacti, sage, cottonwoods, junipers (billboards turned to the camera about the vertical), the
 *              trestle's and the windmill's timber lattices, a corral, the windmill's turning wheel: one bit of
 *              alpha, blended (SRC_ALPHA, ONE_MINUS_SRC_ALPHA; no alpha test), depth writes off, sorted back
 *              to front
 *   soft       the craft's blob shadow, dust from its shadow over sand, the engine's smoke, the propeller's
 *              blur: a puff texture whose cells are four opacities (the vertex alpha stays 1: on the ViRGE
 *              MODULATE's alpha is the texel's or the vertex's, not their product)
 * One pass a surface: the same picture at every tier. */
#include "gb.h"
#include "gcany.h"
#include "dgk/gfx.h"
#include "dgk/log.h"
#include "dgk/pak.h"
#include "dgk/path.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define CAPTURE 505                     /* the fixed frame: the trestle, the train over it, the craft under it */
#define ZNEAR 1.5f
#define ZFAR 7600.0f
#define HAZE_V 30000                    /* the hazed copies' vertices a frame, at most (each material) */
#define HAZE_I 60000
#define DYN_V 4096
#define DYN_I 8192
#define CUT_MAX 900                     /* cut-out quads a frame */
#define SOFT_MAX 260
#define NMAT 4                          /* rock, ground, water, wood: the hazed copies' materials */

typedef struct cbat {
    r_mesh mesh;
    int mat, lod, cell, flags;
} cbat;

typedef struct cmodel {
    gc_model m;
    gc_vtx *v;
    uint16_t *ix;
} cmodel;

typedef struct cutq {                   /* a cut-out to sort: a plant, a fixed quad, the windmill's wheel */
    float d2;
    int kind, i;
} cutq;

typedef struct canyon {
    gc_head head;
    gc_cell *cells;
    cbat *b;
    int nb;
    GLuint tex[GC_T_COUNT];
    cmodel models[GC_MODELS];
    gc_inst *insts;
    int ninsts;
    int *inst_cell;
    gc_quad *quads;
    int nquads;
    gc_sprite sprite[GC_IN_KINDS];
    gc_ground *ground;
    uint8_t *gkinds;
    float (*track)[3];
    int ntrack;
    float trestle_s;                    /* the track's arc length over the gorge's middle */
    /* per frame */
    r_mesh haze[NMAT], dyn, cut, soft;
    int *cut_tex;                       /* each cut span's texture */
    cutq *order;
    int skip_plateau;
    float eye[3];
    /* the timed frames' work */
    double draws;
    int frames, draws_max, tris_max, tris_max_frame;
    int log, t_near, t_far, t_ring, n_near, n_far, t_kind[4];
} canyon;

static float maxf(float a, float b) { return a > b ? a : b; }   /* (DJGPP's libm has no fmaxf) */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float smooth01(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static void v3(float *r, float x, float y, float z) { r[0] = x, r[1] = y, r[2] = z; }
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(float *r, const float *a, const float *b)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    r[0] = x, r[1] = y, r[2] = z;
}
static float norm3(float *v)
{
    float l = sqrtf(dot3(v, v));
    if (l > 0)
        v[0] /= l, v[1] /= l, v[2] /= l;
    return l;
}
static uint8_t c8(float v) { return (uint8_t)(v <= 0 ? 0 : v >= 255 ? 255 : v + 0.5f); }
static uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
static float hashf(uint32_t a) { return (float)(hash32(a * 0x9E3779B9u + 0x632BE5ABu) & 0xFFFF) / 65535.0f; }

/* ---- Loading -------------------------------------------------------------------------------------------- */
static GLuint upload(const uint8_t *base, const gc_image *im)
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
    if (im->flags & GC_IMG_MIPMAP)
        flags |= R_TEX_MIPMAP;
    if (im->flags & GC_IMG_CUTOUT)
        flags |= R_TEX_CUTOUT;
    if (im->flags & GC_IMG_CLAMP)
        flags |= R_TEX_CLAMP;
    t = r_tex_make(rgba, im->w, im->h, flags);
    free(rgba);
    return t;
}

static int mesh_from(r_mesh *m, const gc_vtx *v, int nv, const uint16_t *ix, int ni)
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

#define SEC(var, type, fourcc, k) (var = (type)dgk_pak_section(&pak, fourcc, &sz[k]))

static int load(canyon *s, tctx *t)
{
    dgk_pak pak;
    const gc_head *h;
    const gc_cell *cells;
    const gc_batch *bt;
    const gc_vtx *vx;
    const uint16_t *ix;
    const uint8_t *im;
    const gc_model *mods;
    const gc_inst *in;
    const gc_quad *qd;
    const gc_sprite *sp;
    const gc_ground *gr;
    const uint8_t *kd;
    const float *tr;
    uint32_t sz[13];
    int k;
    if (dgk_pak_load(&pak, dgk_path(DGK_DATA, GC_PACK)) != 0) {
        snprintf(t->note, sizeof t->note, "why=no_%s", GC_PACK);
        return -1;
    }
    SEC(h, const gc_head *, GC_SEC_HEAD, 0);
    SEC(cells, const gc_cell *, GC_SEC_CELLS, 1);
    SEC(bt, const gc_batch *, GC_SEC_BATCHES, 2);
    SEC(vx, const gc_vtx *, GC_SEC_VERTS, 3);
    SEC(ix, const uint16_t *, GC_SEC_INDICES, 4);
    SEC(im, const uint8_t *, GC_SEC_IMAGES, 5);
    SEC(mods, const gc_model *, GC_SEC_MODELS, 6);
    SEC(in, const gc_inst *, GC_SEC_INSTS, 7);
    SEC(qd, const gc_quad *, GC_SEC_QUADS, 8);
    SEC(sp, const gc_sprite *, GC_SEC_SPRITES, 9);
    SEC(gr, const gc_ground *, GC_SEC_GROUND, 10);
    SEC(kd, const uint8_t *, GC_SEC_KINDS, 11);
    SEC(tr, const float *, GC_SEC_TRACK, 12);
    if (!h || !cells || !bt || !vx || !ix || !im || !mods || !in || !qd || !sp || !gr || !kd || !tr ||
        sz[0] < sizeof *h || h->version != GC_VERSION || sz[1] < h->ncells * sizeof *cells ||
        sz[2] < h->nbatches * sizeof *bt || sz[3] < h->nverts * sizeof *vx || sz[4] < h->nindices * 2 ||
        sz[6] < GC_MODELS * sizeof *mods || sz[7] < h->ninsts * sizeof *in || sz[8] < h->nquads * sizeof *qd ||
        sz[9] < GC_IN_KINDS * sizeof *sp || sz[10] < (uint32_t)GC_GR_N * GC_GR_N * sizeof *gr ||
        sz[11] < (uint32_t)GC_GR_N * GC_GR_N || sz[12] < h->ntrack * 12 || h->nimages < GC_T_COUNT) {
        dgk_pak_free(&pak);
        snprintf(t->note, sizeof t->note, "why=bad_%s", GC_PACK);
        return -1;
    }
    s->head = *h;
    s->cells = (gc_cell *)malloc(h->ncells * sizeof *cells);
    s->b = (cbat *)calloc(h->nbatches, sizeof *s->b);
    s->insts = (gc_inst *)malloc((h->ninsts + 1) * sizeof *in);
    s->inst_cell = (int *)malloc((h->ninsts + 1) * sizeof *s->inst_cell);
    s->quads = (gc_quad *)malloc((h->nquads + 1) * sizeof *qd);
    s->ground = (gc_ground *)malloc((size_t)GC_GR_N * GC_GR_N * sizeof *gr);
    s->gkinds = (uint8_t *)malloc((size_t)GC_GR_N * GC_GR_N);
    s->track = (float (*)[3])malloc((h->ntrack + 1) * 12);
    if (!s->cells || !s->b || !s->insts || !s->inst_cell || !s->quads || !s->ground || !s->gkinds || !s->track) {
        dgk_pak_free(&pak);
        return -1;
    }
    memcpy(s->cells, cells, h->ncells * sizeof *cells);
    memcpy(s->insts, in, h->ninsts * sizeof *in);
    s->ninsts = (int)h->ninsts;
    memcpy(s->quads, qd, h->nquads * sizeof *qd);
    s->nquads = (int)h->nquads;
    memcpy(s->sprite, sp, sizeof s->sprite);
    memcpy(s->ground, gr, (size_t)GC_GR_N * GC_GR_N * sizeof *gr);
    memcpy(s->gkinds, kd, (size_t)GC_GR_N * GC_GR_N);
    memcpy(s->track, tr, h->ntrack * 12);
    s->ntrack = (int)h->ntrack;
    for (k = 0; k < GC_T_COUNT; k++)
        if (!(s->tex[k] = upload(im, (const gc_image *)im + k)))
            break;
    for (k = 0; k < (int)h->nbatches; k++) {
        const gc_batch *b = &bt[k];
        s->b[k].mat = b->material;
        s->b[k].lod = b->lod;
        s->b[k].flags = b->flags;
        if (b->first_vertex + b->nverts > h->nverts || b->first_index + b->nindices > h->nindices ||
            mesh_from(&s->b[k].mesh, vx + b->first_vertex, (int)b->nverts, ix + b->first_index, (int)b->nindices) < 0)
            break;
        s->nb++;
    }
    for (k = 0; k < GC_MODELS; k++) {
        cmodel *m = &s->models[k];
        m->m = mods[k];
        m->v = (gc_vtx *)malloc(m->m.nverts * sizeof *m->v + 1);
        m->ix = (uint16_t *)malloc(m->m.nindices * 2 + 1);
        if (!m->v || !m->ix || m->m.first_vertex + m->m.nverts > h->nverts ||
            m->m.first_index + m->m.nindices > h->nindices)
            break;
        memcpy(m->v, vx + m->m.first_vertex, m->m.nverts * sizeof *m->v);
        memcpy(m->ix, ix + m->m.first_index, m->m.nindices * 2);
    }
    dgk_pak_free(&pak);
    if (k < GC_MODELS || s->nb != (int)s->head.nbatches || !s->tex[GC_T_COUNT - 1])
        return -1;
    /* each batch's cell, each plant's chunk */
    {
        int c;
        for (c = 0; c < (int)s->head.ncells; c++)
            for (k = 0; k < s->cells[c].nbatch; k++)
                s->b[s->cells[c].first_batch + k].cell = c;
        for (k = 0; k < s->ninsts; k++) {
            int cx = (int)floorf((s->insts[k].pos[0] + GC_HALF) / GC_CHUNK), cz = (int)floorf((s->insts[k].pos[2] + GC_HALF) / GC_CHUNK);
            cx = cx < 0 ? 0 : cx >= GC_CHUNKS ? GC_CHUNKS - 1 : cx;
            cz = cz < 0 ? 0 : cz >= GC_CHUNKS ? GC_CHUNKS - 1 : cz;
            s->inst_cell[k] = cz * GC_CHUNKS + cx;
        }
    }
    return 0;
}

/* ---- The ground grid ------------------------------------------------------------------------------------ */
static float grid_val(const canyon *s, float x, float z, int sun)
{
    float gxf = (x + GC_HALF) / GC_GR_STEP, gzf = (z + GC_HALF) / GC_GR_STEP, fx, fz, v[4];
    int i, j, k;
    gxf = clampf(gxf, 0, GC_GR_N - 1.001f), gzf = clampf(gzf, 0, GC_GR_N - 1.001f);
    i = (int)gxf, j = (int)gzf;
    fx = gxf - i, fz = gzf - j;
    for (k = 0; k < 4; k++) {
        const gc_ground *g = &s->ground[(size_t)(j + (k >> 1)) * GC_GR_N + i + (k & 1)];
        v[k] = (sun ? g->sun_y : g->y) * 0.1f;
    }
    return (v[0] * (1 - fx) + v[1] * fx) * (1 - fz) + (v[2] * (1 - fx) + v[3] * fx) * fz;
}

static int ground_kind(const canyon *s, float x, float z)
{
    int i = (int)((x + GC_HALF) / GC_GR_STEP + 0.5f), j = (int)((z + GC_HALF) / GC_GR_STEP + 0.5f);
    if (i < 0 || j < 0 || i >= GC_GR_N || j >= GC_GR_N)
        return GC_GK_ROCK;
    return s->gkinds[(size_t)j * GC_GR_N + i];
}

/* the sun at a point (0..1, soft over a few metres) and the sky it sees (less down in the canyon) */
static float sun_at(const canyon *s, const float *p)
{
    return smooth01((p[1] - grid_val(s, p[0], p[2], 1) + 1.5f) / 3.0f);
}
static float sky_at(const float *p)
{
    return clampf(0.58f + 0.42f * (p[1] + 95.0f) / 95.0f, 0.58f, 1.0f);
}

/* the light on a surface with normal n where the sun's share is sun and the sky's sky: the baker's, at most 1 */
static void light_at(const float *n, float sun, float sky, float *out)
{
    float f = clampf(n[0] * GC_SUN_X + n[1] * GC_SUN_Y + n[2] * GC_SUN_Z, 0, 1) * sun;
    float amb = sky * (0.62f + 0.38f * n[1]) + GC_FILL, bounce = (1 - sky) * 0.85f + (1 - fabsf(n[1])) * 0.25f;
    f = f > 0 ? (0.18f + 0.82f * f) * (f < 0.05f ? f / 0.05f : 1.0f) : 0;
    out[0] = GC_SUN_R * f * 1.04f + GC_AMB_R * amb + GC_BOUNCE_R * bounce;
    out[1] = GC_SUN_G * f * 1.04f + GC_AMB_G * amb + GC_BOUNCE_G * bounce;
    out[2] = GC_SUN_B * f * 1.04f + GC_AMB_B * amb + GC_BOUNCE_B * bounce;
    gc_fit(out);
}

/* ---- The camera ---------------------------------------------------------------------------------------- */
/* Shots: chases behind the craft (their offsets blended over a second as one gives way to the next), two fixed
 * cameras that watch it pass (the arch, the trestle: cuts in and out), the climb pulling back into the
 * panorama. */
typedef struct chase { float back, up, side, ahead, fovy, lside, drop; } chase;

static void chase_at(float t, const chase *c, float *eye, float *at)
{
    float p[3], f[3], u[3], sp, q[3], fq[3], uq[3], r[3];
    int k;
    /* the craft's smoothed way: where it was a moment ago, so the camera lags into turns */
    gc_plane_at(t, p, f, u, &sp);
    gc_plane_at(t - 0.30f, q, fq, uq, &sp);
    v3(r, -fq[2], 0, fq[0]);
    norm3(r);
    for (k = 0; k < 3; k++) {
        float flat = k == 1 ? 0 : fq[k];
        eye[k] = q[k] - flat * c->back + r[k] * c->side;
        at[k] = p[k] + f[k] * c->ahead + r[k] * c->lside;
    }
    eye[1] = q[1] - fq[1] * c->back * 0.6f + c->up;
    at[1] += c->up * 0.25f - c->drop;
}

static void shot_lerp(chase *o, const chase *a, const chase *b, float w)
{
    o->back = lerpf(a->back, b->back, w), o->up = lerpf(a->up, b->up, w), o->side = lerpf(a->side, b->side, w);
    o->ahead = lerpf(a->ahead, b->ahead, w), o->fovy = lerpf(a->fovy, b->fovy, w), o->lside = lerpf(a->lside, b->lside, w);
    o->drop = lerpf(a->drop, b->drop, w);
}

/* a fixed camera downstream of a place on the river, looking back up it, turning to follow the craft */
static void watch(float t, float s_place, float along, float left, float y, float look_y, float *eye, float *at,
                  float *fovy, float zoom)
{
    float x, z, dx, dz, p[3], f[3], u[3], sp, w, tgt[3];
    gc_river_at(s_place + along, &x, &z, &dx, &dz);
    v3(eye, x + dz * left, y, z - dx * left);
    gc_river_at(s_place, &x, &z, &dx, &dz);
    v3(tgt, x, look_y, z);
    gc_plane_at(t, p, f, u, &sp);
    /* the look: the place, drawn towards the craft as it comes */
    {
        float d = sqrtf((p[0] - eye[0]) * (p[0] - eye[0]) + (p[2] - eye[2]) * (p[2] - eye[2]));
        w = smooth01(1.0f - (d - 20.0f) / 160.0f) * 0.9f;
    }
    at[0] = lerpf(tgt[0], p[0], w), at[1] = lerpf(tgt[1], p[1], w), at[2] = lerpf(tgt[2], p[2], w);
    {   /* never straight up as it passes over: at most about 55 degrees */
        float hd = sqrtf((at[0] - eye[0]) * (at[0] - eye[0]) + (at[2] - eye[2]) * (at[2] - eye[2]));
        if (hd < 4.0f) {
            float fx = p[0] - eye[0], fz = p[2] - eye[2], l = sqrtf(fx * fx + fz * fz) + 1e-3f;
            at[0] = eye[0] + fx / l * 4.0f, at[2] = eye[2] + fz / l * 4.0f, hd = 4.0f;
        }
        if (at[1] > eye[1] + hd * 1.4f)
            at[1] = eye[1] + hd * 1.4f;
    }
    *fovy = zoom;
}

static void camera(float t, float *eye, float *at, float *fovy)
{
    static const chase low = { 12.0f, 3.2f, 2.0f, 8.0f, 58.0f, 0, 0 }, dive = { 17.0f, 8.0f, 4.0f, 14.0f, 58.0f, 0, 0 };
    static const chase gorge = { 11.0f, 2.6f, -2.0f, 10.0f, 62.0f, 0, 0 }, ranch = { 13.0f, 4.0f, 11.0f, 14.0f, 64.0f, -14.0f, 0 };
    static const chase climb0 = { 13.0f, 3.5f, 3.0f, 12.0f, 60.0f, 0, 0 }, pano = { 16.0f, 9.0f, 18.0f, 26.0f, 60.0f, 6.0f, 16.0f };
    chase c;
    if (t < GC_T_RIM - 1.0f)
        c = low;
    else if (t < GC_T_RIM + 1.0f)
        shot_lerp(&c, &low, &dive, smooth01((t - (GC_T_RIM - 1.0f)) / 2.0f));
    else if (t < 10.6f)
        c = dive;
    else if (t < 14.6f) {               /* the arch: from the river below it, downstream */
        watch(t, GC_S_ARCH, GC_CAM_ARCH_ALONG, GC_CAM_ARCH_LEFT, GC_WATER_Y + 5.0f, -70.0f, eye, at, fovy, 60.0f);
        return;
    } else if (t < 17.6f)
        c = gorge;
    else if (t < 22.2f) {               /* the trestle: from the bank downstream, looking up at it */
        watch(t, GC_S_TRESTLE, GC_CAM_TRESTLE_ALONG, GC_CAM_TRESTLE_LEFT, -86.0f, -68.0f, eye, at, fovy, 58.0f);
        return;
    } else if (t < 23.2f)
        shot_lerp(&c, &gorge, &ranch, smooth01((t - 22.2f) / 1.0f));
    else if (t < 26.0f)
        c = ranch;
    else if (t < 27.0f)
        shot_lerp(&c, &ranch, &climb0, smooth01(t - 26.0f));
    else                                /* the climb, and the turn along the north rim: the camera close behind
                                           and out over the canyon, looking ahead and down past the craft: the
                                           sunlit wall below it, the river far down, the mesas beyond */
        shot_lerp(&c, &climb0, &pano, smooth01((t - 27.5f) / 4.5f));
    chase_at(t, &c, eye, at);
    *fovy = c.fovy;
}

/* ---- Culling -------------------------------------------------------------------------------------------- */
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

/* From inside the canyon: whether a segment of it is hidden behind its bends. Rays from the eye over the ground
 * grid to points down its middle (the floor, the bench, the rim) at its ends and middle: hidden when the ground
 * rises over every one of them (by 3 m: a margin for the grid's 4 m). */
static int ray_clear(const canyon *s, const float *a, const float *b)
{
    float d[3], len, t, step = 6.0f;
    int k;
    for (k = 0; k < 3; k++)
        d[k] = b[k] - a[k];
    len = sqrtf(d[0] * d[0] + d[2] * d[2]);
    for (t = 12.0f; t < len - 16.0f; t += step) {
        float f = t / len;
        if (grid_val(s, a[0] + d[0] * f, a[2] + d[2] * f, 0) > a[1] + d[1] * f + 3.0f)
            return 0;
    }
    return 1;
}

static int segment_hidden(const canyon *s, const gc_cell *cell)
{
    static const float ys[3] = { -86.0f, -58.0f, -4.0f };
    float cx = 0.5f * (cell->min[0] + cell->max[0]), cz = 0.5f * (cell->min[2] + cell->max[2]);
    float hx = 0.5f * (cell->max[0] - cell->min[0]) - 30.0f, hz = 0.5f * (cell->max[2] - cell->min[2]) - 30.0f;
    int a, k;
    /* (its long way: whichever of x and z its box spans more of) */
    if (hx > hz)
        hz = 0;
    else
        hx = 0;
    for (a = -1; a <= 1; a++)
        for (k = 0; k < 3; k++) {
            float p[3];
            v3(p, cx + hx * a * 0.8f, ys[k], cz + hz * a * 0.8f);
            if (ray_clear(s, s->eye, p))
                return 0;
        }
    return 1;
}

/* From outside the canyon: a segment's interior on the eye's own side is out of sight when the sight line to it
 * crosses that rim (a straight line through its ends) below the rim's height: for the bench's far edge (some 125 m
 * in, 57 m down), when the eye's distance out from the rim's line is over 2.3 times its height. The flags of that
 * side, or 0. */
static int interior_hidden(const canyon *s, const gc_cell *cell)
{
    int sd, hide = 0;
    float bx = 0.5f * (cell->lmin[0] + cell->lmax[0]), bz = 0.5f * (cell->lmin[2] + cell->lmax[2]);
    for (sd = 0; sd < 2; sd++) {
        const float *r = cell->rim[sd];
        float ux = r[2] - r[0], uz = r[3] - r[1], l = sqrtf(ux * ux + uz * uz), nx, nz, mx, mz, t, px, pz, d;
        if (l < 1)
            continue;
        nx = -uz / l, nz = ux / l, mx = 0.5f * (r[0] + r[2]), mz = 0.5f * (r[1] + r[3]);
        if ((bx - mx) * nx + (bz - mz) * nz < 0)
            nx = -nx, nz = -nz;         /* (inwards) */
        d = -((s->eye[0] - mx) * nx + (s->eye[2] - mz) * nz);  /* (out from the rim's line) */
        if (d < 2.0f)
            continue;                   /* (the eye is not outside this rim) */
        (void)t, (void)px, (void)pz;
        if (d > 2.3f * (s->eye[1] + 3.0f))
            hide |= sd ? GC_BF_NORTH : GC_BF_SOUTH;
    }
    return hide;
}

/* ---- Dynamic meshes: spans of 256 vertices, closed as they fill ------------------------------------------- */
static int dyn_init(r_mesh *m, int nv, int ni, int nspan)
{
    if (rm_init(m, nv, ni) < 0)
        return -1;
    m->span = (r_span *)malloc((size_t)nspan * sizeof *m->span);
    m->max_i = ni;
    return m->span ? 0 : -1;
}

static void dyn_reset(r_mesh *d)
{
    d->nv = d->ni = 0;
    d->nspan = 1;
    d->span[0].first = d->span[0].vmin = 0;
    d->span[0].count = d->span[0].vmax = 0;
}

static int max_spans(const r_mesh *d) { return d->max_v / 16 + 8; }

/* close the open span when the next n vertices would not fit its window */
static int span_room(r_mesh *d, int n)
{
    r_span *sp = &d->span[d->nspan - 1];
    if (d->nv + n - sp->vmin > R_WINDOW && d->nv > sp->vmin) {
        if (d->nspan >= max_spans(d))
            return -1;
        sp->count = d->ni - sp->first;
        sp->vmax = d->nv - 1;
        d->nspan++;
        sp = &d->span[d->nspan - 1];
        sp->first = d->ni;
        sp->vmin = d->nv;
    }
    return 0;
}

static void span_close(r_mesh *d)
{
    r_span *sp = &d->span[d->nspan - 1];
    sp->count = d->ni - sp->first;
    sp->vmax = d->nv > sp->vmin ? d->nv - 1 : sp->vmin;
    if (sp->count == 0)
        d->nspan--;
}

/* a new span from here on whatever room is left (a texture change) */
static void span_break(r_mesh *d)
{
    r_span *sp = &d->span[d->nspan - 1];
    if (d->ni == sp->first || d->nspan >= max_spans(d))
        return;
    sp->count = d->ni - sp->first;
    sp->vmax = d->nv - 1;
    d->nspan++;
    sp = &d->span[d->nspan - 1];
    sp->first = d->ni;
    sp->vmin = d->nv;
}

static void quad_idx(r_mesh *d, int base)
{
    d->idx[d->ni++] = (uint16_t)base;
    d->idx[d->ni++] = (uint16_t)(base + 1);
    d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)base;
    d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)(base + 3);
}

/* ---- Haze: a batch copied, its colours drawn to the horizon's by distance, its water scrolled ------------- */
/* (aerial perspective first: past the near level's reach, the ground's greens and the water are drawn towards a
 * dull olive and a slate grey-green, so the far river is a quiet ribbon, not bands of yellow-green and teal; the
 * rock and the cool shade are left as they are; then water towards the sky's colour at grazing angles, as it
 * reflects it; then the haze) */
static void haze_append(canyon *s, r_mesh *d, const r_mesh *src, float vscroll, int mat)
{
    const int water = mat == GC_M_WATER;
    static const float OLIVE[3] = { 0.72f, 0.80f, 0.56f }, SLATE[3] = { 0.56f, 0.68f, 0.70f };
    static const float SKY[3] = { 0.66f * 255, 0.78f * 255, 0.96f * 255 };
    static const float H[3] = { GC_HAZE_R * 255, GC_HAZE_G * 255, GC_HAZE_B * 255 };
    const float h0 = GC_HAZE_START * GC_HAZE_START;
    int sp;
    for (sp = 0; sp < src->nspan; sp++) {
        const r_span *ss = &src->span[sp];
        int nv = ss->vmax - ss->vmin + 1, base, k;
        if (d->nv + nv > d->max_v || d->ni + ss->count > d->max_i || span_room(d, nv) < 0)
            return;
        base = d->nv;
        for (k = 0; k < nv; k++) {
            const r_vtx *v = &src->v[ss->vmin + k];
            r_vtx *o = &d->v[d->nv++];
            float dx = v->pos[0] - s->eye[0], dy = v->pos[1] - s->eye[1], dz = v->pos[2] - s->eye[2], d2 = dx * dx + dy * dy + dz * dz;
            *o = *v;
            o->uv0[1] += vscroll;
            if (d2 > 120.0f * 120.0f && (water || (mat == GC_M_GROUND && o->rgba[1] > o->rgba[0] && o->rgba[1] >= o->rgba[2]))) {
                float a = smooth01((sqrtf(d2) - 120.0f) / 380.0f) * (water ? 0.55f : 0.5f);
                float l = 0.30f * o->rgba[0] + 0.59f * o->rgba[1] + 0.11f * o->rgba[2];
                const float *tc = water ? SLATE : OLIVE;
                o->rgba[0] = c8(o->rgba[0] + (l * tc[0] - o->rgba[0]) * a);
                o->rgba[1] = c8(o->rgba[1] + (l * tc[1] - o->rgba[1]) * a);
                o->rgba[2] = c8(o->rgba[2] + (l * tc[2] - o->rgba[2]) * a);
            }
            if (water) {
                float g = 1.0f - fabsf(dy) / (sqrtf(d2) + 1e-3f), f;
                g = g * g, g = g * g;
                f = 0.62f * g * g;
                o->rgba[0] = c8(o->rgba[0] + (SKY[0] - o->rgba[0]) * f);
                o->rgba[1] = c8(o->rgba[1] + (SKY[1] - o->rgba[1]) * f);
                o->rgba[2] = c8(o->rgba[2] + (SKY[2] - o->rgba[2]) * f);
            }
            if (d2 > h0) {
                const r_vtx *w = o;
                float h = gc_haze(sqrtf(d2)), g = 1 - h;
                o->rgba[0] = c8(w->rgba[0] * g + H[0] * h);
                o->rgba[1] = c8(w->rgba[1] * g + H[1] * h);
                o->rgba[2] = c8(w->rgba[2] * g + H[2] * h);
            }
        }
        for (k = ss->first; k < ss->first + ss->count; k++)
            d->idx[d->ni++] = (uint16_t)(src->idx[k] - ss->vmin + base);
    }
}

static int mat_slot(int mat) { return mat == GC_M_ROCK ? 0 : mat == GC_M_GROUND ? 1 : mat == GC_M_WATER ? 2 : 3; }
static GLuint mat_tex(const canyon *s, int mat)
{
    switch (mat) {
    case GC_M_ROCK: return s->tex[GC_T_ROCK];
    case GC_M_GROUND: return s->tex[GC_T_GROUND];
    case GC_M_WATER: return s->tex[GC_T_WATER];
    case GC_M_CLOUD: return s->tex[GC_T_CLOUD];
    case GC_M_SKY: return 0;
    default: return s->tex[GC_T_WOOD];
    }
}

/* ---- Setup ---------------------------------------------------------------------------------------------- */
static int canyon_setup(tctx *t)
{
    canyon *s = (canyon *)calloc(1, sizeof *s);
    int k;
    t->p = s;
    if (!s)
        return -1;
    if (load(s, t) < 0)
        return -1;
    for (k = 0; k < NMAT; k++)
        if (dyn_init(&s->haze[k], HAZE_V, HAZE_I, HAZE_V / 16 + 8) < 0)
            return -1;
    if (dyn_init(&s->dyn, DYN_V, DYN_I, DYN_V / 16 + 8) < 0 || dyn_init(&s->cut, CUT_MAX * 4, CUT_MAX * 6, CUT_MAX / 4 + 8) < 0 ||
        dyn_init(&s->soft, SOFT_MAX * 4, SOFT_MAX * 6, SOFT_MAX / 4 + 8) < 0)
        return -1;
    s->cut_tex = (int *)malloc((CUT_MAX / 4 + 8) * sizeof *s->cut_tex);
    s->order = (cutq *)malloc((size_t)(s->ninsts * 6 + s->nquads + 4) * sizeof *s->order);
    if (!s->cut_tex || !s->order)
        return -1;
    /* the track's arc length over the gorge's middle: where the ground below it is lowest */
    {
        float low = 1e9f;
        for (k = 0; k < s->ntrack; k++) {
            float g = grid_val(s, s->track[k][0], s->track[k][2], 0);
            if (g < low)
                low = g, s->trestle_s = k * s->head.track_step;
        }
    }
    s->log = getenv("GCANY_LOG") && atoi(getenv("GCANY_LOG")) > 0;
    t->frames = GC_FRAMES;
    t->capture_frame = CAPTURE;
    snprintf(t->note, sizeof t->note, "passes=1");
    return 0;
}

static void canyon_done(tctx *t)
{
    canyon *s = (canyon *)t->p;
    int k;
    if (s) {
        for (k = 0; k < s->nb; k++)
            r_mesh_release(&s->b[k].mesh);
        for (k = 0; k < GC_T_COUNT; k++)
            r_tex_free(&s->tex[k]);
        for (k = 0; k < GC_MODELS; k++) {
            free(s->models[k].v);
            free(s->models[k].ix);
        }
        for (k = 0; k < NMAT; k++)
            rm_free(&s->haze[k]);
        rm_free(&s->dyn);
        rm_free(&s->cut);
        rm_free(&s->soft);
        free(s->cells);
        free(s->b);
        free(s->insts);
        free(s->inst_cell);
        free(s->quads);
        free(s->ground);
        free(s->gkinds);
        free(s->track);
        free(s->cut_tex);
        free(s->order);
    }
    free(s);
    t->p = NULL;
}

/* ---- The sky --------------------------------------------------------------------------------------------- */
static void draw_sky(canyon *s, const r_cam *cam, const float pl[6][4])
{
    mat4 m;
    int c, k, pass;
    m4_identity(&m);
    m4_translate(&m, s->eye[0], s->eye[1], s->eye[2]);
    r_cam_load(cam, &m);
    r_depth(0, 0);
    r_cull(0);
    for (pass = 0; pass < 2; pass++)
        for (c = 0; c < (int)s->head.ncells; c++) {
            const gc_cell *cell = &s->cells[c];
            float lo[3], hi[3];
            if (cell->kind != GC_CELL_SKY)
                continue;
            for (k = 0; k < 3; k++)
                lo[k] = cell->min[k] + s->eye[k], hi[k] = cell->max[k] + s->eye[k];
            if (!box_visible(pl, lo, hi))
                continue;
            for (k = 0; k < cell->nbatch; k++) {
                cbat *b = &s->b[cell->first_batch + k];
                if (b->mat == GC_M_SKY && pass == 0) {
                    r_blend(R_BLEND_OFF);
                    r_tex(0, 0);
                    r_mesh_draw_map(&b->mesh, -1, -1, 0, 1);
                } else if (b->mat == GC_M_CLOUD && pass == 1) {
                    r_blend(R_BLEND_ALPHA);
                    r_tex(0, s->tex[GC_T_CLOUD]);
                    r_texenv(0, GL_MODULATE);
                    r_mesh_draw_map(&b->mesh, 0, -1, 0, 1);
                }
            }
        }
    r_blend(R_BLEND_OFF);
    r_cull(1);
    r_depth(1, 1);
}

/* ---- The land ---------------------------------------------------------------------------------------------- */
static void draw_land(canyon *s, const r_cam *cam, const float pl[6][4], float time)
{
    int c, k;
    float vscroll = -time * 0.45f;
    r_cam_load(cam, NULL);
    for (k = 0; k < NMAT; k++)
        dyn_reset(&s->haze[k]);
    for (c = 0; c < (int)s->head.ncells; c++) {
        const gc_cell *cell = &s->cells[c];
        int near_, hazed, vfar, hide = 0;
        if (cell->kind == GC_CELL_SKY || !cell->nbatch || !box_visible(pl, cell->min, cell->max))
            continue;
        /* from inside the canyon the plateau's flat chunks are behind its rim */
        if (cell->kind == GC_CELL_CORE && s->skip_plateau && cell->canyon != 2 && cell->max[1] < 8.0f)
            continue;
        if (cell->kind == GC_CELL_RING && s->eye[1] < -12.0f)   /* (in the canyon the rim hides the horizon) */
            continue;
        {
            float ld = box_dist(s->eye, cell->lmin, cell->lmax, 0);
            near_ = cell->kind == GC_CELL_CORE && ld < s->head.lod_dist;
            vfar = cell->canyon == 3 && ld > s->head.vfar_dist;
        }
        if (cell->canyon == 2 && s->skip_plateau && !near_ && segment_hidden(s, cell))
            continue;
        if (cell->canyon == 2 && s->eye[1] > -2.0f)
            hide = interior_hidden(s, cell);
        if (cell->canyon == 3 && s->skip_plateau) {     /* a mesa from inside the canyon: its top over the rim? */
            float top[3];
            v3(top, 0.5f * (cell->min[0] + cell->max[0]), cell->max[1] - 2.0f, 0.5f * (cell->min[2] + cell->max[2]));
            if (!ray_clear(s, s->eye, top))
                continue;
        }
        hazed = cell->kind == GC_CELL_RING || box_dist(s->eye, cell->min, cell->max, 1) > GC_HAZE_START;
        if (cell->kind == GC_CELL_CORE)
            near_ ? s->n_near++ : s->n_far++;
        for (k = 0; k < cell->nbatch; k++) {
            cbat *b = &s->b[cell->first_batch + k];
            if ((b->lod == GC_LOD_NEAR && !near_) || (b->lod == GC_LOD_FAR && (near_ || vfar)) || (b->lod == GC_LOD_VFAR && !vfar) ||
                (b->flags & hide))
                continue;
            if (s->log) {
                *(cell->kind == GC_CELL_RING ? &s->t_ring : near_ ? &s->t_near : &s->t_far) += b->mesh.ni / 3;
                if (cell->kind == GC_CELL_CORE)
                    s->t_kind[cell->canyon] += b->mesh.ni / 3;
            }
            if (hazed || b->mat == GC_M_WATER || b->lod == GC_LOD_FAR || b->lod == GC_LOD_VFAR)   /* (far: merged, fewer draws) */
                haze_append(s, &s->haze[mat_slot(b->mat)], &b->mesh, b->mat == GC_M_WATER ? vscroll : 0, b->mat);
            else {
                r_tex(0, mat_tex(s, b->mat));
                r_mesh_draw_map(&b->mesh, 0, -1, 0, 1);
            }
        }
    }
    for (k = 0; k < NMAT; k++) {
        static const int mats[NMAT] = { GC_M_ROCK, GC_M_GROUND, GC_M_WATER, GC_M_WOOD };
        r_mesh *d = &s->haze[k];
        span_close(d);
        if (!d->ni)
            continue;
        r_tex(0, mat_tex(s, mats[k]));
        r_mesh_draw_map(d, 0, -1, 0, 1);
    }
}

/* ---- Models: placed, lit, appended to the dynamic mesh ------------------------------------------------------ */
typedef struct place {
    float at[3], fwd[3], up[3], right[3];   /* the model's frame in the world: x forward, y up, z right */
    float rot[9];                           /* a part's own turn before it (rows), and its place on the model */
    float part_at[3], scale;
    float sun, sky, spec, view[3];
    float wrap;                             /* light wrapped round to the side away from the sun (0 none) */
} place;

static void place_frame(place *p, const float *at, const float *fwd, const float *up)
{
    memset(p, 0, sizeof *p);
    memcpy(p->at, at, 12);
    memcpy(p->fwd, fwd, 12);
    memcpy(p->up, up, 12);
    cross3(p->right, fwd, up);
    norm3(p->right);
    p->rot[0] = p->rot[4] = p->rot[8] = 1;
    p->scale = 1;
    p->sun = p->sky = 1;
}

static int append(r_mesh *d, const cmodel *m, const place *pl)
{
    static const float L[3] = { GC_SUN_X, GC_SUN_Y, GC_SUN_Z };
    int base, k;
    float hx = L[0] + pl->view[0], hy = L[1] + pl->view[1], hz = L[2] + pl->view[2], hl = sqrtf(hx * hx + hy * hy + hz * hz);
    if (d->nv + (int)m->m.nverts > d->max_v || d->ni + (int)m->m.nindices > d->max_i || span_room(d, (int)m->m.nverts) < 0)
        return -1;
    base = d->nv;
    hx /= hl, hy /= hl, hz /= hl;
    for (k = 0; k < (int)m->m.nverts; k++) {
        const gc_vtx *v = &m->v[k];
        r_vtx *o = &d->v[d->nv++];
        float q[3], n[3], light[3], spec = 0;
        int j;
        for (j = 0; j < 3; j++) {
            q[j] = (pl->rot[j * 3] * v->pos[0] + pl->rot[j * 3 + 1] * v->pos[1] + pl->rot[j * 3 + 2] * v->pos[2]) * pl->scale +
                   pl->part_at[j];
            n[j] = pl->rot[j * 3] * v->nrm[0] + pl->rot[j * 3 + 1] * v->nrm[1] + pl->rot[j * 3 + 2] * v->nrm[2];
        }
        for (j = 0; j < 3; j++) {
            o->pos[j] = pl->at[j] + pl->fwd[j] * q[0] + pl->up[j] * q[1] + pl->right[j] * q[2];
            o->nrm[j] = pl->fwd[j] * n[0] + pl->up[j] * n[1] + pl->right[j] * n[2];
        }
        o->uv0[0] = v->uv0[0], o->uv0[1] = v->uv0[1];
        o->uv1[0] = o->uv1[1] = 0;
        if (pl->wrap > 0) {             /* (the sun's light wrapped part way round: the far side not in deep shade) */
            float nw[3], l = 0;
            for (j = 0; j < 3; j++)
                nw[j] = o->nrm[j] + L[j] * pl->wrap, l += nw[j] * nw[j];
            l = 1.0f / (sqrtf(l) + 1e-6f);
            for (j = 0; j < 3; j++)
                nw[j] *= l;
            light_at(nw, pl->sun, pl->sky, light);
        } else
            light_at(o->nrm, pl->sun, pl->sky, light);
        if (pl->spec > 0 && v->rgba[3] == 1) {  /* the dope's sheen */
            spec = o->nrm[0] * hx + o->nrm[1] * hy + o->nrm[2] * hz;
            spec = spec > 0 ? spec : 0;
            spec *= spec;
            spec *= spec;
            spec *= spec;
            spec *= spec;
            spec *= pl->spec * pl->sun;
        }
        o->rgba[0] = c8(v->rgba[0] * light[0] + spec);
        o->rgba[1] = c8(v->rgba[1] * light[1] + spec);
        o->rgba[2] = c8(v->rgba[2] * light[2] + spec);
        o->rgba[3] = 255;
    }
    for (k = 0; k < (int)m->m.nindices; k++)
        d->idx[d->ni++] = (uint16_t)(base + m->ix[k]);
    return 0;
}

static void view_dir(place *p, const float *eye)
{
    int k;
    for (k = 0; k < 3; k++)
        p->view[k] = eye[k] - p->at[k];
    norm3(p->view);
}

/* the biplane and its propeller */
static void build_plane(canyon *s, float time, const float pl[6][4], float pos_out[3])
{
    float p[3], f[3], u[3], sp, d;
    place pc;
    gc_plane_at(time, p, f, u, &sp);
    memcpy(pos_out, p, 12);
    if (!sphere_visible(pl, p, 6.0f))
        return;
    d = sqrtf((p[0] - s->eye[0]) * (p[0] - s->eye[0]) + (p[1] - s->eye[1]) * (p[1] - s->eye[1]) + (p[2] - s->eye[2]) * (p[2] - s->eye[2]));
    place_frame(&pc, p, f, u);
    pc.sun = sun_at(s, p);
    pc.sky = sky_at(p);
    pc.spec = 90.0f;
    view_dir(&pc, s->eye);
    append(&s->dyn, &s->models[d < 110.0f ? GC_MOD_PLANE : GC_MOD_PLANE_FAR], &pc);
    if (d < 160.0f) {                   /* the propeller: turning (at 25 frames a second it strobes slowly forward) */
        float a = time * 31.0f, ca = cosf(a), sa = sinf(a);
        const float *hub = s->models[GC_MOD_PLANE].m.hub;
        pc.rot[0] = 1, pc.rot[1] = 0, pc.rot[2] = 0;
        pc.rot[3] = 0, pc.rot[4] = ca, pc.rot[5] = -sa;
        pc.rot[6] = 0, pc.rot[7] = sa, pc.rot[8] = ca;
        memcpy(pc.part_at, hub, 12);
        pc.spec = 0;
        append(&s->dyn, &s->models[GC_MOD_PROP], &pc);
    }
}

/* the track at arc length a: its point and way */
static void track_at(const canyon *s, float a, float *p, float *dir)
{
    float f = a / s->head.track_step;
    int i = (int)floorf(f);
    if (i < 0)
        i = 0, f = 0;
    if (i > s->ntrack - 2)
        i = s->ntrack - 2, f = (float)i + 1;
    f -= i;
    p[0] = lerpf(s->track[i][0], s->track[i + 1][0], f);
    p[1] = lerpf(s->track[i][1], s->track[i + 1][1], f);
    p[2] = lerpf(s->track[i][2], s->track[i + 1][2], f);
    v3(dir, s->track[i + 1][0] - s->track[i][0], 0, s->track[i + 1][2] - s->track[i][2]);
    norm3(dir);
}

#define TRAIN_V 11.0f                   /* m/s */
#define NCARS 3

/* the train's middle along the track at time t; each vehicle's middle from the engine's front back */
static float train_head(const canyon *s, float t)
{
    return s->trestle_s + (t - GC_T_TRAIN) * TRAIN_V + 16.0f;
}

static void build_train(canyon *s, float time, const float pl[6][4], float *stack_out)
{
    float head = train_head(s, time), at = head, mid[3], dir[3];
    int k;
    stack_out[0] = 1e9f;
    /* hidden in the canyon from the plateau (or round its bends): its middle's roof out of the eye's sight */
    track_at(s, head - 14.0f, mid, dir);
    mid[1] += 3.5f;
    if (!ray_clear(s, s->eye, mid))
        return;
    for (k = 0; k <= NCARS; k++) {
        const cmodel *m = &s->models[k ? GC_MOD_CAR : GC_MOD_LOCO];
        float hl = m->m.half_len, mid = at - hl, a[3], b[3], d0[3], c[3], f[3], up[3] = { 0, 1, 0 }, dist;
        place pc;
        int j;
        track_at(s, mid + hl * 0.7f, a, d0);
        track_at(s, mid - hl * 0.7f, b, d0);
        for (j = 0; j < 3; j++)
            c[j] = 0.5f * (a[j] + b[j]), f[j] = a[j] - b[j];
        c[1] += 0.2f;
        norm3(f);
        at -= 2 * hl + 0.9f;
        if (k == 0) {                   /* the stack, for the smoke */
            for (j = 0; j < 3; j++)
                stack_out[j] = c[j] + f[j] * 2.55f;
            stack_out[1] = c[1] + 3.8f;
        }
        dist = sqrtf((c[0] - s->eye[0]) * (c[0] - s->eye[0]) + (c[1] - s->eye[1]) * (c[1] - s->eye[1]) + (c[2] - s->eye[2]) * (c[2] - s->eye[2]));
        if (dist > 900.0f || (k > 1 && dist > 350.0f) || !sphere_visible(pl, c, m->m.radius))
            continue;                   /* (far off, the engine and one car) */
        place_frame(&pc, c, f, up);
        pc.sun = maxf(sun_at(s, c), 0.9f);   /* (up on the bench and the trestle: the high sun) */
        pc.sky = maxf(sky_at(c), 0.85f);
        pc.wrap = 0.8f;                 /* (its livery bright on the side the camera sees, too) */
        append(&s->dyn, m, &pc);
    }
}

#define TREE_NEAR 36.0f                 /* cottonwoods nearer: a trunk and limbs, clumps of leaves on them */
static float tree_yaw(const gc_inst *in) { return hashf((uint32_t)(in->pos[0] * 13 + in->pos[2] * 7)) * 6.2832f; }

/* the near cottonwoods' trunks and limbs (their leaves are clumps among the cut-outs) */
static void build_trunks(canyon *s, const float pl[6][4])
{
    int k;
    for (k = 0; k < s->ninsts; k++) {
        const gc_inst *in = &s->insts[k];
        float dx = in->pos[0] - s->eye[0], dy = in->pos[1] + in->size * 0.5f - s->eye[1], dz = in->pos[2] - s->eye[2], c[3], f[3], up[3] = { 0, 1, 0 }, yaw;
        place pc;
        if (in->kind != GC_IN_COTTONWOOD || fabsf(dx) > TREE_NEAR || fabsf(dz) > TREE_NEAR ||
            dx * dx + dy * dy + dz * dz > TREE_NEAR * TREE_NEAR)
            continue;
        v3(c, in->pos[0], in->pos[1] + in->size * 0.5f, in->pos[2]);
        if (!sphere_visible(pl, c, in->size * 0.6f))
            continue;
        yaw = tree_yaw(in);
        v3(f, cosf(yaw), 0, sinf(yaw));
        place_frame(&pc, in->pos, f, up);
        pc.scale = in->size;
        pc.sun = in->sun / 255.0f;
        pc.sky = in->sky / 255.0f;
        append(&s->dyn, &s->models[GC_MOD_TRUNK], &pc);
    }
}

/* the hawks: circling on thermals, gliding, a few beats now and then */
static const float hawk_c[][6] = {      /* centre x z (by river arc length and left), y, radius, speed, phase */
    { GC_S_ARCH + 40, 30, -38, 34, 0.32f, 0.0f }, { GC_S_ARCH + 90, -20, -30, 46, -0.26f, 2.0f },
    { GC_S_HOODOO + 30, 10, -48, 30, 0.36f, 1.0f }, { GC_S_CLIMB + 160, 120, 78, 52, -0.22f, 4.0f },
    { GC_S_CLIMB + 260, 60, 110, 40, 0.28f, 3.0f },
};

static void build_hawks(canyon *s, float time, const float pl[6][4])
{
    int h;
    for (h = 0; h < (int)(sizeof hawk_c / sizeof hawk_c[0]); h++) {
        const float *c = hawk_c[h];
        float x, z, dx, dz, a = c[5] + time * c[4], p[3], f[3], up[3], d, bank = c[4] > 0 ? 0.42f : -0.42f, beat;
        place pc;
        int w;
        gc_river_at(c[0], &x, &z, &dx, &dz);
        x += dz * c[1], z -= dx * c[1];
        v3(p, x + cosf(a) * c[3], c[2] + 2.0f * sinf(time * 0.7f + h), z + sinf(a) * c[3]);
        d = sqrtf((p[0] - s->eye[0]) * (p[0] - s->eye[0]) + (p[1] - s->eye[1]) * (p[1] - s->eye[1]) + (p[2] - s->eye[2]) * (p[2] - s->eye[2]));
        if (d > 320.0f || !sphere_visible(pl, p, 2.0f))
            continue;
        v3(f, -sinf(a) * (c[4] > 0 ? 1 : -1), 0, cosf(a) * (c[4] > 0 ? 1 : -1));
        {   /* banked into the circle */
            float r[3] = { -f[2], 0, f[0] };
            v3(up, r[0] * sinf(bank), cosf(bank), r[2] * sinf(bank));
        }
        place_frame(&pc, p, f, up);
        pc.sun = sun_at(s, p);
        pc.sky = sky_at(p);
        pc.scale = 1.4f;
        append(&s->dyn, &s->models[GC_MOD_HAWK_BODY], &pc);
        /* the wings: a glide's dihedral, beating for a second in every five */
        beat = fmodf(time + h * 1.7f, 5.0f) < 1.1f ? sinf(time * 13.0f) * 0.55f : 0;
        for (w = 0; w < 2; w++) {
            float ang = (0.12f + beat) * (w ? -1.0f : 1.0f), ca = cosf(ang), sa = sinf(ang), sgn = w ? -1.0f : 1.0f;
            const float *hub = s->models[GC_MOD_HAWK_WING].m.hub;
            /* rotate about x (the body's axis), mirrored in z for the left wing */
            pc.rot[0] = 1, pc.rot[1] = 0, pc.rot[2] = 0;
            pc.rot[3] = 0, pc.rot[4] = ca, pc.rot[5] = sa * sgn;
            pc.rot[6] = 0, pc.rot[7] = -sa, pc.rot[8] = ca * sgn;
            v3(pc.part_at, hub[0], hub[1], hub[2] * sgn);
            append(&s->dyn, &s->models[GC_MOD_HAWK_WING], &pc);
        }
        pc.rot[0] = pc.rot[4] = pc.rot[8] = 1;
        pc.rot[1] = pc.rot[2] = pc.rot[3] = pc.rot[5] = pc.rot[6] = pc.rot[7] = 0;
        memset(pc.part_at, 0, 12);
    }
}

/* ---- Cut-outs: sorted back to front, one quad each, a span break at every change of texture --------------- */
enum { CQ_PLANT, CQ_QUAD, CQ_WHEEL, CQ_CLUMP };
static const float PLANT_FAR[GC_IN_KINDS] = { 330.0f, 95.0f, 120.0f, 560.0f, 320.0f, 95.0f, 75.0f, 200.0f, 0.0f };
static const float clumps[6][4] = {     /* a near cottonwood's clumps: where (by its height), half size */
    { 0.24f, 0.64f, 0.10f, 0.22f }, { -0.24f, 0.62f, -0.12f, 0.22f }, { 0.05f, 0.66f, -0.27f, 0.21f },
    { -0.04f, 0.86f, 0.12f, 0.24f }, { 0.02f, 0.94f, -0.06f, 0.2f }, { 0.12f, 0.78f, 0.2f, 0.18f },
};

static int cmp_cut(const void *a, const void *b)
{
    const cutq *x = (const cutq *)a, *y = (const cutq *)b;
    if (x->d2 != y->d2)
        return x->d2 > y->d2 ? -1 : 1;
    if (x->kind != y->kind)
        return x->kind - y->kind;
    return x->i - y->i;
}

static void cut_quad(canyon *s, const float p[4][3], const float uv[4][2], const uint8_t *rgb4, int tex)
{
    r_mesh *d = &s->cut;
    int k, base;
    if (d->nv + 4 > d->max_v || d->ni + 6 > d->max_i)
        return;
    if (d->ni > d->span[d->nspan - 1].first && s->cut_tex[d->nspan - 1] != tex)
        span_break(d);
    if (span_room(d, 4) < 0)
        return;
    s->cut_tex[d->nspan - 1] = tex;
    base = d->nv;
    for (k = 0; k < 4; k++) {
        r_vtx *o = &d->v[d->nv++];
        memcpy(o->pos, p[k], 12);
        o->nrm[0] = o->nrm[2] = 0, o->nrm[1] = 1;
        o->rgba[0] = rgb4[k * 4], o->rgba[1] = rgb4[k * 4 + 1], o->rgba[2] = rgb4[k * 4 + 2], o->rgba[3] = 255;
        o->uv0[0] = uv[k][0], o->uv0[1] = uv[k][1];
        o->uv1[0] = o->uv1[1] = 0;
    }
    quad_idx(d, base);
}

/* a plant's billboard: turned to the camera about the vertical, its corners lit by where they face */
static void plant_quad(canyon *s, const gc_inst *in, const float *rxh, const float *tocam)
{
    const gc_sprite *sp = &s->sprite[in->kind];
    float h = in->size, w = 0.5f * h * sp->aspect, p[4][3], uv[4][2], sun = in->sun / 255.0f, sky = in->sky / 255.0f;
    uint8_t rgb[16];
    int k;
    for (k = 0; k < 4; k++) {
        float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, fy = k >= 2 ? 1.0f : 0.0f, n[3], light[3], hz;
        int j;
        for (j = 0; j < 3; j++)
            p[k][j] = in->pos[j] + rxh[j] * sx * w + (j == 1 ? fy * h : 0);
        for (j = 0; j < 3; j++)
            n[j] = rxh[j] * sx * 0.7f + tocam[j] * 0.6f;
        n[1] = fy > 0.5f ? 0.7f : 0.1f;
        norm3(n);
        light_at(n, sun, sky, light);
        {   /* the haze by distance */
            float dx = p[k][0] - s->eye[0], dy = p[k][1] - s->eye[1], dz = p[k][2] - s->eye[2];
            hz = gc_haze(sqrtf(dx * dx + dy * dy + dz * dz));
        }
        rgb[k * 4] = c8(lerpf(light[0] * 255, GC_HAZE_R * 255, hz));
        rgb[k * 4 + 1] = c8(lerpf(light[1] * 255, GC_HAZE_G * 255, hz));
        rgb[k * 4 + 2] = c8(lerpf(light[2] * 255, GC_HAZE_B * 255, hz));
        uv[k][0] = (sx > 0) != (in->flip != 0) ? sp->uv[2] : sp->uv[0];
        uv[k][1] = fy > 0 ? sp->uv[1] : sp->uv[3];
    }
    cut_quad(s, (const float (*)[3])p, (const float (*)[2])uv, rgb, GC_T_PROPS);
}


/* a clump of a near cottonwood's leaves: a billboard at the end of a limb, lit as its tree is */
static void clump_quad(canyon *s, const gc_inst *in, int j, const float *rxh, const float *tocam)
{
    const gc_sprite *sp = &s->sprite[GC_IN_CLUMP];
    float yaw = tree_yaw(in), cy = cosf(yaw), sy = sinf(yaw), c[3], hw = clumps[j][3] * in->size, p[4][3], uv[4][2];
    float sun = in->sun / 255.0f, sky = in->sky / 255.0f;
    uint8_t rgb[16];
    int k;
    v3(c, in->pos[0] + (clumps[j][0] * cy - clumps[j][2] * sy) * in->size, in->pos[1] + clumps[j][1] * in->size,
       in->pos[2] + (clumps[j][0] * sy + clumps[j][2] * cy) * in->size);
    for (k = 0; k < 4; k++) {
        float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, fy = k >= 2 ? 1.0f : -1.0f, n[3], light[3];
        int m;
        for (m = 0; m < 3; m++)
            p[k][m] = c[m] + rxh[m] * sx * hw + (m == 1 ? fy * hw * 0.9f : 0);
        for (m = 0; m < 3; m++)
            n[m] = rxh[m] * sx * 0.6f + tocam[m] * 0.5f;
        n[1] = fy > 0 ? 0.8f : -0.1f;
        norm3(n);
        light_at(n, sun, sky, light);
        rgb[k * 4] = c8(light[0] * 255), rgb[k * 4 + 1] = c8(light[1] * 255), rgb[k * 4 + 2] = c8(light[2] * 255);
        uv[k][0] = (sx > 0) != (j & 1) ? sp->uv[2] : sp->uv[0];
        uv[k][1] = fy > 0 ? sp->uv[1] : sp->uv[3];
    }
    cut_quad(s, (const float (*)[3])p, (const float (*)[2])uv, rgb, GC_T_PROPS);
}

static void fixed_quad(canyon *s, const gc_quad *q)
{
    uint8_t rgb[16];
    int k;
    for (k = 0; k < 4; k++)
        memcpy(rgb + k * 4, q->rgba, 4);
    cut_quad(s, q->p, q->uv, rgb, q->tex);
}

static void wheel_quad(canyon *s, float time)
{
    const float *h = s->head.mill;
    float a = time * 2.1f, ca = cosf(a), sa = sinf(a), fx = cosf(h[3]), fz = sinf(h[3]), rx = -fz, rz = fx, p[4][3], uv[4][2];
    uint8_t rgb[16];
    int k;
    for (k = 0; k < 4; k++) {
        float cx = (k == 1 || k == 2) ? 1.6f : -1.6f, cy = k >= 2 ? 1.6f : -1.6f, x = cx * ca - cy * sa, y = cx * sa + cy * ca;
        v3(p[k], h[0] + rx * x, h[1] + y, h[2] + rz * x);
        rgb[k * 4] = 200, rgb[k * 4 + 1] = 196, rgb[k * 4 + 2] = 188;
    }
    /* (the wheel's cell in the props atlas: 128..192 across and down, of 256) */
    uv[0][0] = 0.5f + 1.0f / 256, uv[0][1] = 0.75f - 1.0f / 256;
    uv[1][0] = 0.75f - 1.0f / 256, uv[1][1] = 0.75f - 1.0f / 256;
    uv[2][0] = 0.75f - 1.0f / 256, uv[2][1] = 0.5f + 1.0f / 256;
    uv[3][0] = 0.5f + 1.0f / 256, uv[3][1] = 0.5f + 1.0f / 256;
    cut_quad(s, (const float (*)[3])p, (const float (*)[2])uv, rgb, GC_T_PROPS);
}

static void build_cutouts(canyon *s, float time, const float pl[6][4], const float *rxh, const float *tocam)
{
    int n = 0, k;
    for (k = 0; k < s->ninsts; k++) {
        const gc_inst *in = &s->insts[k];
        float c[3], dx, dy, dz, d2, far_ = PLANT_FAR[in->kind];
        if (s->skip_plateau && in->pos[1] > -8.0f)
            continue;
        dx = in->pos[0] - s->eye[0], dz = in->pos[2] - s->eye[2];
        if (fabsf(dx) > far_ || fabsf(dz) > far_)
            continue;
        v3(c, in->pos[0], in->pos[1] + in->size * 0.5f, in->pos[2]);
        dy = c[1] - s->eye[1];
        d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > far_ * far_ || !sphere_visible(pl, c, in->size * 0.6f))
            continue;
        if (in->kind == GC_IN_COTTONWOOD && d2 < TREE_NEAR * TREE_NEAR) {    /* its clumps, each sorted */
            int j;
            for (j = 0; j < 6; j++) {
                float yaw = tree_yaw(in), q[3];
                v3(q, in->pos[0] + (clumps[j][0] * cosf(yaw) - clumps[j][2] * sinf(yaw)) * in->size - s->eye[0],
                   in->pos[1] + clumps[j][1] * in->size - s->eye[1],
                   in->pos[2] + (clumps[j][0] * sinf(yaw) + clumps[j][2] * cosf(yaw)) * in->size - s->eye[2]);
                s->order[n].d2 = dot3(q, q), s->order[n].kind = CQ_CLUMP, s->order[n].i = k * 8 + j;
                n++;
            }
            continue;
        }
        s->order[n].d2 = d2, s->order[n].kind = CQ_PLANT, s->order[n].i = k;
        n++;
    }
    for (k = 0; k < s->nquads; k++) {
        const gc_quad *q = &s->quads[k];
        float c[3], r, d2;
        int j;
        v3(c, 0, 0, 0);
        for (j = 0; j < 4; j++)
            c[0] += q->p[j][0] / 4, c[1] += q->p[j][1] / 4, c[2] += q->p[j][2] / 4;
        r = sqrtf((q->p[0][0] - c[0]) * (q->p[0][0] - c[0]) + (q->p[0][1] - c[1]) * (q->p[0][1] - c[1]) + (q->p[0][2] - c[2]) * (q->p[0][2] - c[2])) +
            sqrtf((q->p[2][0] - c[0]) * (q->p[2][0] - c[0]) + (q->p[2][1] - c[1]) * (q->p[2][1] - c[1]) + (q->p[2][2] - c[2]) * (q->p[2][2] - c[2]));
        d2 = (c[0] - s->eye[0]) * (c[0] - s->eye[0]) + (c[1] - s->eye[1]) * (c[1] - s->eye[1]) + (c[2] - s->eye[2]) * (c[2] - s->eye[2]);
        if (d2 > 700.0f * 700.0f || !sphere_visible(pl, c, r))
            continue;
        s->order[n].d2 = d2, s->order[n].kind = CQ_QUAD, s->order[n].i = k;
        n++;
    }
    {
        const float *h = s->head.mill;
        float d2 = (h[0] - s->eye[0]) * (h[0] - s->eye[0]) + (h[1] - s->eye[1]) * (h[1] - s->eye[1]) + (h[2] - s->eye[2]) * (h[2] - s->eye[2]);
        if (d2 < 500.0f * 500.0f && sphere_visible(pl, h, 2.0f)) {
            s->order[n].d2 = d2 - 1.0f, s->order[n].kind = CQ_WHEEL, s->order[n].i = 0;
            n++;
        }
    }
    qsort(s->order, (size_t)n, sizeof *s->order, cmp_cut);
    dyn_reset(&s->cut);
    s->cut_tex[0] = -1;
    for (k = 0; k < n; k++) {
        if (s->order[k].kind == CQ_PLANT)
            plant_quad(s, &s->insts[s->order[k].i], rxh, tocam);
        else if (s->order[k].kind == CQ_QUAD)
            fixed_quad(s, &s->quads[s->order[k].i]);
        else if (s->order[k].kind == CQ_CLUMP)
            clump_quad(s, &s->insts[s->order[k].i / 8], s->order[k].i % 8, rxh, tocam);
        else
            wheel_quad(s, time);
    }
    span_close(&s->cut);
}

static void draw_cutouts(canyon *s)
{
    int k;
    if (!s->cut.ni)
        return;
    r_depth(1, 0);
    r_cull(0);
    r_blend(R_BLEND_ALPHA);
    for (k = 0; k < s->cut.nspan; k++) {
        r_tex(0, s->tex[s->cut_tex[k] == GC_T_LATTICE ? GC_T_LATTICE : GC_T_PROPS]);
        r_mesh_draw_part(&s->cut, s->cut.span[k].first, s->cut.span[k].count, 1, 0);
    }
    r_blend(R_BLEND_OFF);
    r_cull(1);
    r_depth(1, 1);
}

/* ---- Soft things: the shadow, dust, smoke, the propeller's blur (the puff texture's four opacities) -------- */
static void soft_quad(canyon *s, const float *c, const float *ax, const float *ay, float w, float h, const uint8_t *rgb, int cellk)
{
    r_mesh *d = &s->soft;
    float u0 = (cellk & 1) * 0.5f + 1.0f / 128, v0 = (cellk >> 1) * 0.5f + 1.0f / 128, u1 = u0 + 0.5f - 2.0f / 128, v1 = v0 + 0.5f - 2.0f / 128;
    int k, base;
    if (d->nv + 4 > d->max_v || d->ni + 6 > d->max_i || span_room(d, 4) < 0)
        return;
    base = d->nv;
    for (k = 0; k < 4; k++) {
        r_vtx *o = &d->v[d->nv++];
        float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, sy = k >= 2 ? 1.0f : -1.0f;
        int j;
        for (j = 0; j < 3; j++)
            o->pos[j] = c[j] + ax[j] * sx * w + ay[j] * sy * h;
        o->nrm[0] = o->nrm[2] = 0, o->nrm[1] = 1;
        o->rgba[0] = rgb[0], o->rgba[1] = rgb[1], o->rgba[2] = rgb[2], o->rgba[3] = 255;
        o->uv0[0] = sx > 0 ? u1 : u0, o->uv0[1] = sy > 0 ? v0 : v1;
        o->uv1[0] = o->uv1[1] = 0;
    }
    quad_idx(d, base);
}

/* where the sun's ray through p meets the ground (marching the grid), the ground's height there */
static int shadow_point(const canyon *s, const float *p, float *hit)
{
    float t;
    for (t = 0; t < 260.0f; t += 1.5f) {
        float x = p[0] - GC_SUN_X * t, y = p[1] - GC_SUN_Y * t, z = p[2] - GC_SUN_Z * t, g = grid_val(s, x, z, 0);
        if (y <= g) {
            v3(hit, x, g, z);
            return 1;
        }
    }
    return 0;
}

static void build_soft(canyon *s, float time, const float *plane, const float *stack, const float *rx, const float *ry)
{
    static const uint8_t shade[3] = { 18, 26, 54 };     /* (the shadow's cool tint, its depth the texel's alpha) */
    float hit[3], p[3], f[3], u[3], sp;
    int k;
    dyn_reset(&s->soft);
    /* the craft's shadow: a soft dark patch where the sun's ray meets the ground, fading as it climbs */
    if (shadow_point(s, plane, hit)) {
        float agl = plane[1] - hit[1], n[3], ax[3], ay[3];
        n[0] = grid_val(s, hit[0] - 2, hit[2], 0) - grid_val(s, hit[0] + 2, hit[2], 0);
        n[1] = 4.0f;
        n[2] = grid_val(s, hit[0], hit[2] - 2, 0) - grid_val(s, hit[0], hit[2] + 2, 0);
        norm3(n);
        if (agl < 70.0f && n[1] > 0.75f) {     /* (not down a cliff: it would smear) */
            gc_plane_at(time, p, f, u, &sp);
            v3(ax, f[0], 0, f[2]);
            norm3(ax);
            ax[1] = -(n[0] * ax[0] + n[2] * ax[2]) / n[1];
            cross3(ay, n, ax);
            norm3(ay);
            hit[0] += n[0] * 0.35f, hit[1] += n[1] * 0.35f, hit[2] += n[2] * 0.35f;
            soft_quad(s, hit, ax, ay, 4.4f, 5.6f, shade, agl < 30 ? 1 : agl < 50 ? 2 : 3);
        }
    }
    /* dust from the shadow over sand: a puff every 0.08 s, rising and spreading as it thins */
    for (k = 0; k < 20; k++) {
        float te = floorf(time / 0.08f) * 0.08f - k * 0.08f, age = time - te, q[3], h2[3], col[3], sz;
        uint8_t rgb[3];
        int cellk;
        if (te < 0)
            break;
        gc_plane_at(te, q, f, u, &sp);
        if (!shadow_point(s, q, h2) || q[1] - h2[1] > 22.0f || ground_kind(s, h2[0], h2[2]) != GC_GK_SAND)
            continue;
        h2[0] += (hashf((uint32_t)(te * 100) * 3u) - 0.5f) * 3.0f + age * 1.2f;
        h2[2] += (hashf((uint32_t)(te * 100) * 3u + 1) - 0.5f) * 3.0f;
        h2[1] += 0.8f + age * 1.6f;
        sz = 1.6f + age * 3.2f;
        light_at(ry, 1.0f, 1.0f, col);
        rgb[0] = c8(232 * col[0]), rgb[1] = c8(206 * col[1]), rgb[2] = c8(170 * col[2]);
        cellk = age < 0.35f ? 1 : age < 0.9f ? 2 : 3;
        if (age > 1.5f)
            continue;
        soft_quad(s, h2, rx, ry, sz, sz * 0.8f, rgb, cellk);
    }
    /* the engine's smoke: a puff every 0.15 s from the stack, drifting back and up */
    if (stack[0] < 1e8f)
        for (k = 0; k < 18; k++) {
            float te = floorf(time / 0.15f) * 0.15f - k * 0.15f, age = time - te, c[3], dir[3], sz;
            uint8_t rgb[3];
            track_at(s, train_head(s, te) - s->models[GC_MOD_LOCO].m.half_len + 2.55f, c, dir);
            c[1] = stack[1] + age * 2.4f;
            c[0] += dir[0] * -age * 2.0f + age * 1.0f;
            c[2] += dir[2] * -age * 2.0f;
            sz = 0.9f + age * 1.4f;
            rgb[0] = rgb[1] = rgb[2] = (uint8_t)(150 + 60 * clampf(age / 2.5f, 0, 1));
            if (age > 2.6f)
                continue;
            if ((c[0] - s->eye[0]) * (c[0] - s->eye[0]) + (c[2] - s->eye[2]) * (c[2] - s->eye[2]) > 800.0f * 800.0f)
                continue;
            soft_quad(s, c, rx, ry, sz, sz, rgb, age < 0.6f ? 1 : age < 1.6f ? 2 : 3);
        }
    /* the propeller's blur: a faint disc in front of the cowling */
    {
        float d2;
        gc_plane_at(time, p, f, u, &sp);
        d2 = (p[0] - s->eye[0]) * (p[0] - s->eye[0]) + (p[1] - s->eye[1]) * (p[1] - s->eye[1]) + (p[2] - s->eye[2]) * (p[2] - s->eye[2]);
        if (d2 < 90.0f * 90.0f) {
            float c[3], side[3];
            static const uint8_t grey[3] = { 120, 110, 100 };
            cross3(side, f, u);
            norm3(side);
            for (k = 0; k < 3; k++)
                c[k] = p[k] + f[k] * 2.52f;
            soft_quad(s, c, side, u, 1.3f, 1.3f, grey, 3);
        }
    }
    span_close(&s->soft);
}

/* ---- A frame -------------------------------------------------------------------------------------------- */
static void canyon_frame(tctx *t, int f)
{
    canyon *s = (canyon *)t->p;
    float time = f / GC_FPS, at[3], fovy, pl[6][4], rx[3], ry[3], rxh[3], tocam[3], l, plane[3], stack[3];
    static const float up[3] = { 0, 1, 0 };
    uint32_t draws0 = dgk_gfx_draws, tris0 = dgk_gfx_tris, tsky, tland;
    r_cam cam;
    camera(time, s->eye, at, &fovy);
    s->skip_plateau = s->eye[1] < -4.0f;   /* (below the rim: the eye is in the canyon, the plateau out of its sight) */
    r_cam_persp(&cam, fovy, (float)gb.w / (float)gb.h, ZNEAR, ZFAR);
    r_cam_look(&cam, s->eye, at, up);
    planes_of(&cam.proj, &cam.view, pl);
    v3(rx, cam.view.m[0], cam.view.m[4], cam.view.m[8]);
    v3(ry, cam.view.m[1], cam.view.m[5], cam.view.m[9]);
    v3(tocam, s->eye[0] - at[0], 0, s->eye[2] - at[2]);
    l = sqrtf(tocam[0] * tocam[0] + tocam[2] * tocam[2]);
    tocam[0] /= l, tocam[2] /= l;
    v3(rxh, -tocam[2], 0, tocam[0]);
    r_clear(GC_HAZE_R, GC_HAZE_G, GC_HAZE_B, 1);
    r_texenv(0, GL_MODULATE);
    draw_sky(s, &cam, pl);
    tsky = dgk_gfx_tris - tris0;
    draw_land(s, &cam, pl, time);
    tland = dgk_gfx_tris - tris0 - tsky;
    /* what moves: the craft, the train, the hawks (opaque, lit on the CPU) */
    r_cam_load(&cam, NULL);
    dyn_reset(&s->dyn);
    build_plane(s, time, pl, plane);
    build_train(s, time, pl, stack);
    build_hawks(s, time, pl);
    build_trunks(s, pl);
    span_close(&s->dyn);
    if (s->dyn.ni) {
        r_tex(0, s->tex[GC_T_CRAFT]);
        r_mesh_draw_map(&s->dyn, 0, -1, 0, 1);
    }
    /* the cut-outs, then the soft things over them, back to front, blended, depth writes off */
    build_cutouts(s, time, pl, rxh, tocam);
    draw_cutouts(s);
    build_soft(s, time, plane, stack, rx, ry);
    if (s->soft.ni) {
        r_depth(1, 0);
        r_cull(0);
        r_blend(R_BLEND_ALPHA);
        r_tex(0, s->tex[GC_T_PUFF]);
        r_mesh_draw_map(&s->soft, 0, -1, 0, 1);
        r_blend(R_BLEND_OFF);
        r_cull(1);
        r_depth(1, 1);
    }
    /* the frame's work: the timed frames' sums, then the note when the timing is over */
    {
        int draws = (int)(dgk_gfx_draws - draws0), tris = (int)(dgk_gfx_tris - tris0);
        if (s->log)
            dgk_log("GC-FRAME %d t=%.2f tris=%d draws=%d sky=%u land=%u rest=%u (cut %d soft %d dyn %d) eye %.0f %.0f %.0f "
                    "near %d/%d far %d/%d ring %d (plateau %d edge %d canyon %d mesas %d)", f, time, tris, draws, (unsigned)tsky,
                    (unsigned)tland, (unsigned)(tris - tsky - tland), s->cut.ni / 3, s->soft.ni / 3, s->dyn.ni / 3, s->eye[0],
                    s->eye[1], s->eye[2], s->t_near, s->n_near, s->t_far, s->n_far, s->t_ring, s->t_kind[0], s->t_kind[1],
                    s->t_kind[2], s->t_kind[3]);
        s->t_near = s->t_far = s->t_ring = s->n_near = s->n_far = 0;
        memset(s->t_kind, 0, sizeof s->t_kind);
        if (gb.phase == GB_PHASE_TIMED) {
            s->draws += draws;
            s->frames++;
            if (draws > s->draws_max)
                s->draws_max = draws;
            if (tris > s->tris_max)
                s->tris_max = tris, s->tris_max_frame = f;
            t->tris_drawn += tris;
        } else if (gb.phase == GB_PHASE_AFTER && s->frames)
            snprintf(t->note, sizeof t->note, "passes=1 draws=%.1f draws_max=%d tris_max=%d", s->draws / s->frames,
                     s->draws_max, s->tris_max);
    }
}

const test_impl impl_gbcanyon = { canyon_setup, canyon_frame, canyon_done };
