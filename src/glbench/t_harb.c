/* t_harb.c - GHARB, "Harbour": GLBENCH's DX7-tier game test (docs/tests.md). A working harbour on a bright
 * morning, made and lit on the host by tools/gen/harbgen.c (GHARB.PAK beside the program; gharb.h), flown through for
 * 38 s at 25 story frames a second: in low from the sea past the lighthouse, after the ferry into the harbour, along
 * the town's quay past the fishing boats, up a crane, over the container yard, back to the harbour and the town
 * above it. Frame n is a pure function of n.
 *
 * The DX7 look (DOS-GL's DX7 rule: two texture units with GL_ARB_texture_env_dot3, and cube maps or the card's
 * transform):
 *   world      the static world in vertex buffers (on the card where it transforms); stone and containers bump
 *              mapped: unit 0 the normal map DOT3_RGB with the colour (the sun's way in the surface's tangent
 *              space, baked per vertex), unit 1 the base texture times two, then the baked lightmap: a third unit
 *              where offered, else a pass GL_DST_COLOR x GL_ZERO; the rest base texture times lightmap, or baked
 *              vertex light (the props, the cranes' lattice)
 *   boats      the ferry, the tug, the fishing and sailing boats, the ship, the cranes' trolleys, the straddle
 *              carriers, the buoys: their own matrices (a far model past a distance), lit by GL's lights (the sun
 *              GL_LIGHT0, the sky's fill GL_LIGHT1, colour material), the paint glossy: a cube-map reflection on
 *              unit 1 (GL_REFLECTION_MAP) mixed in by the colour's alpha, where DOS-GL says the card draws that mix
 *              exactly (boats_reflect; else the paint alone)
 *   water      a grid over the screen each frame (build_water): the ripples' normal map DOT3 a vector carrying the
 *              Fresnel term, mixing the sea's colour and the reflection per pixel; then the sparkle added (the
 *              sun's glitter, a low eye's glints of the sky); then the bands: the water darker where the walls and
 *              hulls are mirrored, the foam along them, the bow waves and the wakes
 *   no cubes   (the Quadro2; GLBENCH_NOCUBE=1): the water's reflection from a hemisphere map (coordinates per vertex
 *              from the reflected ray), the paint's from a sphere map (GL_SPHERE_MAP)
 *   S3TC       the base textures DXT1 or DXT5 in the pack, sent so where GL_EXT_texture_compression_s3tc is
 *              listed, else decoded here to 565 or 4444
 *   haze       linear fog to the horizon's colour, far out
 * Frustum culling a cell at a time; draws by material, then cell. */
#include "gb.h"
#include "gharb.h"
#include "dgk/gfx.h"
#include "dgk/log.h"
#include "dgk/pak.h"
#include "dgk/path.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f
#define CAPTURE 420                     /* the fixed frame: along the quay past the fishing boats */
#define ZNEAR 1.0f
#define ZFAR 3000.0f
#define NEAR_LOD 160.0f                 /* cells nearer than this draw their near models (the cranes' web, trees) */
#define SPR_MAX 64
#define NGULLS 24                       /* in four flocks */
#define BAND_MAX 1200                   /* quads of the bands round the hulls and of the wakes, a frame */
#define W_COLS 28                       /* the water's grid over the screen (build_water) */
#define W_ROWS 21
#define W_SPAN_ROWS 7                   /* rows of quads a span: 8 x 31 vertices */
#define W_FAR 3000.0f

typedef struct hbatch {
    r_mesh mesh;
    int mat, lod;
} hbatch;

typedef struct hmodel {
    hb_model m;
    r_mesh mesh;
} hmodel;

typedef struct inst {
    int base, model;                    /* HB_MOD_*, and the one drawn (its far model past lod_dist) */
    int boat;                           /* under way (boat_at's), or -1 */
    float speed;                        /* 0 moored .. 1 the ferry's: its bow wave */
    float pos[3], dir[3];               /* where, which way its x points (level) */
    float pitch, roll;                  /* degrees: the bow up, the right side down */
} inst;
#define MAX_INST 40

typedef struct harb {
    hb_head head;
    hb_cell *cells;
    hbatch *b;
    int nb;
    GLuint tex[HB_T_COUNT];
    GLuint *page;
    int npages;
    GLuint cube;                        /* 0: the sphere map's way */
    hmodel models[HB_MODELS];
    r_mesh water, spark, spr, band, foam;       /* per frame */
    inst list[MAX_INST];                /* this frame's boats and machines */
    int ninst;
    hb_shore *shore;                    /* the walls the water meets */
    int nshore;
    int units3;                         /* a third unit: the bumped surfaces in one pass */
    int boats_refl;                     /* the paint's reflection drawn (boats_reflect) */
    int s3tc;                           /* the blocks sent as they are */
    float fog_start, fog_end;
    mat4 view_inv;                      /* the view's rotation, inverted: eye space to the world's (the cube) */
    int visible[32], near_[32];
    int mat_tris[HB_M_COUNT + 4];       /* GHARB_LOG: each material's triangles this frame (then models, water) */
    /* the timed frames' work */
    double draws;
    int frames, draws_max, tris_max, log;
} harb;

/* ---- S3TC's blocks decoded, where the card doesn't take them --------------------------------------------- */
static void from565(unsigned v, int c[3])
{
    int r = (int)(v >> 11) & 31, g = (int)(v >> 5) & 63, b = (int)v & 31;
    c[0] = r << 3 | r >> 2;
    c[1] = g << 2 | g >> 4;
    c[2] = b << 3 | b >> 2;
}

static void colour_block(const uint8_t *blk, uint8_t *out, int w, int h, int bx, int by, int bpp, int dxt1)
{
    unsigned c0 = blk[0] | blk[1] << 8, c1 = blk[2] | blk[3] << 8;
    uint32_t bits = (uint32_t)blk[4] | (uint32_t)blk[5] << 8 | (uint32_t)blk[6] << 16 | (uint32_t)blk[7] << 24;
    int pal[4][4], k, x, y;
    from565(c0, pal[0]);
    from565(c1, pal[1]);
    pal[0][3] = pal[1][3] = pal[2][3] = pal[3][3] = 255;
    if (c0 > c1 || !dxt1)
        for (k = 0; k < 3; k++) {
            pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
            pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
        }
    else {
        for (k = 0; k < 3; k++) {
            pal[2][k] = (pal[0][k] + pal[1][k]) / 2;
            pal[3][k] = 0;
        }
        pal[3][3] = 0;
    }
    for (y = 0; y < 4; y++)
        for (x = 0; x < 4; x++) {
            int i = (int)(bits >> (2 * (y * 4 + x))) & 3;
            uint8_t *o;
            if (bx + x >= w || by + y >= h)
                continue;
            o = out + ((size_t)(by + y) * w + bx + x) * bpp;
            for (k = 0; k < bpp && k < 3; k++)
                o[k] = (uint8_t)pal[i][k];
            if (bpp == 4)
                o[3] = (uint8_t)pal[i][3];
        }
}

/* a level's blocks to RGB (DXT1) or RGBA (DXT5) */
static void decode_level(const uint8_t *src, int w, int h, int fmt, uint8_t *out)
{
    int bx, by;
    for (by = 0; by < h; by += 4)
        for (bx = 0; bx < w; bx += 4) {
            if (fmt == HB_FMT_DXT1) {
                colour_block(src, out, w, h, bx, by, 3, 1);
                src += 8;
            } else {
                int a[8], k, x, y;
                uint64_t bits = 0;
                a[0] = src[0], a[1] = src[1];
                if (a[0] > a[1])
                    for (k = 1; k < 7; k++)
                        a[k + 1] = ((7 - k) * a[0] + k * a[1]) / 7;
                else {
                    for (k = 1; k < 5; k++)
                        a[k + 1] = ((5 - k) * a[0] + k * a[1]) / 5;
                    a[6] = 0, a[7] = 255;
                }
                for (k = 0; k < 6; k++)
                    bits |= (uint64_t)src[2 + k] << (8 * k);
                colour_block(src + 8, out, w, h, bx, by, 4, 0);
                for (y = 0; y < 4; y++)
                    for (x = 0; x < 4; x++)
                        if (bx + x < w && by + y < h)
                            out[((size_t)(by + y) * w + bx + x) * 4 + 3] = (uint8_t)a[(bits >> (3 * (y * 4 + x))) & 7];
                src += 16;
            }
        }
}

static size_t level_bytes(int w, int h, int fmt)
{
    if (fmt == HB_FMT_RGB)
        return (size_t)w * h * 3;
    return (size_t)((w + 3) / 4) * ((h + 3) / 4) * (fmt == HB_FMT_DXT1 ? 8 : 16);
}

/* ---- Loading -------------------------------------------------------------------------------------------- */
static GLuint upload(harb *s, const uint8_t *base, const hb_tex *ti)
{
    const uint8_t *src = base + ti->offset;
    int w = ti->w, h = ti->h, l, mip = (ti->flags & HB_IMG_MIPMAP) && ti->levels > 1;
    GLuint t = 0;
    uint8_t *tmp = NULL;
    if (ti->format != HB_FMT_RGB && !s->s3tc && !(tmp = (uint8_t *)malloc((size_t)w * h * 4)))
        return 0;
    glGenTextures(1, &t);
    r_tex(0, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (l = 0; l < ti->levels; l++) {
        size_t n = level_bytes(w, h, ti->format);
        if (ti->format == HB_FMT_RGB) {
            glTexImage2D(GL_TEXTURE_2D, l, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, src);
            r_tex_bytes += (unsigned long)n;
        } else if (s->s3tc) {
            rgl.compressed_tex_image_2d(GL_TEXTURE_2D, l, ti->format == HB_FMT_DXT1 ? GL_COMPRESSED_RGB_S3TC_DXT1_EXT
                                                                                     : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
                                        w, h, 0, (GLsizei)n, src);
            r_tex_bytes += (unsigned long)n;
        } else {
            int dxt1 = ti->format == HB_FMT_DXT1;
            decode_level(src, w, h, ti->format, tmp);
            glTexImage2D(GL_TEXTURE_2D, l, dxt1 ? GL_RGB5 : GL_RGBA4, w, h, 0, dxt1 ? GL_RGB : GL_RGBA,
                         GL_UNSIGNED_BYTE, tmp);
            r_tex_bytes += (unsigned long)w * h * 2;
        }
        src += n;
        if (!mip)
            break;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    free(tmp);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ti->flags & HB_IMG_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ti->flags & HB_IMG_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    if (mip && gb.aniso > 1.0f && caps.max_aniso > 1.0f)
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, gb.aniso < caps.max_aniso ? gb.aniso : caps.max_aniso);
    return t;
}

static GLuint upload_cube(const uint8_t *faces)
{
    GLuint t = 0;
    int f;
    glGenTextures(1, &t);
    r_tex(0, 0);
    r_unit(0);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (f = 0; f < 6; f++) {
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + (GLenum)f, 0, GL_RGB8, HB_CUBE, HB_CUBE, 0, GL_RGB,
                     GL_UNSIGNED_BYTE, faces + (size_t)f * HB_CUBE * HB_CUBE * 3);
        r_tex_bytes += HB_CUBE * HB_CUBE * 3;
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_MIN_FILTER, GL_LINEAR);   /* (the Radeons: no mipmaps) */
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, 0);
    return t;
}

static int mesh_from(r_mesh *m, const hb_vtx *v, int nv, const uint16_t *ix, int ni)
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

static int load(harb *s, tctx *t)
{
    dgk_pak pak;
    const hb_head *h;
    const hb_cell *cells;
    const hb_batch *bt;
    const hb_vtx *vx;
    const uint16_t *ix;
    const uint8_t *tx, *cube;
    const hb_model *mods;
    const hb_shore *sh;
    uint32_t sz[9];
    int k;
    if (dgk_pak_load(&pak, dgk_path(DGK_DATA, HB_PACK)) != 0) {
        snprintf(t->note, sizeof t->note, "why=no_%s", HB_PACK);
        return -1;
    }
    h = (const hb_head *)dgk_pak_section(&pak, HB_SEC_HEAD, &sz[0]);
    cells = (const hb_cell *)dgk_pak_section(&pak, HB_SEC_CELLS, &sz[1]);
    bt = (const hb_batch *)dgk_pak_section(&pak, HB_SEC_BATCHES, &sz[2]);
    vx = (const hb_vtx *)dgk_pak_section(&pak, HB_SEC_VERTS, &sz[3]);
    ix = (const uint16_t *)dgk_pak_section(&pak, HB_SEC_INDICES, &sz[4]);
    tx = (const uint8_t *)dgk_pak_section(&pak, HB_SEC_TEXTURES, &sz[5]);
    cube = (const uint8_t *)dgk_pak_section(&pak, HB_SEC_CUBE, &sz[6]);
    mods = (const hb_model *)dgk_pak_section(&pak, HB_SEC_MODELS, &sz[7]);
    sh = (const hb_shore *)dgk_pak_section(&pak, HB_SEC_SHORE, &sz[8]);
    if (!h || !cells || !bt || !vx || !ix || !tx || !cube || !mods || !sh || sz[0] < sizeof *h || h->version != HB_VERSION ||
        h->ncells > 32 || sz[1] < h->ncells * sizeof *cells || sz[2] < h->nbatches * sizeof *bt ||
        sz[3] < h->nverts * sizeof *vx || sz[4] < h->nindices * 2 || sz[5] < h->ntex * sizeof(hb_tex) ||
        sz[6] < 6 * HB_CUBE * HB_CUBE * 3 || sz[7] < HB_MODELS * sizeof *mods || h->ntex < HB_T_COUNT) {
        dgk_pak_free(&pak);
        snprintf(t->note, sizeof t->note, "why=bad_%s", HB_PACK);
        return -1;
    }
    s->head = *h;
    s->cells = (hb_cell *)malloc(h->ncells * sizeof *cells);
    s->b = (hbatch *)calloc(h->nbatches, sizeof *s->b);
    s->npages = (int)(h->ntex - h->first_page);
    s->page = (GLuint *)calloc((size_t)s->npages + 1, sizeof *s->page);
    if (!s->cells || !s->b || !s->page) {
        dgk_pak_free(&pak);
        return -1;
    }
    memcpy(s->cells, cells, h->ncells * sizeof *cells);
    s->nshore = (int)(sz[8] / sizeof *sh);
    if (s->nshore && !(s->shore = (hb_shore *)malloc(sz[8]))) {
        dgk_pak_free(&pak);
        return -1;
    }
    memcpy(s->shore, sh, (size_t)s->nshore * sizeof *sh);
    for (k = 0; k < HB_T_COUNT; k++)
        if (!(s->tex[k] = upload(s, tx, (const hb_tex *)tx + k)))
            break;
    for (k = 0; k < s->npages; k++)
        s->page[k] = upload(s, tx, (const hb_tex *)tx + h->first_page + k);
    if (caps.cube && !(getenv("GLBENCH_NOCUBE") && !strcmp(getenv("GLBENCH_NOCUBE"), "1")))
        s->cube = upload_cube(cube);
    for (k = 0; k < (int)h->nbatches; k++) {
        const hb_batch *b = &bt[k];
        s->b[k].mat = b->material;
        s->b[k].lod = b->lod;
        if (b->first_vertex + b->nverts > h->nverts || b->first_index + b->nindices > h->nindices ||
            mesh_from(&s->b[k].mesh, vx + b->first_vertex, (int)b->nverts, ix + b->first_index, (int)b->nindices) < 0)
            break;
        s->nb++;
    }
    for (k = 0; k < HB_MODELS; k++) {
        hmodel *m = &s->models[k];
        m->m = mods[k];
        if (!m->m.nindices)             /* (a model without a far one) */
            continue;
        if (m->m.first_vertex + m->m.nverts > h->nverts || m->m.first_index + m->m.nindices > h->nindices ||
            mesh_from(&m->mesh, vx + m->m.first_vertex, (int)m->m.nverts, ix + m->m.first_index, (int)m->m.nindices) < 0)
            break;
    }
    dgk_pak_free(&pak);
    if (k < HB_MODELS || s->nb != (int)s->head.nbatches || !s->tex[HB_T_COUNT - 1])
        return -1;
    for (k = 0; k < s->npages; k++)
        if (!s->page[k])
            return -1;
    return 0;
}

/* ---- Dynamic meshes: spans of at most 256 vertices --------------------------------------------------------- */
static void dyn_reset(r_mesh *d)
{
    d->nv = d->ni = 0;
    d->nspan = 1;
    d->span[0].first = d->span[0].vmin = 0;
    d->span[0].count = d->span[0].vmax = 0;
}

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

static uint8_t c8(float v) { return (uint8_t)(v <= 0 ? 0 : v >= 1 ? 255 : v * 255.0f + 0.5f); }

static void v3(float *r, float x, float y, float z)
{
    r[0] = x;
    r[1] = y;
    r[2] = z;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float dot3f(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static float hashf(uint32_t a, uint32_t b)          /* 0..1, repeatable (the gulls' own) */
{
    uint32_t x = a * 0x9E3779B9u ^ (b + 0x632BE5ABu) * 0x85EBCA6Bu;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(x & 0xFFFFFF) / 16777215.0f;
}

static void norm3f(float *v)
{
    float l = sqrtf(dot3f(v, v));
    if (l > 1e-12f)
        v[0] /= l, v[1] /= l, v[2] /= l;
}
static float smooth01(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static void sprite(r_mesh *d, const float *c, const float *rx, const float *ry, float w, float h, const uint8_t *rgba,
                   const float *uv)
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
        memcpy(o->rgba, rgba, 4);
        o->uv0[0] = sx > 0 ? uv[2] : uv[0];
        o->uv0[1] = sy > 0 ? uv[1] : uv[3];
        o->uv1[0] = o->uv1[1] = 0;
    }
    d->idx[d->ni++] = (uint16_t)base;
    d->idx[d->ni++] = (uint16_t)(base + 1);
    d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)base;
    d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)(base + 3);
}

/* ---- Paths: Catmull-Rom through keys ------------------------------------------------------------------------- */
static void path_at(const float (*k)[3], int n, float u, float *out)
{
    int i = (int)floorf(u), j;
    const float *p[4];
    if (u < 0)
        u = 0, i = 0;
    if (i > n - 2)
        i = n - 2, u = (float)n - 1;
    for (j = 0; j < 4; j++) {
        int q = i - 1 + j;
        p[j] = k[q < 0 ? 0 : q > n - 1 ? n - 1 : q];
    }
    v3_catmull(out, p[0], p[1], p[2], p[3], u - i);
}

/* The ferry's way in: from the sea through the mouth, across the basin to its berth on the town quay, at about
 * 7 m/s (its keys some 70 m apart, 0.105 of a key a second): at the mouth at 6 s, alongside at the end. */
static const float ferry_keys[][3] = {
    { 240.0f, 0, 400.0f }, { 200.0f, 0, 330.0f }, { 150.0f, 0, 262.0f }, { 110.0f, 0, 200.0f }, { 66.0f, 0, 132.0f },
    { 12.0f, 0, 76.0f }, { -36.0f, 0, 24.0f }, { -88.0f, 0, -10.0f }, { -120.0f, 0, -22.0f }, { -140.0f, 0, -29.5f },
};
#define FERRY_KEYS ((int)(sizeof ferry_keys / sizeof ferry_keys[0]))

static float ferry_u(float t)
{
    float u = 3.37f + 0.105f * t;
    return u > FERRY_KEYS - 1 ? FERRY_KEYS - 1 : u;
}

static void track_at(float u, float *pos, float *dir)
{
    float a[3], b[3], l;
    path_at(ferry_keys, FERRY_KEYS, u, a);
    path_at(ferry_keys, FERRY_KEYS, u + 0.02f, b);
    memcpy(pos, a, 12);
    v3(dir, b[0] - a[0], 0, b[2] - a[2]);
    l = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]);
    if (l > 1e-5f)
        dir[0] /= l, dir[2] /= l;
    else
        v3(dir, -1, 0, 0);
}

static void ferry_at(float t, float *pos, float *dir)
{
    track_at(ferry_u(t), pos, dir);
}

/* ---- The camera ----------------------------------------------------------------------------------------------- */
/* Keys every 2 s from 0: eye, then what it looks at. The ferry chase (6-12 s) is blended in. */
#define KEY_DT 2.0f
static const float cam_keys[][6] = {
    /* 0-6 s: in low from the sea, the ferry ahead, past the lighthouse */
    { 235.0f, 10.0f, 430.0f, 60.0f, 10.0f, 130.0f },
    { 190.0f, 9.0f, 345.0f, 40.0f, 12.0f, 110.0f },
    { 140.0f, 9.0f, 270.0f, 20.0f, 12.0f, 80.0f },
    { 95.0f, 10.0f, 205.0f, 0.0f, 12.0f, 50.0f },
    /* 6-12 s: after the ferry into the harbour (the chase takes over) */
    { 70.0f, 14.0f, 170.0f, -10.0f, 8.0f, 40.0f },
    { 30.0f, 15.0f, 140.0f, -40.0f, 6.0f, 10.0f },
    { -10.0f, 11.0f, 60.0f, -40.0f, 6.0f, -40.0f },
    /* 14-20 s: low along the town's quay past the fishing boats, eastward; then across into the sun's glitter */
    { -50.0f, 5.0f, -14.0f, -20.0f, 5.0f, -48.0f },
    { -30.0f, 4.2f, -20.0f, 0.0f, 5.0f, -50.0f },
    { -8.0f, 4.0f, -21.0f, 30.0f, 6.0f, -50.0f },
    { 10.0f, 4.2f, -21.0f, 84.0f, -2.5f, 12.0f },
    /* 22-27 s: over the ship's bow to the terminal, up the first crane's legs and boom from its north side */
    { 68.0f, 27.0f, -45.0f, 95.0f, 20.0f, -8.0f },
    { 100.0f, 13.0f, -38.0f, 95.0f, 30.0f, -2.0f },
    { 95.0f, 40.0f, -33.0f, 92.0f, 52.0f, 0.0f },
    /* 28-33 s: over the container yard */
    { 110.0f, 82.0f, -36.0f, 175.0f, 5.0f, 10.0f },
    { 160.0f, 96.0f, -28.0f, 200.0f, 2.0f, 40.0f },
    { 215.0f, 104.0f, 40.0f, 170.0f, 4.0f, 30.0f },
    /* 34-38 s: back over the harbour, the town above it */
    { 190.0f, 120.0f, 190.0f, 20.0f, 20.0f, -60.0f },
    { 130.0f, 125.0f, 290.0f, -20.0f, 22.0f, -80.0f },
    { 110.0f, 126.0f, 320.0f, -24.0f, 22.0f, -84.0f },
};
#define NKEYS ((int)(sizeof cam_keys / sizeof cam_keys[0]))

static void keyed(float t, float *eye, float *at)
{
    float u = t / KEY_DT, e[NKEYS][3], a[NKEYS][3];
    int k;
    for (k = 0; k < NKEYS; k++) {
        memcpy(e[k], cam_keys[k], 12);
        memcpy(a[k], cam_keys[k] + 3, 12);
    }
    path_at((const float (*)[3])e, NKEYS, u, eye);
    path_at((const float (*)[3])a, NKEYS, u, at);
}

static float cam_put[6];                /* GHARB_CAM=ex,ey,ez,ax,ay,az: the camera put there (for looking at */
static int cam_fixed;                   /* things while building them) */

static void camera(float t, float *eye, float *at, float *fovy)
{
    float ke[3], ka[3], w;
    int k;
    keyed(t, ke, ka);
    memcpy(eye, ke, 12);
    memcpy(at, ka, 12);
    /* the ferry chase: from behind and to its right round to its side, looking past it at the harbour */
    w = smooth01((t - 6.0f) / 1.5f) * (1.0f - smooth01((t - 10.5f) / 1.5f));
    if (w > 0) {
        float p[3], d[3], ce[3], ca[3], a = smooth01((t - 6.0f) / 6.0f), back = lerpf(55.0f, 30.0f, a);
        float right = lerpf(-14.0f, -34.0f, a), ahead = lerpf(40.0f, 30.0f, a);    /* (its port quarter) */
        ferry_at(t, p, d);
        v3(ce, p[0] - d[0] * back - d[2] * right, lerpf(18.0f, 13.0f, a), p[2] - d[2] * back + d[0] * right);
        v3(ca, p[0] + d[0] * ahead, 7.0f, p[2] + d[2] * ahead);
        for (k = 0; k < 3; k++) {
            eye[k] += (ce[k] - eye[k]) * w;
            at[k] += (ca[k] - at[k]) * w;
        }
    }
    *fovy = t < 28.0f ? 54.0f : 54.0f - 6.0f * smooth01((t - 28.0f) / 8.0f);
    if (cam_fixed) {                    /* GHARB_CAM (harb_setup) */
        memcpy(eye, cam_put, 12);
        memcpy(at, cam_put + 3, 12);
    }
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

/* ---- Setup ------------------------------------------------------------------------------------------------ */
static void water_tables(void);
static void clearance(harb *s);
static int boats_reflect(harb *s);
static int harb_setup(tctx *t)
{
    harb *s;
    if (!caps.dot3)                     /* (every DX7 card has it; a forced or odd GL may not) */
        return gb_skip(t, "GL_ARB_texture_env_dot3");
    if (!caps.combine)
        return gb_skip(t, "GL_ARB_texture_env_combine");
    s = (harb *)calloc(1, sizeof *s);
    t->p = s;
    if (!s)
        return -1;
    s->s3tc = r_tex_dxt1() && !(getenv("GLBENCH_NOS3TC") && !strcmp(getenv("GLBENCH_NOS3TC"), "1"));
    s->units3 = caps.units >= 3 && !(getenv("GHARB_UNITS") && atoi(getenv("GHARB_UNITS")) == 2);
    if (load(s, t) < 0)
        return -1;
    if (rm_init(&s->water, 4 * (W_SPAN_ROWS + 1) * (W_COLS + 1), W_ROWS * W_COLS * 6) < 0 ||
        rm_init(&s->spark, 4 * (W_SPAN_ROWS + 1) * (W_COLS + 1), W_ROWS * W_COLS * 6) < 0 ||
        rm_init(&s->spr, SPR_MAX * 4, SPR_MAX * 6) < 0 || rm_init(&s->band, BAND_MAX * 4, BAND_MAX * 6) < 0 ||
        rm_init(&s->foam, BAND_MAX * 4, BAND_MAX * 6) < 0)
        return -1;
    s->water.span = (r_span *)malloc(16 * sizeof *s->water.span);
    s->spark.span = (r_span *)malloc(16 * sizeof *s->spark.span);
    s->spr.span = (r_span *)malloc(8 * sizeof *s->spr.span);
    s->band.span = (r_span *)malloc((BAND_MAX * 4 / 64 + 2) * sizeof *s->band.span);
    s->foam.span = (r_span *)malloc((BAND_MAX * 4 / 64 + 2) * sizeof *s->foam.span);
    if (!s->water.span || !s->spark.span || !s->spr.span || !s->band.span || !s->foam.span)
        return -1;
    water_tables();
    if (getenv("GHARB_CLEAR") && atoi(getenv("GHARB_CLEAR")) > 0)
        clearance(s);
    s->log = getenv("GHARB_LOG") && atoi(getenv("GHARB_LOG")) > 0;
    cam_fixed = getenv("GHARB_CAM") && sscanf(getenv("GHARB_CAM"), "%f,%f,%f,%f,%f,%f", &cam_put[0], &cam_put[1],
                                              &cam_put[2], &cam_put[3], &cam_put[4], &cam_put[5]) == 6;
    s->fog_start = s->head.fog_start;
    s->fog_end = s->head.fog_end;
    s->boats_refl = boats_reflect(s);
    t->frames = HB_FRAMES;
    t->capture_frame = CAPTURE;
    snprintf(t->note, sizeof t->note, "passes=%d refl=%s s3tc=%d tnl=%d%s", s->units3 ? 1 : 2,
             s->cube ? "cube" : "sphere", s->s3tc, caps.hw_tnl, s->boats_refl ? "" : " boats=plain");
    return 0;
}

static void harb_done(tctx *t)
{
    harb *s = (harb *)t->p;
    static const GLfloat zero[4] = { 0, 0, 0, 1 }, one[4] = { 1, 1, 1, 1 }, black[4] = { 0, 0, 0, 0 };
    int k;
    /* what this test set that r_reset leaves: the second light, the materials, the lights' colours, the units'
       scales and constant colour */
    glDisable(GL_LIGHT1);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, one);
    glLightfv(GL_LIGHT0, GL_SPECULAR, one);
    glLightfv(GL_LIGHT0, GL_AMBIENT, zero);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, zero);
    glLightfv(GL_LIGHT1, GL_SPECULAR, zero);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, zero);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.0f);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    for (k = 0; k < caps.units && k < R_UNITS; k++) {
        r_unit(k);
        glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE_ARB, 1.0f);
        glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, black);
    }
    if (s) {
        for (k = 0; k < s->nb; k++)
            r_mesh_release(&s->b[k].mesh);
        for (k = 0; k < HB_MODELS; k++)
            if (s->models[k].m.nindices)
                r_mesh_release(&s->models[k].mesh);
        for (k = 0; k < HB_T_COUNT; k++)
            r_tex_free(&s->tex[k]);
        for (k = 0; k < s->npages; k++)
            r_tex_free(&s->page[k]);
        if (s->cube)
            glDeleteTextures(1, &s->cube);
        rm_free(&s->water);
        rm_free(&s->spark);
        rm_free(&s->spr);
        rm_free(&s->band);
        rm_free(&s->foam);
        free(s->cells);
        free(s->shore);
        free(s->b);
        free(s->page);
    }
    free(s);
    t->p = NULL;
}

/* ---- Texture state ---------------------------------------------------------------------------------------- */
static void combine(int unit, GLenum rgb, GLenum s0, GLenum o0, GLenum s1, GLenum o1, GLenum s2, GLenum o2, float scale)
{
    r_texenv(unit, GL_COMBINE_ARB);
    r_unit(unit);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB_ARB, (GLint)rgb);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB_ARB, (GLint)s0);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB_ARB, (GLint)o0);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB_ARB, (GLint)s1);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB_ARB, (GLint)o1);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB_ARB, (GLint)s2);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB_ARB, (GLint)o2);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA_ARB, GL_REPLACE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA_ARB, unit ? GL_PREVIOUS_ARB : GL_PRIMARY_COLOR_ARB);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA_ARB, GL_SRC_ALPHA);
    glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE_ARB, scale);
}

static void plain(int unit)
{
    r_unit(unit);
    glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE_ARB, 1.0f);
    r_texenv(unit, GL_MODULATE);
}

static void fog(const harb *s, int on, int colour)        /* colour: 0 the haze, 1 white, 2 black */
{
    if (on) {
        GLfloat c[4] = { 1, 1, 1, 1 };
        if (colour == 0)
            c[0] = s->head.fog_rgb[0], c[1] = s->head.fog_rgb[1], c[2] = s->head.fog_rgb[2];
        else if (colour == 2)
            c[0] = c[1] = c[2] = 0;
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogf(GL_FOG_START, s->fog_start);
        glFogf(GL_FOG_END, s->fog_end);
        glFogfv(GL_FOG_COLOR, c);
        glEnable(GL_FOG);
    } else
        glDisable(GL_FOG);
}

/* the reflection on a unit: the cube map (GL_REFLECTION_MAP, the texture matrix taking eye space to the world's) or
 * the sphere map (GL_SPHERE_MAP) */
static void reflection_on(harb *s, int unit)
{
    r_tex(unit, s->cube ? 0 : s->tex[HB_T_SPHERE]);
    r_unit(unit);
    if (s->cube) {
        glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, s->cube);
        glEnable(GL_TEXTURE_CUBE_MAP_ARB);
        glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP_ARB);
        glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP_ARB);
        glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP_ARB);
        glEnable(GL_TEXTURE_GEN_R);
        glMatrixMode(GL_TEXTURE);
        glLoadMatrixf(s->view_inv.m);
        glMatrixMode(GL_MODELVIEW);
    } else {
        glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
        glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    }
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
}

static void reflection_off(harb *s, int unit)
{
    r_unit(unit);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    if (s->cube) {
        glDisable(GL_TEXTURE_GEN_R);
        glDisable(GL_TEXTURE_CUBE_MAP_ARB);
        glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, 0);
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
    }
    r_tex(unit, 0);
}

/* The boats' state (draw_models): unit 0 the props atlas over the lit colour, its alpha the atlas's; unit 1 (refl) the
 * reflection mixed in by the paint's gloss, the vertex's alpha */
static void boats_units(harb *s, int refl)
{
    r_tex(0, s->tex[HB_T_PROPS]);
    combine(0, GL_MODULATE, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
            GL_SRC_COLOR, 1.0f);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA_ARB, GL_TEXTURE);
    if (refl) {
        reflection_on(s, 1);
        combine(1, GL_INTERPOLATE_ARB, GL_TEXTURE, GL_SRC_COLOR, GL_PREVIOUS_ARB, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
                GL_SRC_ALPHA, 1.0f);
    }
}

/* Whether the paint's reflection is drawn: where DOS-GL says the card draws unit 1's INTERPOLATE by the vertex's
 * alpha exactly (GL_DGL_texture_env_exact, asked once with the boats' state set), or doesn't say (Mesa; a DOS-GL
 * without the extension). Every DX7-tier card DOS-GL draws does (the R100 and RV200 Radeons, the Quadro2, the R300
 * and NV30 families, the software renderer: GL's combine everywhere it is offered at this tier). A card that answers
 * 0 draws the paint without its reflection, the T line's boats=plain: a simpler picture it draws exactly, rather than
 * the different one it would make of the mix (the G400's combiner has no blend by the vertex's alpha, and draws such
 * an environment as GL_MODULATE: the reflection multiplied in). */
static int boats_reflect(harb *s)
{
#ifdef GL_DGL_TEXTURE_ENV_EXACT
    GLint exact = 1;
    if (!caps_ext("GL_DGL_texture_env_exact"))
        return 1;
    boats_units(s, 1);
    glGetTexEnviv(GL_TEXTURE_ENV, GL_DGL_TEXTURE_ENV_EXACT, &exact);      /* (unit 1 active) */
    reflection_off(s, 1);
    plain(1);
    plain(0);
    r_tex(0, 0);
    return exact != 0;
#else
    (void)s;
    return 1;
#endif
}

static GLuint base_tex(const harb *s, int mat)
{
    switch (mat) {
    case HB_M_ASHLAR: return s->tex[HB_T_ASHLAR];
    case HB_M_RUBBLE: return s->tex[HB_T_RUBBLE];
    case HB_M_CONTAINER: return s->tex[HB_T_CONTAINER];
    case HB_M_PAVING: return s->tex[HB_T_PAVING];
    case HB_M_ASPHALT: return s->tex[HB_T_ASPHALT];
    case HB_M_GRASS: return s->tex[HB_T_GRASS];
    case HB_M_FAR: return s->tex[HB_T_LAND];
    case HB_M_FACADE: return s->tex[HB_T_FACADE];
    case HB_M_ROOF: return s->tex[HB_T_ROOF];
    case HB_M_SHED: return s->tex[HB_T_SHED];
    case HB_M_CLOUDS: return s->tex[HB_T_CLOUD];
    default: return s->tex[HB_T_PROPS];
    }
}

static GLuint normal_tex(const harb *s, int mat)
{
    return s->tex[mat == HB_M_ASHLAR ? HB_N_ASHLAR : mat == HB_M_RUBBLE ? HB_N_RUBBLE : HB_N_CORR];
}

/* ---- Drawing ---------------------------------------------------------------------------------------------- */
static void draw_sky(harb *s, const r_cam *cam, const float *eye, const float *rx, const float *ry)
{
    const hb_cell *c = &s->cells[s->head.sky_cell];
    static const uint8_t glow[4] = { 255, 246, 222, 255 }, disc[4] = { 255, 255, 250, 255 };
    static const float full[4] = { 0, 0, 1, 1 };
    mat4 m;
    int k;
    float sc[3];
    m4_identity(&m);
    m4_translate(&m, eye[0], eye[1], eye[2]);
    r_cam_load(cam, &m);
    r_depth(0, 0);
    r_cull(0);
    fog(s, 0, 0);
    for (k = 0; k < c->nbatch; k++) {
        hbatch *b = &s->b[c->first_batch + k];
        if (b->mat == HB_M_SKY) {
            r_blend(R_BLEND_OFF);
            r_tex(0, 0);
            r_tex(1, 0);
            r_mesh_draw_map(&b->mesh, -1, -1, 0, 1);
        }
    }
    /* the sun: a wide glow and its disc */
    dyn_reset(&s->spr);
    v3(sc, HB_SUN_X * 800.0f, HB_SUN_Y * 800.0f, HB_SUN_Z * 800.0f);
    sprite(&s->spr, sc, rx, ry, 170.0f, 170.0f, glow, full);
    sprite(&s->spr, sc, rx, ry, 26.0f, 26.0f, disc, full);
    span_close(&s->spr);
    r_blend(R_BLEND_ADD);
    r_tex(0, s->tex[HB_T_GLOW]);
    r_mesh_draw_map(&s->spr, 0, -1, 0, 1);
    for (k = 0; k < c->nbatch; k++) {
        hbatch *b = &s->b[c->first_batch + k];
        if (b->mat == HB_M_CLOUDS) {
            r_blend(R_BLEND_ALPHA);
            r_tex(0, s->tex[HB_T_CLOUD]);
            r_mesh_draw_map(&b->mesh, 0, -1, 0, 1);
        }
    }
    r_blend(R_BLEND_OFF);
    r_cull(1);
    r_depth(1, 1);
}

/* each visible cell's batches of one material */
static void draw_mat(harb *s, int mat, int pass)
{
    uint32_t tris0 = dgk_gfx_tris;
    int c, k;
    for (c = 0; c < (int)s->head.ncells; c++) {
        const hb_cell *cell = &s->cells[c];
        if (!s->visible[c])
            continue;
        for (k = 0; k < cell->nbatch; k++) {
            hbatch *b = &s->b[cell->first_batch + k];
            if (b->mat != mat || (b->lod == HB_LOD_NEAR && !s->near_[c]) || (b->lod == HB_LOD_FAR && s->near_[c]))
                continue;
            if (mat <= HB_M_LIT_LAST && cell->page >= 0) {
                if (mat <= HB_M_BUMP_LAST) {
                    if (pass == 0 && s->units3) {
                        r_tex(2, s->page[cell->page]);
                        r_mesh_draw_map3(&b->mesh, 0, 0, 1, 0, 1);
                    } else if (pass == 0)
                        r_mesh_draw_map(&b->mesh, 0, 0, 0, 1);
                    else {
                        r_tex(0, s->page[cell->page]);
                        r_mesh_draw_map(&b->mesh, 1, -1, 0, 0);
                    }
                } else {
                    r_tex(1, s->page[cell->page]);
                    r_mesh_draw_map(&b->mesh, 0, 1, 0, 1);
                }
            } else
                r_mesh_draw_map(&b->mesh, 0, mat == HB_M_FAR ? 1 : -1, 0, 1);
        }
    }
    s->mat_tris[mat] += (int)(dgk_gfx_tris - tris0);
}

static void draw_world(harb *s, const r_cam *cam)
{
    int mat;
    r_cam_load(cam, NULL);
    fog(s, 1, 0);
    /* bumped: the normal map DOT3 the sun's way, the base texture times two, the lightmap */
    for (mat = 0; mat <= HB_M_BUMP_LAST; mat++) {
        r_tex(0, normal_tex(s, mat));
        combine(0, GL_DOT3_RGB_ARB, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
                GL_SRC_COLOR, 1.0f);
        r_tex(1, base_tex(s, mat));
        combine(1, GL_MODULATE, GL_PREVIOUS_ARB, GL_SRC_COLOR, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
                GL_SRC_COLOR, 2.0f);
        if (s->units3)
            plain(2);
        draw_mat(s, mat, 0);
    }
    r_tex(2, 0);
    plain(0);
    plain(1);
    if (!s->units3) {                   /* two units: the lightmap over them, dst x lightmap */
        r_tex(1, 0);
        r_blend(R_BLEND_MUL);
        r_depth(1, 0);
        fog(s, 1, 1);
        glColor4f(1, 1, 1, 1);
        for (mat = 0; mat <= HB_M_BUMP_LAST; mat++)
            draw_mat(s, mat, 1);
        r_blend(R_BLEND_OFF);
        r_depth(1, 1);
        fog(s, 1, 0);
    }
    /* lightmapped: the base texture over the tint, the page */
    for (mat = HB_M_BUMP_LAST + 1; mat <= HB_M_LIT_LAST; mat++) {
        r_tex(0, base_tex(s, mat));
        draw_mat(s, mat, 0);
    }
    /* vertex-lit: the far land (its broad colour on unit 1, doubled), the props (cut-outs) */
    r_tex(0, s->tex[HB_T_LAND]);
    r_tex(1, s->tex[HB_T_MACRO]);
    combine(1, GL_MODULATE, GL_TEXTURE, GL_SRC_COLOR, GL_PREVIOUS_ARB, GL_SRC_COLOR, GL_PREVIOUS_ARB, GL_SRC_COLOR, 2.0f);
    draw_mat(s, HB_M_FAR, 0);
    plain(1);
    r_tex(1, 0);
    r_tex(0, s->tex[HB_T_PROPS]);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GEQUAL, 0.5f);
    r_cull(0);
    draw_mat(s, HB_M_PROPS, 0);
    r_cull(1);
    glDisable(GL_ALPHA_TEST);
}

/* ---- The moving things ---------------------------------------------------------------------------------------- */
static float bob(float t, float f, float ph) { return sinf(2 * PI_F * f * t + ph); }

/* The tug: on a line 22 m off the ferry's way to port (a stand-off of some 9 m between the hulls), heading along it:
 * waiting just inside the mouth, drifting slowly in, until the ferry draws level; then keeping station off the
 * ferry's port side, level with its fore part, escorting it in. Its place along the way is the larger of its own
 * drift's and the station's (a smooth maximum): it only ever moves forward. */
#define TUG_STATION 22.0f
static void tug_at(float t, float *pos, float *dir)
{
    float uw = 4.30f + 0.02f * t, us = ferry_u(t) + 0.07f, k = 0.03f, u = uw + k * logf(1.0f + expf((us - uw) / k));
    track_at(u, pos, dir);
    pos[0] += dir[2] * TUG_STATION;     /* (to port: -(-dir.z, dir.x)) */
    pos[2] -= dir[0] * TUG_STATION;
}

/* Where a boat under way is at time t (and which way it heads): the ferry, the tug, the two sloops under sail. */
enum { BOAT_FERRY, BOAT_TUG, BOAT_SAIL0, BOAT_SAIL1 };
static void boat_at(const harb *s, int boat, float t, float *pos, float *dir)
{
    (void)s;
    switch (boat) {
    case BOAT_FERRY:
        ferry_at(t, pos, dir);
        break;
    case BOAT_TUG:
        tug_at(t, pos, dir);
        break;
    default: {                          /* close-hauled off the breakwater, westward */
        int k = boat - BOAT_SAIL0;
        v3(pos, (k ? 140.0f : -60.0f) - 3.2f * t, 0, k ? 332.0f : 245.0f + 0.384f * t);
        v3(dir, -1, 0, 0.12f);
        norm3f(dir);
        break;
    }
    }
}

static int instances(harb *s, float t, const float *eye, inst *out)
{
    int n = 0, k;
    inst *q;
#define NEW(mod, b, sp) (q = &out[n++], memset(q, 0, sizeof *q), q->base = (mod), q->boat = (b), q->speed = (sp))
    /* the ferry */
    NEW(HB_MOD_FERRY, BOAT_FERRY, ferry_u(t) < FERRY_KEYS - 1.05f ? 1.0f : 0.0f);
    boat_at(s, BOAT_FERRY, t, q->pos, q->dir);
    q->pos[1] = -s->models[HB_MOD_FERRY].m.draft + 0.06f * bob(t, 0.11f, 0.3f);
    q->pitch = 0.35f * bob(t, 0.09f, 1.0f);
    q->roll = 0.5f * bob(t, 0.07f, 2.0f);
    /* the ship, moored; its cargo */
    for (k = 0; k < 2; k++) {
        NEW(k ? HB_MOD_CARGO : HB_MOD_SHIP, -1, 0);
        v3(q->pos, HB_SHIP_X, -s->models[HB_MOD_SHIP].m.draft, HB_SHIP_Z);
        v3(q->dir, 0, 0, -1);
    }
    /* the tug, waiting inside the mouth, then escorting the ferry in (tug_at) */
    NEW(HB_MOD_TUG, BOAT_TUG, 0.15f + 0.75f * smooth01((t - 8.0f) / 3.0f));
    boat_at(s, BOAT_TUG, t, q->pos, q->dir);
    q->pos[1] = -s->models[HB_MOD_TUG].m.draft + 0.05f * bob(t, 0.2f, 0);
    q->pitch = 0.6f * bob(t, 0.16f, 0.5f);
    q->roll = 0.9f * bob(t, 0.13f, 1.7f);
    /* the fishing boats, moored along the quay, bows east */
    for (k = 0; k < HB_FISH; k++) {
        NEW(HB_MOD_FISH0 + k % 3, -1, 0);
        v3(q->pos, hb_fish_x[k], -s->models[q->base].m.draft + 0.09f * bob(t, 0.23f + 0.02f * k, 1.3f * k), HB_FISH_Z);
        v3(q->dir, 1, 0, 0);
        q->pitch = 0.8f * bob(t, 0.19f + 0.015f * k, 0.7f * k);
        q->roll = 2.0f * bob(t, 0.15f + 0.02f * k, 2.1f * k);
    }
    /* the sailing boats: moored at the pontoon (sails furled), and two under sail off the breakwater */
    for (k = 0; k < HB_SAIL_MOORED; k++) {
        NEW(HB_MOD_SLOOP, -1, 0);
        v3(q->pos, HB_PONTOON_X + (k & 1 ? 3.6f : -3.6f), -s->models[HB_MOD_SLOOP].m.draft + 0.07f * bob(t, 0.27f, k * 1.1f),
           -26.0f + 14.0f * (k >> 1));
        v3(q->dir, 0, 0, 1);
        q->pitch = 1.0f * bob(t, 0.21f, k * 0.9f);
        q->roll = 2.5f * bob(t, 0.17f, k * 1.7f);
    }
    for (k = 0; k < 2; k++) {
        NEW(HB_MOD_SAIL, BOAT_SAIL0 + k, 0.5f);
        boat_at(s, BOAT_SAIL0 + k, t, q->pos, q->dir);
        q->pos[1] = -s->models[HB_MOD_SAIL].m.draft + 0.1f * bob(t, 0.25f, k);
        q->pitch = 1.5f * bob(t, 0.22f, k);
        q->roll = -14.0f + 2.0f * bob(t, 0.18f, k + 1);   /* heeled by the breeze from the south */
    }
    /* the cranes' trolleys, out over the ship and back */
    for (k = 0; k < HB_CRANES; k++) {
        NEW(HB_MOD_TROLLEY, -1, 0);
        v3(q->pos, 66.0f + 34.0f * sinf(t * 0.21f + 2.1f * k), HB_CRANE_BOOM_Y - 0.2f, hb_crane_z[k]);
        v3(q->dir, 1, 0, 0);
    }
    /* the straddle carriers along the yard's lanes */
    for (k = 0; k < 2; k++) {
        float ph = fmodf(t * 4.2f / 130.0f + 0.37f * k, 2.0f), x = ph < 1 ? 122.0f + 130.0f * ph : 122.0f + 130.0f * (2 - ph);
        NEW(HB_MOD_STRADDLE, -1, 0);
        v3(q->pos, x, HB_QUAY_Y, k ? 8.0f : -50.0f);
        v3(q->dir, ph < 1 ? 1.0f : -1.0f, 0, 0);
    }
    /* the buoys at the mouth */
    for (k = 0; k < 2; k++) {
        NEW(k ? HB_MOD_BUOY_G : HB_MOD_BUOY_R, -1, 0);
        v3(q->pos, k ? 92.0f : 54.0f, 0.15f * bob(t, 0.3f, k * 2.0f), k ? 120.0f : 150.0f);
        v3(q->dir, 1, 0, 0);
        q->pitch = 4.0f * bob(t, 0.26f, k);
        q->roll = 4.0f * bob(t, 0.31f, k + 1.0f);
    }
#undef NEW
    /* each one's level of detail by its distance */
    for (k = 0; k < n; k++) {
        const hb_model *m = &s->models[out[k].base].m;
        float dx = out[k].pos[0] - eye[0], dy = out[k].pos[1] - eye[1], dz = out[k].pos[2] - eye[2];
        out[k].model = out[k].base;
        if (m->lod_dist > 0 && dx * dx + dy * dy + dz * dz > m->lod_dist * m->lod_dist)
            out[k].model = HB_MOD_FAR(out[k].base);
    }
    return n;
}

static void inst_matrix(const inst *q, mat4 *m)
{
    float yaw = atan2f(-q->dir[2], q->dir[0]) * 180.0f / PI_F;
    m4_identity(m);
    m4_translate(m, q->pos[0], q->pos[1], q->pos[2]);
    m4_rotate_y(m, yaw);
    m4_rotate_z(m, q->pitch);
    m4_rotate_x(m, q->roll);
}

static void draw_models(harb *s, const r_cam *cam, const float pl[6][4])
{
    static const GLfloat sun_d[4] = { HB_SUN_R * 1.05f, HB_SUN_G * 1.05f, HB_SUN_B * 1.05f, 1 },
                         sun_s[4] = { 0.95f, 0.92f, 0.82f, 1 }, sky_d[4] = { 0.22f, 0.26f, 0.32f, 1 },
                         amb[4] = { HB_AMB_R * 0.80f, HB_AMB_G * 0.80f, HB_AMB_B * 0.80f, 1 }, zero[4] = { 0, 0, 0, 1 },
                         spec[4] = { 0.55f, 0.55f, 0.55f, 1 };
    GLfloat sun_p[4] = { HB_SUN_X, HB_SUN_Y, HB_SUN_Z, 0 }, sky_p[4] = { 0.15f, 1.0f, 0.1f, 0 };
    int k;
    r_cam_load(cam, NULL);              /* the lights' directions in eye space */
    glLightfv(GL_LIGHT0, GL_POSITION, sun_p);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, sun_d);
    glLightfv(GL_LIGHT0, GL_SPECULAR, sun_s);
    glLightfv(GL_LIGHT0, GL_AMBIENT, zero);
    glLightfv(GL_LIGHT1, GL_POSITION, sky_p);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, sky_d);
    glLightfv(GL_LIGHT1, GL_SPECULAR, zero);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spec);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 40.0f);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glEnable(GL_LIGHTING);
    fog(s, 1, 0);
    /* unit 0 the props atlas over the lit colour, its alpha the atlas's (the rails cut out); unit 1 the reflection
       mixed in by the paint's gloss (the vertex's alpha), where the card draws that exactly (boats_reflect) */
    boats_units(s, s->boats_refl);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GEQUAL, 0.5f);
    for (k = 0; k < s->ninst; k++) {
        const hmodel *m = &s->models[s->list[k].model];
        mat4 mm;
        if (!m->m.nindices || !sphere_visible(pl, s->list[k].pos, m->m.radius))
            continue;
        inst_matrix(&s->list[k], &mm);
        r_tex(0, s->list[k].base == HB_MOD_CARGO ? s->tex[HB_T_CONTAINER] : s->tex[HB_T_PROPS]);
        r_cam_load(cam, &mm);
        r_mesh_draw_map(&m->mesh, 0, -1, 1, 1);
    }
    glDisable(GL_ALPHA_TEST);
    if (s->boats_refl)
        reflection_off(s, 1);
    plain(1);
    plain(0);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
    glDisable(GL_COLOR_MATERIAL);
    glColor4f(1, 1, 1, 1);
    r_cam_load(cam, NULL);
}

/* ---- The water ---------------------------------------------------------------------------------------------- */
/* A grid laid over the screen each frame (a projected grid: its columns across the view, its rows up to the
 * horizon, each vertex where its ray meets the sea, at most W_FAR out), so its vertices are as dense on the screen
 * near as far. Two passes and the bands:
 *   1  unit 0 the ripples' normal map DOT3 the vertex's vector: the sea's share per pixel, one less the Fresnel
 *      term (the vertex's, in the vector's height) moved by the ripples (its other two parts: the way to the eye in
 *      the map's plane), so the facets turned to the eye show the sea and those turned away the sky; unit 1 the
 *      reflection (the cube map by GL_REFLECTION_MAP off the vertex's wave normal, or the hemisphere map at
 *      coordinates computed here) INTERPOLATE with the sea's colour (the unit's constant) by that share
 *   2  the sparkle, added: the normal map's second layer DOT3 a half-way vector (the sun's where its glitter can
 *      reach the eye, a bright sky's ahead where the eye is low: small sharp glints), less a threshold, times four
 *   3  over it, the bands (draw_bands): the water darker and clearer along the walls and round the hulls, the foam
 *      where it meets them, the moving boats' wakes */

/* the normal map's two layers: turned (radians), metres a tile, drifting (tiles a second) */
static const float w_layer[2][4] = { { 0.54f, 7.3f, 0.011f, 0.017f }, { -0.82f, 4.1f, -0.019f, 0.013f } };
static float wpos[W_ROWS + 1][W_COLS + 1][3];

static float w_lcs[2][3];               /* each layer's cos, sin, 1 / tile (water_tables) */

/* a layer's coordinates at (x, z) (less the eye's whole tiles: small numbers), and the map's u and v in the world */
static void layer_uv(int l, float x, float z, float t, const float *base, float *uv, float *tu, float *tv)
{
    float c = w_lcs[l][0], sn = w_lcs[l][1], sc = w_lcs[l][2];
    uv[0] = (x * c - z * sn) * sc + w_layer[l][2] * t - base[0];
    uv[1] = (x * sn + z * c) * sc + w_layer[l][3] * t - base[1];
    v3(tu, c, 0, -sn);
    v3(tv, sn, 0, c);
}

/* The water's slope at (x, z): a few long, low swells crossing and a light chop from the south-south-east, each
 * fading out where the grid's vertices are too far apart to follow it (spacing, metres). The normal map has the
 * ripples. */
static float w_wave[10][6];             /* each wave's unit direction x, z, number, frequency, slope, length
                                           (water_tables) */

static void wave_normal(float x, float z, float t, float spacing, float *n)
{
    float dx = 0, dz = 0, l;
    int k;
    for (k = 0; k < 10; k++) {
        const float *w = w_wave[k];
        float ph = w[2] * (w[0] * x + w[1] * z) - w[3] * t + k * 1.7f;
        float a = w[4] * smooth01((w[5] / spacing - 2.5f) / 2.5f), c = cosf(ph) * a;
        dx += c * w[0];
        dz += c * w[1];
    }
    v3(n, -dx, 1.0f, -dz);
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    n[0] /= l, n[1] /= l, n[2] /= l;
}

/* the constants of the waves and the layers, once (the same numbers wave_normal and layer_uv used to make each
 * time) */
static void water_tables(void)
{
    static const float w[10][4] = {     /* direction x, z, wavelength m, slope */
        { 0.80f, 0.60f, 90.0f, 0.010f }, { -0.30f, 0.95f, 61.0f, 0.010f }, { 0.97f, -0.24f, 37.0f, 0.018f },
        { 0.45f, 0.89f, 23.0f, 0.021f },
        { -0.26f, -0.97f, 13.0f, 0.030f }, { 0.42f, -0.91f, 9.1f, 0.036f }, { -0.68f, -0.73f, 6.7f, 0.040f },
        { -0.05f, -1.00f, 4.9f, 0.045f }, { 0.71f, -0.70f, 3.7f, 0.045f }, { -0.90f, -0.44f, 2.9f, 0.040f },
    };
    int k;
    for (k = 0; k < 10; k++) {
        float il = 1.0f / sqrtf(w[k][0] * w[k][0] + w[k][1] * w[k][1]), kk = 2 * PI_F / w[k][2];
        w_wave[k][0] = w[k][0] * il, w_wave[k][1] = w[k][1] * il, w_wave[k][2] = kk;
        w_wave[k][3] = sqrtf(9.81f * kk), w_wave[k][4] = w[k][3], w_wave[k][5] = w[k][2];
    }
    for (k = 0; k < 2; k++)
        w_lcs[k][0] = cosf(w_layer[k][0]), w_lcs[k][1] = sinf(w_layer[k][0]), w_lcs[k][2] = 1.0f / w_layer[k][1];
}

/* a vector in a layer's tangent space (u, v, the wave's normal), packed as a colour: 0.5 + 0.5 x */
static void pack_tangent(uint8_t *rgba, const float *w, const float *tu, const float *tv, const float *n, float k)
{
    float u[3], v[3], du = dot3f(tu, n), dv = dot3f(tv, n);
    int c;
    for (c = 0; c < 3; c++)
        u[c] = tu[c] - n[c] * du, v[c] = tv[c] - n[c] * dv;
    rgba[0] = c8(0.5f + 0.5f * k * dot3f(w, u));
    rgba[1] = c8(0.5f + 0.5f * k * dot3f(w, v));
    rgba[2] = c8(0.5f + 0.5f * k * dot3f(w, n));
    rgba[3] = 255;
}

/* The grid for this frame's view (0: no water in sight). */
static int build_water(harb *s, const r_cam *cam, const float *eye, float fovy, float t)
{
    static const float L[3] = { HB_SUN_X, HB_SUN_Y, HB_SUN_Z };
    const float *m = cam->view.m;
    float right[3], up[3], fwd[3], fh[3], lsky[3], th = tanf(0.5f * fovy * PI_F / 180.0f), tw, syh, top, lowc;
    float base[2][2];
    int i, j, k, row0;
    r_mesh *w = &s->water, *sp = &s->spark;
    tw = th * (float)gb.w / (float)gb.h;
    v3(right, m[0], m[4], m[8]);
    v3(up, m[1], m[5], m[9]);
    v3(fwd, -m[2], -m[6], -m[10]);
    dyn_reset(w);
    dyn_reset(sp);
    /* the horizon's row on the screen (the view never rolls: a level ray through the middle column) */
    syh = up[1] > 1e-4f ? -fwd[1] / (th * up[1]) : (fwd[1] < 0 ? 2.0f : -2.0f);
    if (syh < -1.02f)
        return 0;
    top = syh + 0.03f < 1.03f ? syh + 0.03f : 1.03f;
    for (j = 0; j <= W_ROWS; j++) {
        float sy = -1.03f + (top + 1.03f) * j / W_ROWS;
        for (i = 0; i <= W_COLS; i++) {
            float sx = -1.03f + 2.06f * i / W_COLS, d[3], hd, tt, *p = wpos[j][i];
            for (k = 0; k < 3; k++)
                d[k] = fwd[k] + sx * tw * right[k] + sy * th * up[k];
            hd = sqrtf(d[0] * d[0] + d[2] * d[2]);
            if (hd < 1e-6f)
                hd = 1e-6f;
            tt = d[1] < -1e-6f ? eye[1] / -d[1] : 1e30f;
            if (tt * hd < W_FAR)
                v3(p, eye[0] + d[0] * tt, 0, eye[2] + d[2] * tt);
            else
                v3(p, eye[0] + d[0] / hd * W_FAR, 0, eye[2] + d[2] / hd * W_FAR);
        }
    }
    /* a bright sky ahead and high, whose glints a low eye sees on the near ripples */
    v3(fh, fwd[0], 0, fwd[2]);
    if (dot3f(fh, fh) < 1e-8f)
        v3(fh, 0, 0, -1);
    norm3f(fh);
    v3(lsky, fh[0] * 0.57f, 0.82f, fh[2] * 0.57f);
    lowc = 1.0f - smooth01((eye[1] - 7.0f) / 26.0f);
    for (k = 0; k < 2; k++) {           /* (the layers' coordinates less the eye's whole tiles) */
        float uv[2], tu[3], tv[3], zero[2] = { 0, 0 };
        layer_uv(k, eye[0], eye[2], t, zero, uv, tu, tv);
        base[k][0] = floorf(uv[0]), base[k][1] = floorf(uv[1]);
    }
    for (row0 = 0; row0 < W_ROWS; row0 += W_SPAN_ROWS) {
        int row1 = row0 + W_SPAN_ROWS < W_ROWS ? row0 + W_SPAN_ROWS : W_ROWS, vb;
        span_room(w, (row1 - row0 + 1) * (W_COLS + 1));
        span_room(sp, (row1 - row0 + 1) * (W_COLS + 1));
        vb = w->nv;
        for (j = row0; j <= row1; j++)
            for (i = 0; i <= W_COLS; i++) {
                const float *p = wpos[j][i], *qa = wpos[j][i < W_COLS ? i + 1 : i - 1], *qb = wpos[j < W_ROWS ? j + 1 : j - 1][i];
                float e[3], n[3], r[3], tu[3], tv[3], v1[3], hs[3], hk[3], hv[3], dist, spc, c, f, h, a, b, fade, g, den;
                r_vtx *o = &w->v[w->nv++], *q = &sp->v[sp->nv++];
                spc = sqrtf((qa[0] - p[0]) * (qa[0] - p[0]) + (qa[2] - p[2]) * (qa[2] - p[2]));
                den = sqrtf((qb[0] - p[0]) * (qb[0] - p[0]) + (qb[2] - p[2]) * (qb[2] - p[2]));
                spc = spc > den ? spc : den;
                v3(e, eye[0] - p[0], eye[1], eye[2] - p[2]);
                dist = sqrtf(dot3f(e, e));
                e[0] /= dist, e[1] /= dist, e[2] /= dist;
                wave_normal(p[0], p[2], t, spc > 0.2f ? spc : 0.2f, n);
                c = clampf(dot3f(e, n), 0, 1);
                f = 1.0f - c;
                f = 0.025f + 0.975f * f * f * f * f * f;        /* (Schlick's, water's 2.5% straight down) */
                memcpy(o->pos, p, 12);
                memcpy(o->nrm, n, 12);
                /* pass 1: the eye's way in the map's plane (the ripples' contrast, less far off), the sea's share */
                h = 0.9f * (1.0f - smooth01((dist - 200.0f) / 900.0f));
                layer_uv(0, p[0], p[2], t, base[0], o->uv0, tu, tv);
                v3(v1, e[0] * h, e[1] * h, e[2] * h);
                pack_tangent(o->rgba, v1, tu, tv, n, 1.0f);
                o->rgba[2] = c8(0.5f + 0.5f * (1.0f - f));      /* (the height: the sea's share, not h's) */
                /* the hemisphere map's coordinates of the reflected ray (unit 1 without cube maps) */
                for (k = 0; k < 3; k++)
                    r[k] = 2 * c * n[k] - e[k];
                den = 1.0f + (r[1] > -0.4f ? r[1] : -0.4f);
                o->uv1[0] = 0.5f + 0.5f * r[0] / den / HB_HEMI_R;
                o->uv1[1] = 0.5f + 0.5f * r[2] / den / HB_HEMI_R;
                /* pass 2: the sparkle's half-way vector, the sun's where its glitter reaches the eye, else (a low eye)
                   the bright sky's ahead */
                *q = *o;
                for (k = 0; k < 3; k++)
                    hs[k] = L[k] + e[k], hk[k] = lsky[k] + e[k];
                norm3f(hs);
                norm3f(hk);
                a = smooth01((dot3f(hs, n) - 0.62f) / 0.30f);
                b = 0.65f * lowc * (1.0f - a) * smooth01((dist - 3.0f) / 6.0f) * (1.0f - smooth01((dist - 70.0f) / 130.0f));
                fade = smooth01((dist - 2.0f) / 10.0f) * (1.0f - smooth01((dist - 450.0f) / 900.0f));
                layer_uv(1, p[0], p[2], t, base[1], q->uv0, tu, tv);
                if (a + b > 1e-3f) {
                    for (k = 0; k < 3; k++)
                        hv[k] = a * hs[k] + b * hk[k];
                    norm3f(hv);
                    g = fade * (a + 0.915f * b) / (a + b);
                } else
                    v3(hv, 0, 0, 0), g = 0;
                pack_tangent(q->rgba, hv, tu, tv, n, g);
                q->uv1[0] = p[0] * 0.113f + 0.009f * t, q->uv1[1] = p[2] * 0.107f - 0.007f * t;
                q->uv1[0] -= floorf(eye[0] * 0.113f), q->uv1[1] -= floorf(eye[2] * 0.107f);
            }
        for (j = 0; j < row1 - row0; j++)
            for (i = 0; i < W_COLS; i++) {
                int ia = vb + j * (W_COLS + 1) + i, ib = ia + W_COLS + 1;
                w->idx[w->ni++] = (uint16_t)ia, w->idx[w->ni++] = (uint16_t)(ia + 1), w->idx[w->ni++] = (uint16_t)(ib + 1);
                w->idx[w->ni++] = (uint16_t)ia, w->idx[w->ni++] = (uint16_t)(ib + 1), w->idx[w->ni++] = (uint16_t)ib;
                sp->idx[sp->ni++] = (uint16_t)ia, sp->idx[sp->ni++] = (uint16_t)(ia + 1), sp->idx[sp->ni++] = (uint16_t)(ib + 1);
                sp->idx[sp->ni++] = (uint16_t)ia, sp->idx[sp->ni++] = (uint16_t)(ib + 1), sp->idx[sp->ni++] = (uint16_t)ib;
            }
        if (row1 == W_ROWS)
            break;
        row0 = row1 - W_SPAN_ROWS;      /* (the next chunk starts on this one's last row) */
    }
    span_close(w);
    span_close(sp);
    return 1;
}

/* ---- The bands: darker water and foam along the walls and round the hulls, the wakes ---------------------------- */
/* a quad at the water (corners p in order, their colours and coordinates) */
static void band_quad4(r_mesh *d, const float (*p)[3], const uint8_t (*c)[4], const float (*uv)[2])
{
    int k, base;
    if (d->nv + 4 > d->max_v || d->ni + 6 > d->max_i)
        return;
    span_room(d, 4);
    base = d->nv;
    for (k = 0; k < 4; k++) {
        r_vtx *o = &d->v[d->nv++];
        v3(o->pos, p[k][0], 0.02f, p[k][2]);
        v3(o->nrm, 0, 1, 0);
        memcpy(o->rgba, c[k], 4);
        o->uv0[0] = uv[k][0], o->uv0[1] = uv[k][1];
        o->uv1[0] = o->uv1[1] = 0;
    }
    d->idx[d->ni++] = (uint16_t)base, d->idx[d->ni++] = (uint16_t)(base + 1), d->idx[d->ni++] = (uint16_t)(base + 2);
    d->idx[d->ni++] = (uint16_t)base, d->idx[d->ni++] = (uint16_t)(base + 2), d->idx[d->ni++] = (uint16_t)(base + 3);
}

static void band_quad(r_mesh *d, const float *a0, const float *a1, const float *b0, const float *b1, const uint8_t *ca,
                      const uint8_t *cb, float u0, float u1, float va, float vb)
{
    /* a0 a1 the inner edge, b0 b1 the outer (colours ca inside, cb out) */
    float p[4][3], uv[4][2];
    uint8_t c[4][4];
    memcpy(p[0], a0, 12), memcpy(p[1], a1, 12), memcpy(p[2], b1, 12), memcpy(p[3], b0, 12);
    memcpy(c[0], ca, 4), memcpy(c[1], ca, 4), memcpy(c[2], cb, 4), memcpy(c[3], cb, 4);
    uv[0][0] = u0, uv[0][1] = va, uv[1][0] = u1, uv[1][1] = va, uv[2][0] = u1, uv[2][1] = vb, uv[3][0] = u0, uv[3][1] = vb;
    band_quad4(d, (const float (*)[3])p, (const uint8_t (*)[4])c, (const float (*)[2])uv);
}

/* What a wall's or a hull's reflection does to the water at p: the water's colour with the wall (w) in its mirror
 * over the same with the sky there, at the point's Fresnel term (the water flat): the factor multiplied in. */
static void mirror_ratio(const harb *s, const float *p, const float *eye, const float *w, uint8_t *rgba)
{
    static const float hor[3] = { 0.74f, 0.85f, 0.96f }, zen[3] = { 0.20f, 0.44f, 0.84f };
    float e[3], d, c, f, k;
    int ch;
    v3(e, eye[0] - p[0], eye[1], eye[2] - p[2]);
    d = sqrtf(dot3f(e, e));
    c = d > 1e-4f ? e[1] / d : 1.0f;
    f = 1.0f - c;
    f = 0.025f + 0.975f * f * f * f * f * f;
    k = powf(clampf(c, 0, 1), 0.55f);
    for (ch = 0; ch < 3; ch++) {
        float sea = s->head.sea_rgb[ch] * (1.0f - f), sky = lerpf(hor[ch], zen[ch], k);
        rgba[ch] = c8(clampf((sea + w[ch] * f) / (sea + sky * f), 0.3f, 1.0f));
    }
    rgba[3] = 255;
}

static void rgb_of(uint32_t c, float *o)
{
    o[0] = ((c >> 16) & 255) / 255.0f, o[1] = ((c >> 8) & 255) / 255.0f, o[2] = (c & 255) / 255.0f;
}

/* A reflection's footprint from p (its foot, n its outward way): toward the eye as far as the mirror puts a top
 * that high (the eye at height h sees a top t over the water at distance D reflected D t / (h + t) nearer) */
static void mirror_reach(const float *p, const float *eye, float top, float cap, float *mid, float *far_)
{
    float dx = eye[0] - p[0], dz = eye[2] - p[2], d = sqrtf(dx * dx + dz * dz), l;
    if (d < 1e-3f)
        d = 1e-3f;
    l = d * top / (eye[1] + top);
    l = l < 0.95f * d ? l : 0.95f * d;
    l = l < cap ? l : cap;
    v3(mid, p[0] + dx / d * l * 0.7f, 0, p[2] + dz / d * l * 0.7f);
    v3(far_, p[0] + dx / d * l, 0, p[2] + dz / d * l);
}

/* The water darker where a wall's reflection lies (the eye on its water side), a piece at a time */
static void wall_band(harb *s, const hb_shore *w, const float pl[6][4], const float *eye)
{
    static const uint8_t white[4] = { 255, 255, 255, 255 };
    static const float uv0[4][2] = { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } };
    float len, wc[3], c[3], cap = 160.0f, P[32][3], M[32][3], O[32][3], I[32][3];
    uint8_t col[32][4];
    int n, k;
    if ((eye[0] - w->a[0]) * w->out[0] + (eye[2] - w->a[1]) * w->out[1] < 0.5f)
        return;
    len = sqrtf((w->b[0] - w->a[0]) * (w->b[0] - w->a[0]) + (w->b[1] - w->a[1]) * (w->b[1] - w->a[1]));
    v3(c, 0.5f * (w->a[0] + w->b[0]), 0, 0.5f * (w->a[1] + w->b[1]));
    if (!sphere_visible(pl, c, 0.5f * len + cap))
        return;
    rgb_of(w->rgb, wc);
    n = (int)ceilf(len / 24.0f);
    n = n < 1 ? 1 : n > 31 ? 31 : n;
    for (k = 0; k <= n; k++) {
        float q[3];
        v3(P[k], lerpf(w->a[0], w->b[0], (float)k / n), 0, lerpf(w->a[1], w->b[1], (float)k / n));
        v3(I[k], P[k][0] - w->out[0] * 0.06f, 0, P[k][2] - w->out[1] * 0.06f);
        mirror_reach(P[k], eye, w->top, cap, M[k], O[k]);
        v3(q, lerpf(P[k][0], M[k][0], 0.5f), 0, lerpf(P[k][2], M[k][2], 0.5f));
        mirror_ratio(s, q, eye, wc, col[k]);
    }
    for (k = 0; k < n; k++) {
        float p4[4][3];
        uint8_t c4[4][4];
        memcpy(p4[0], I[k], 12), memcpy(p4[1], I[k + 1], 12), memcpy(p4[2], M[k + 1], 12), memcpy(p4[3], M[k], 12);
        memcpy(c4[0], col[k], 4), memcpy(c4[1], col[k + 1], 4), memcpy(c4[2], col[k + 1], 4), memcpy(c4[3], col[k], 4);
        band_quad4(&s->band, (const float (*)[3])p4, (const uint8_t (*)[4])c4, uv0);
        memcpy(p4[0], M[k], 12), memcpy(p4[1], M[k + 1], 12), memcpy(p4[2], O[k + 1], 12), memcpy(p4[3], O[k], 12);
        memcpy(c4[2], white, 4), memcpy(c4[3], white, 4);
        band_quad4(&s->band, (const float (*)[3])p4, (const uint8_t (*)[4])c4, uv0);
    }
}

/* the outline of a model's waterline, in the world: npt points round it (and each one's outward normal) */
#define BAND_PTS 24
static int waterline(const hb_model *m, const inst *q, float (*pt)[3], float (*nm)[3])
{
    float fx = q->dir[0], fz = q->dir[2], fl = sqrtf(fx * fx + fz * fz), loc[BAND_PTS][2];
    int n = 0, i, side, st = m->wl_half_len > 20.0f ? 9 : 5;
    if (fl < 1e-6f)
        fx = 1, fz = 0, fl = 1;
    fx /= fl, fz /= fl;
    if (m->wl_half_len <= 0) {          /* a buoy: a circle */
        for (i = 0; i < 10; i++)
            loc[n][0] = m->wl_half_beam * cosf(2 * PI_F * i / 10), loc[n++][1] = m->wl_half_beam * sinf(2 * PI_F * i / 10);
    } else
        for (side = 1; side >= -1; side -= 2)
            for (i = 0; i <= st; i++) {
                float xn = side > 0 ? -1.0f + 2.0f * i / st : 1.0f - 2.0f * i / st, f;
                if (side < 0 && i == 0)
                    continue;           /* (the bow once) */
                if (xn >= 0)
                    f = sqrtf(clampf(1.0f - powf(xn, 2.4f), 0, 1));
                else
                    f = m->wl_transom + (1.0f - m->wl_transom) * sqrtf(clampf(1.0f - powf(-xn, 5.0f), 0, 1));
                loc[n][0] = m->wl_mid + xn * m->wl_half_len;
                loc[n++][1] = side * m->wl_half_beam * f;
            }
    for (i = 0; i < n; i++) {
        const float *a = loc[(i + n - 1) % n], *b = loc[(i + 1) % n];
        float tx = b[0] - a[0], tz = b[1] - a[1], ox = -tz, oz = tx, ol = sqrtf(ox * ox + oz * oz);
        if (ol < 1e-6f)
            ox = loc[i][0], oz = loc[i][1], ol = sqrtf(ox * ox + oz * oz) + 1e-6f;
        ox /= ol, oz /= ol;
        /* model x forward, z right: the world's at + fwd x + right z (right = (-fz, fx)) */
        v3(pt[i], q->pos[0] + fx * loc[i][0] - fz * loc[i][1], 0, q->pos[2] + fz * loc[i][0] + fx * loc[i][1]);
        v3(nm[i], fx * ox - fz * oz, 0, fz * ox + fx * oz);
    }
    return n;
}

/* Round a hull: its reflection's footprint (the outline's sides that face the eye, swept toward it) darkening the
 * water, and the foam at its waterline (wider forward when it moves: its bow wave). */
static void hull_bands(harb *s, const hb_model *m, const inst *q, const float *eye)
{
    static const uint8_t white[4] = { 255, 255, 255, 255 }, fo_in[4] = { 244, 248, 250, 240 },
                         fo_out[4] = { 244, 248, 250, 0 };
    static const float uv0[4][2] = { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } };
    float pt[BAND_PTS][3], nm[BAND_PTS][3], M[BAND_PTS][3], O[BAND_PTS][3], wc[3], u = 0;
    float wf = clampf(0.10f * m->wl_half_beam + 0.40f, 0.4f, 1.4f);
    uint8_t col[BAND_PTS][4];
    int n = waterline(m, q, pt, nm), i;
    rgb_of(m->wl_rgb, wc);
    for (i = 0; i < n; i++) {
        float qq[3];
        mirror_reach(pt[i], eye, m->wl_top, 90.0f, M[i], O[i]);
        v3(qq, lerpf(pt[i][0], M[i][0], 0.5f), 0, lerpf(pt[i][2], M[i][2], 0.5f));
        mirror_ratio(s, qq, eye, wc, col[i]);
    }
    for (i = 0; i < n; i++) {
        int j = (i + 1) % n, c;
        float a0[3], a1[3], f0[3], f1[3], len, bow0, bow1, mx = pt[i][0] + pt[j][0], mz = pt[i][2] + pt[j][2];
        float ex = eye[0] - 0.5f * mx, ez = eye[2] - 0.5f * mz;
        for (c = 0; c < 3; c += 2)
            a0[c] = pt[i][c] - nm[i][c] * 0.15f, a1[c] = pt[j][c] - nm[j][c] * 0.15f;
        a0[1] = a1[1] = 0;
        if ((nm[i][0] + nm[j][0]) * ex + (nm[i][2] + nm[j][2]) * ez > 0) {    /* (this side faces the eye) */
            float p4[4][3];
            uint8_t c4[4][4];
            memcpy(p4[0], a0, 12), memcpy(p4[1], a1, 12), memcpy(p4[2], M[j], 12), memcpy(p4[3], M[i], 12);
            memcpy(c4[0], col[i], 4), memcpy(c4[1], col[j], 4), memcpy(c4[2], col[j], 4), memcpy(c4[3], col[i], 4);
            band_quad4(&s->band, (const float (*)[3])p4, (const uint8_t (*)[4])c4, uv0);
            memcpy(p4[0], M[i], 12), memcpy(p4[1], M[j], 12), memcpy(p4[2], O[j], 12), memcpy(p4[3], O[i], 12);
            memcpy(c4[0], col[i], 4), memcpy(c4[1], col[j], 4), memcpy(c4[2], white, 4), memcpy(c4[3], white, 4);
            band_quad4(&s->band, (const float (*)[3])p4, (const uint8_t (*)[4])c4, uv0);
        }
        /* the moving boats push a bow wave: wider foam forward */
        bow0 = 1.0f + q->speed * 0.35f * clampf((dot3f(nm[i], q->dir) + 0.2f), 0, 1.2f);
        bow1 = 1.0f + q->speed * 0.35f * clampf((dot3f(nm[j], q->dir) + 0.2f), 0, 1.2f);
        for (c = 0; c < 3; c += 2)
            f0[c] = pt[i][c] + nm[i][c] * wf * bow0, f1[c] = pt[j][c] + nm[j][c] * wf * bow1;
        f0[1] = f1[1] = 0;
        len = sqrtf((pt[j][0] - pt[i][0]) * (pt[j][0] - pt[i][0]) + (pt[j][2] - pt[i][2]) * (pt[j][2] - pt[i][2]));
        band_quad(&s->foam, a0, a1, f0, f1, fo_in, fo_out, u, u + len / 5.0f, 0.0f, 0.3f);
        u += len / 5.0f;
    }
}

/* A wake: the foam the boat left behind it along where it was (boat_at) over the last seconds: the churned trail
 * from its stern, a little wider as it fades, and the two arms of its bow wave spreading at Kelvin's 19.5 degrees. */
#define WAKE_N 11
static void wake(harb *s, const hb_model *m, int boat, float t)
{
    float c[WAKE_N][3], d[WAKE_N][3], r[WAKE_N][3], run[WAKE_N], u = 0;
    int k, j, side;
    for (k = 0; k < WAKE_N; k++) {
        boat_at(s, boat, t - 0.8f * k, c[k], d[k]);
        v3(r[k], -d[k][2], 0, d[k][0]);
        run[k] = k ? run[k - 1] + sqrtf((c[k][0] - c[k - 1][0]) * (c[k][0] - c[k - 1][0]) +
                                        (c[k][2] - c[k - 1][2]) * (c[k][2] - c[k - 1][2])) : 0;
    }
    if (run[WAKE_N - 1] < 1.0f)         /* (still: none) */
        return;
    for (k = 0; k + 1 < WAKE_N; k++) {  /* the trail from the stern */
        uint8_t ca[4] = { 238, 246, 246, 0 }, cb[4] = { 238, 246, 246, 0 };
        float w0 = m->wl_half_beam * (0.70f + 0.07f * k), w1 = m->wl_half_beam * (0.70f + 0.07f * (k + 1)), a0[3], a1[3],
              b0[3], b1[3], f0 = 1.0f - (float)k / (WAKE_N - 1), f1 = 1.0f - (float)(k + 1) / (WAKE_N - 1);
        float st = m->wl_half_len * 0.95f - m->wl_mid;
        ca[3] = c8(0.50f * f0 * f0), cb[3] = c8(0.50f * f1 * f1);
        for (j = 0; j < 3; j += 2) {
            float p0 = c[k][j] - d[k][j] * st, p1 = c[k + 1][j] - d[k + 1][j] * st;
            a0[j] = p0 - r[k][j] * w0, a1[j] = p1 - r[k + 1][j] * w1;
            b0[j] = p0 + r[k][j] * w0, b1[j] = p1 + r[k + 1][j] * w1;
        }
        a0[1] = a1[1] = b0[1] = b1[1] = 0;
        band_quad(&s->foam, a0, a1, b0, b1, ca, cb, 0.15f, 0.85f, u, u + (run[k + 1] - run[k]) / 6.0f);
        u += (run[k + 1] - run[k]) / 6.0f;
    }
    for (side = -1; side <= 1; side += 2)       /* the bow wave's arms */
        for (k = 0, u = 0; k + 1 < WAKE_N; k++) {
            uint8_t ca[4] = { 238, 246, 246, 0 }, cb[4] = { 238, 246, 246, 0 };
            float o0 = side * (m->wl_half_beam + 0.354f * run[k]), o1 = side * (m->wl_half_beam + 0.354f * run[k + 1]);
            float w0 = 0.5f + 0.06f * run[k], w1 = 0.5f + 0.06f * run[k + 1], a0[3], a1[3], b0[3], b1[3];
            float f0 = 1.0f - (float)k / (WAKE_N - 1), f1 = 1.0f - (float)(k + 1) / (WAKE_N - 1);
            float bow = m->wl_half_len * 0.6f + m->wl_mid;
            ca[3] = c8(0.42f * f0), cb[3] = c8(0.42f * f1);
            for (j = 0; j < 3; j += 2) {
                float p0 = c[k][j] + d[k][j] * bow + r[k][j] * o0, p1 = c[k + 1][j] + d[k + 1][j] * bow + r[k + 1][j] * o1;
                a0[j] = p0 - r[k][j] * w0, a1[j] = p1 - r[k + 1][j] * w1;
                b0[j] = p0 + r[k][j] * w0, b1[j] = p1 + r[k + 1][j] * w1;
            }
            a0[1] = a1[1] = b0[1] = b1[1] = 0;
            band_quad(&s->foam, a0, a1, b0, b1, ca, cb, 0.3f, 0.5f, u, u + (run[k + 1] - run[k]) / 5.0f);
            u += (run[k + 1] - run[k]) / 5.0f;
        }
}

static void build_bands(harb *s, const float pl[6][4], const float *eye, float t)
{
    int k;
    dyn_reset(&s->band);
    dyn_reset(&s->foam);
    for (k = 0; k < s->nshore; k++)
        wall_band(s, &s->shore[k], pl, eye);
    for (k = 0; k < s->ninst; k++) {
        const inst *q = &s->list[k];
        const hb_model *m = &s->models[q->base].m;
        float dx = q->pos[0] - eye[0], dz = q->pos[2] - eye[2], c[3];
        if (m->wl_half_beam <= 0 || dx * dx + dz * dz > 360.0f * 360.0f)
            continue;
        v3(c, q->pos[0], 0, q->pos[2]);
        if (q->boat >= 0 && sphere_visible(pl, c, m->wl_half_len * 3.0f + 40.0f))
            wake(s, m, q->boat, t);
        if (!sphere_visible(pl, c, m->wl_half_len + m->wl_half_beam + 60.0f))
            continue;
        hull_bands(s, m, q, eye);
    }
    span_close(&s->band);
    span_close(&s->foam);
}

static void draw_water(harb *s, const r_cam *cam, float t, int water)
{
    GLfloat sea[4];
    sea[0] = s->head.sea_rgb[0], sea[1] = s->head.sea_rgb[1], sea[2] = s->head.sea_rgb[2], sea[3] = 1;
    r_cam_load(cam, NULL);
    fog(s, 1, 0);
    r_cull(0);
    if (water) {
        /* 1: the sea's colour and the reflection, mixed per pixel by the ripples' Fresnel term */
        r_tex(0, s->tex[HB_N_WATER]);
        combine(0, GL_DOT3_RGB_ARB, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
                GL_SRC_COLOR, 1.0f);
        if (s->cube)
            reflection_on(s, 1);
        else
            r_tex(1, s->tex[HB_T_HEMI]);
        combine(1, GL_INTERPOLATE_ARB, GL_CONSTANT_ARB, GL_SRC_COLOR, GL_TEXTURE, GL_SRC_COLOR, GL_PREVIOUS_ARB,
                GL_SRC_COLOR, 1.0f);
        glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, sea);
        r_mesh_draw_map(&s->water, 0, s->cube ? -1 : 1, 1, 1);
        if (s->cube)
            reflection_off(s, 1);
        /* 2: the sparkle: the second layer's dot product with the half-way vector, less the threshold, times 4 */
        r_tex(0, s->tex[HB_N_WATER]);
        r_tex(1, s->tex[HB_T_SPARK]);
        combine(1, GL_SUBTRACT_ARB, GL_PREVIOUS_ARB, GL_SRC_COLOR, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
                GL_SRC_COLOR, 4.0f);
        r_blend(R_BLEND_ADD);
        r_depth(1, 0);
        fog(s, 1, 2);
        r_mesh_draw_map(&s->spark, 0, 1, 0, 1);
    }
    /* 3: the bands over it: darker water (multiplied in), then the foam (blended, drifting a little) */
    plain(0);
    plain(1);
    r_tex(1, 0);
    r_tex(0, 0);
    r_depth(1, 0);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -2.0f);
    r_blend(R_BLEND_MUL);
    fog(s, 1, 1);
    {
        uint32_t t0 = dgk_gfx_tris;
        if (s->band.ni)
            r_mesh_draw_map(&s->band, -1, -1, 0, 1);
        s->mat_tris[HB_M_COUNT + 2] += (int)(dgk_gfx_tris - t0);
    }
    r_tex(0, s->tex[HB_T_FOAM]);
    r_blend(R_BLEND_ALPHA);
    fog(s, 1, 0);
    r_unit(0);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glTranslatef(0.06f * sinf(t * 0.7f), 0.05f * sinf(t * 1.1f + 0.4f), 0);
    glMatrixMode(GL_MODELVIEW);
    draw_mat(s, HB_M_FOAM, 0);
    if (s->foam.ni) {
        uint32_t t0 = dgk_gfx_tris;
        r_mesh_draw_map(&s->foam, 0, -1, 0, 1);
        s->mat_tris[HB_M_COUNT + 2] += (int)(dgk_gfx_tris - t0);
    }
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glDisable(GL_POLYGON_OFFSET_FILL);
    r_blend(R_BLEND_OFF);
    r_depth(1, 1);
    fog(s, 1, 0);
    plain(1);
    plain(0);
    r_tex(1, 0);
    r_cull(1);
}

/* ---- The gulls ------------------------------------------------------------------------------------------------ */
/* Four flocks of six, each gull on its own circle round its flock's middle (its radius, height and speed its own):
 * over the fishing boats, round the lighthouse, trailing the ferry, over the fish market. Sprites of three wing
 * beats, a wingspan of about 1.7 m; a little grey, so they show against the sky. */
static void draw_gulls(harb *s, const r_cam *cam, const float pl[6][4], float t, const float *rx, const float *ry)
{
    static const float flock[4][4] = {  /* x, y, z, radius */
        { -20.0f, 13.0f, -33.0f, 16.0f }, { 38.0f, 24.0f, 170.0f, 14.0f }, { 0, 12.0f, 0, 12.0f }, { -18.0f, 17.0f, -60.0f, 11.0f },
    };
    int f, k;
    r_cam_load(cam, NULL);
    dyn_reset(&s->spr);
    for (f = 0; f < 4; f++) {
        float c[3];
        v3(c, flock[f][0], flock[f][1], flock[f][2]);
        if (f == 2) {                   /* (after the ferry: over its wake) */
            float p[3], d[3];
            boat_at(s, BOAT_FERRY, t - 2.5f, p, d);
            v3(c, p[0] - d[0] * 30.0f, flock[f][1], p[2] - d[2] * 30.0f);
        }
        for (k = 0; k < NGULLS / 4; k++) {
            int g = f * 8 + k, beat = (int)floorf(t * (4.6f + 0.5f * hashf((uint32_t)g, 3)) + 3.0f * hashf((uint32_t)g, 4)) % 4;
            float r = flock[f][3] * (0.45f + 0.75f * hashf((uint32_t)g, 1)), sp = (0.30f + 0.20f * hashf((uint32_t)g, 2)) * (g & 1 ? 1.0f : -1.0f);
            float a = t * sp * 9.0f / r + 6.28f * hashf((uint32_t)g, 5), p[3], uv[4];
            uint8_t col[4] = { 226, 228, 232, 255 };
            v3(p, c[0] + r * cosf(a), c[1] + 4.0f * (hashf((uint32_t)g, 6) - 0.5f) + 1.2f * sinf(t * 0.7f + g), c[2] + r * sinf(a));
            if (!sphere_visible(pl, p, 1.2f))
                continue;
            if (beat == 3)
                beat = 1;
            uv[0] = HB_GULL_U0 + HB_GULL_W * beat + 0.004f, uv[2] = uv[0] + HB_GULL_W - 0.008f;
            uv[1] = HB_GULL_V0 + 0.004f, uv[3] = HB_GULL_V0 + HB_GULL_H - 0.004f;
            sprite(&s->spr, p, rx, ry, 1.05f, 1.05f, col, uv);
        }
    }
    span_close(&s->spr);
    if (s->spr.ni) {
        r_tex(0, s->tex[HB_T_PROPS]);
        r_tex(1, 0);
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GEQUAL, 0.5f);
        r_cull(0);
        r_mesh_draw_map(&s->spr, 0, -1, 0, 1);
        r_cull(1);
        glDisable(GL_ALPHA_TEST);
    }
}

/* ---- Clearance (GHARB_CLEAR=1: the host test's check) ------------------------------------------------------- */
/* Over every frame of the story: each hull's plan at its widest (hb_model's plan: a rectangle as wide as the hull at
 * its sheer, the whole of its length) where instances() puts it, against every other hull's and every wall the water
 * meets (the pack's: the quays, the breakwater, the lighthouse's head, the pontoon). Logs the least clearance between
 * two hulls and between a hull and a wall, where and when (HB-CLEAR; -1: they overlap); GHARB_CLEAR=2 also each
 * frame's close calls (HB-CLEAR-AT). */
static const char *const mod_name[HB_MOD_COUNT] = {
    "ferry", "tug", "fish0", "fish1", "fish2", "sail", "ship", "cargo", "trolley", "straddle", "buoy_r", "buoy_g", "sloop",
};

static int hull_rect(const harb *s, const inst *q, float c[4][2])
{
    const float *pl = s->models[q->base].m.plan;
    float fx = q->dir[0], fz = q->dir[2], l = sqrtf(fx * fx + fz * fz), lx[4], lz[4];
    int k;
    if (pl[2] <= 0 || l < 1e-6f)
        return 0;
    fx /= l, fz /= l;
    lx[0] = pl[0], lz[0] = -pl[2], lx[1] = pl[1], lz[1] = -pl[2], lx[2] = pl[1], lz[2] = pl[2], lx[3] = pl[0], lz[3] = pl[2];
    for (k = 0; k < 4; k++) {           /* (model x forward, z right: the world's at + fwd x + right z) */
        c[k][0] = q->pos[0] + fx * lx[k] - fz * lz[k];
        c[k][1] = q->pos[2] + fz * lx[k] + fx * lz[k];
    }
    return 1;
}

static float minf(float a, float b) { return a < b ? a : b; }    /* (DJGPP's math.h has no fminf at gnu99) */

static float seg_point(const float *a, const float *b, const float *p)
{
    float dx = b[0] - a[0], dz = b[1] - a[1], l2 = dx * dx + dz * dz, t = l2 > 0 ? ((p[0] - a[0]) * dx + (p[1] - a[1]) * dz) / l2 : 0;
    t = clampf(t, 0, 1);
    dx = a[0] + dx * t - p[0], dz = a[1] + dz * t - p[1];
    return sqrtf(dx * dx + dz * dz);
}

static int seg_cross(const float *p, const float *q, const float *r, const float *t)
{
    float d1 = (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]);
    float d2 = (q[0] - p[0]) * (t[1] - p[1]) - (q[1] - p[1]) * (t[0] - p[0]);
    float d3 = (t[0] - r[0]) * (p[1] - r[1]) - (t[1] - r[1]) * (p[0] - r[0]);
    float d4 = (t[0] - r[0]) * (q[1] - r[1]) - (t[1] - r[1]) * (q[0] - r[0]);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

/* whether p is inside the convex quad c (its corners either way round) */
static int in_quad(const float c[4][2], const float *p)
{
    int k, pos = 0, neg = 0;
    for (k = 0; k < 4; k++) {
        const float *a = c[k], *b = c[(k + 1) & 3];
        float cr = (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
        pos += cr > 0, neg += cr < 0;
    }
    return !(pos && neg);
}

/* the distance between two quads (convex), or -1 where they overlap */
static float quad_dist(const float a[4][2], const float b[4][2])
{
    float d = 1e30f;
    int i, j;
    for (i = 0; i < 4; i++)
        if (in_quad(b, a[i]) || in_quad(a, b[i]))
            return -1.0f;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            if (seg_cross(a[i], a[(i + 1) & 3], b[j], b[(j + 1) & 3]))
                return -1.0f;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            d = minf(d, seg_point(b[j], b[(j + 1) & 3], a[i]));
            d = minf(d, seg_point(a[j], a[(j + 1) & 3], b[i]));
        }
    return d;
}

/* A hull's clearance from a wall's face: -1 where the face crosses it or a corner lies just behind the face (within
 * 3 m: the pontoon's, the breakwater's own width); else its corners' height out of the face where they lie along it,
 * and the face's ends' distance to it. */
static float wall_dist(const hb_shore *w, const float c[4][2])
{
    float dx = w->b[0] - w->a[0], dz = w->b[1] - w->a[1], len = sqrtf(dx * dx + dz * dz), d = 1e30f, e[2][2];
    int k, j;
    if (len < 1e-4f)
        return d;
    e[0][0] = w->a[0], e[0][1] = w->a[1], e[1][0] = w->b[0], e[1][1] = w->b[1];
    for (k = 0; k < 4; k++)
        if (seg_cross(c[k], c[(k + 1) & 3], e[0], e[1]))
            return -1.0f;
    dx /= len, dz /= len;
    for (k = 0; k < 4; k++) {
        float u = (c[k][0] - w->a[0]) * dx + (c[k][1] - w->a[1]) * dz;
        float h = (c[k][0] - w->a[0]) * w->out[0] + (c[k][1] - w->a[1]) * w->out[1];
        if (u >= 0 && u <= len && h > -3.0f)
            d = minf(d, h < 0 ? -1.0f : h);
    }
    for (j = 0; j < 2; j++) {
        if (in_quad(c, e[j]))
            return -1.0f;
        for (k = 0; k < 4; k++)
            d = minf(d, seg_point(c[k], c[(k + 1) & 3], e[j]));
    }
    return d;
}

static void clearance(harb *s)
{
    float bmin = 1e30f, wmin = 1e30f, umin = 1e30f, uwmin = 1e30f, zero[3] = { 0, 0, 0 };
    int f, bf = -1, wf = -1, ba = 0, bb = 0, wa = 0, ww = 0, uf = -1, ua = 0, ub = 0, uwf = -1, uwa = 0, overlaps = 0;
    int verbose = atoi(getenv("GHARB_CLEAR")) > 1;
    for (f = 0; f < HB_FRAMES; f++) {
        float rect[MAX_INST][4][2];
        int has[MAX_INST], n = instances(s, f / HB_FPS, zero, s->list), i, j;
        for (i = 0; i < n; i++)
            has[i] = hull_rect(s, &s->list[i], rect[i]);
        for (i = 0; i < n; i++) {
            if (!has[i])
                continue;
            for (j = i + 1; j < n; j++) {
                float d;
                if (!has[j])
                    continue;
                d = quad_dist((const float (*)[2])rect[i], (const float (*)[2])rect[j]);
                overlaps += d < 0;
                if (d < 3.0f && verbose)
                    dgk_log("HB-CLEAR-AT %d %s,%s %.2f", f, mod_name[s->list[i].base], mod_name[s->list[j].base], d);
                if (d < bmin)
                    bmin = d, bf = f, ba = s->list[i].base, bb = s->list[j].base;
                if ((s->list[i].boat >= 0 || s->list[j].boat >= 0) && d < umin)
                    umin = d, uf = f, ua = s->list[i].base, ub = s->list[j].base;
            }
            for (j = 0; j < s->nshore; j++) {
                float d = wall_dist(&s->shore[j], (const float (*)[2])rect[i]);
                overlaps += d < 0;
                if (d < 0.5f && verbose)
                    dgk_log("HB-CLEAR-AT %d %s,wall%d %.2f", f, mod_name[s->list[i].base], j, d);
                if (d < wmin)
                    wmin = d, wf = f, wa = s->list[i].base, ww = j;
                if (s->list[i].boat >= 0 && d < uwmin)
                    uwmin = d, uwf = f, uwa = s->list[i].base;
            }
        }
    }
    s->ninst = 0;
    /* (all the hulls; then a boat under way with another hull, and with a wall) */
    dgk_log("HB-CLEAR hulls=%.2f frame=%d %s,%s walls=%.2f frame=%d %s,wall%d under_way=%.2f frame=%d %s,%s "
            "under_way_walls=%.2f frame=%d %s overlaps=%d", bmin, bf, mod_name[ba], mod_name[bb], wmin, wf, mod_name[wa],
            ww, umin, uf, mod_name[ua], mod_name[ub], uwmin, uwf, mod_name[uwa], overlaps);
}

static void harb_frame(tctx *t, int f)
{
    harb *s = (harb *)t->p;
    float time = f / HB_FPS, eye[3], at[3], fovy, pl[6][4], rx[3], ry[3];
    static const float up[3] = { 0, 1, 0 };
    uint32_t draws0 = dgk_gfx_draws, tris0 = dgk_gfx_tris;
    r_cam cam;
    int c;
    camera(time, eye, at, &fovy);
    r_cam_persp(&cam, fovy, (float)gb.w / (float)gb.h, ZNEAR, ZFAR);
    r_cam_look(&cam, eye, at, up);
    planes_of(&cam.proj, &cam.view, pl);
    v3(rx, cam.view.m[0], cam.view.m[4], cam.view.m[8]);
    v3(ry, cam.view.m[1], cam.view.m[5], cam.view.m[9]);
    /* the view's rotation transposed: eye space back to the world's, for the cube map's coordinates */
    m4_identity(&s->view_inv);
    for (c = 0; c < 3; c++) {
        s->view_inv.m[c * 4 + 0] = cam.view.m[0 * 4 + c];
        s->view_inv.m[c * 4 + 1] = cam.view.m[1 * 4 + c];
        s->view_inv.m[c * 4 + 2] = cam.view.m[2 * 4 + c];
    }
    for (c = 0; c < (int)s->head.ncells; c++) {
        const hb_cell *cl = &s->cells[c];
        float d2 = 0;
        int k;
        s->visible[c] = c != (int)s->head.sky_cell && cl->nbatch && box_visible(pl, cl->min, cl->max);
        for (k = 0; k < 3; k++) {       /* the eye's distance to the cell's box */
            float v = eye[k] < cl->min[k] ? cl->min[k] - eye[k] : eye[k] > cl->max[k] ? eye[k] - cl->max[k] : 0;
            d2 += v * v;
        }
        s->near_[c] = d2 < NEAR_LOD * NEAR_LOD;
    }
    r_clear(s->head.fog_rgb[0], s->head.fog_rgb[1], s->head.fog_rgb[2], 1);
    plain(0);
    plain(1);
    draw_sky(s, &cam, eye, rx, ry);
    draw_world(s, &cam);
    {
        uint32_t t0 = dgk_gfx_tris, t1, t2;
        s->ninst = instances(s, time, eye, s->list);
        draw_models(s, &cam, pl);
        t1 = dgk_gfx_tris;
        if (build_water(s, &cam, eye, fovy, time)) {
            build_bands(s, pl, eye, time);
            draw_water(s, &cam, time, 1);
        }
        t2 = dgk_gfx_tris;
        s->mat_tris[HB_M_COUNT] = (int)(t1 - t0);
        s->mat_tris[HB_M_COUNT + 1] = (int)(t2 - t1);
    }
    draw_gulls(s, &cam, pl, time, rx, ry);
    fog(s, 0, 0);
    {
        int draws = (int)(dgk_gfx_draws - draws0), tris = (int)(dgk_gfx_tris - tris0);
        if (s->log) {
            int *m = s->mat_tris;
            dgk_log("HB-FRAME %d tris=%d draws=%d (bump %d %d %d lit %d %d %d %d %d %d props %d far %d models %d water %d "
                    "bands %d foam %d)",
                    f, tris, draws, m[HB_M_ASHLAR], m[HB_M_RUBBLE], m[HB_M_CONTAINER], m[HB_M_PAVING], m[HB_M_ASPHALT],
                    m[HB_M_GRASS], m[HB_M_FACADE], m[HB_M_ROOF], m[HB_M_SHED], m[HB_M_PROPS], m[HB_M_FAR],
                    m[HB_M_COUNT], m[HB_M_COUNT + 1], m[HB_M_COUNT + 2], m[HB_M_FOAM]);
        }
        memset(s->mat_tris, 0, sizeof s->mat_tris);
        if (gb.phase == GB_PHASE_TIMED) {
            s->draws += draws;
            s->frames++;
            if (draws > s->draws_max)
                s->draws_max = draws;
            if (tris > s->tris_max)
                s->tris_max = tris;
            t->tris_drawn += tris;
        } else if (gb.phase == GB_PHASE_AFTER && s->frames)
            snprintf(t->note, sizeof t->note, "passes=%d refl=%s draws=%.1f draws_max=%d tris_max=%d",
                     s->units3 ? 1 : 2, s->cube ? "cube" : "sphere", s->draws / s->frames, s->draws_max, s->tris_max);
    }
}

const test_impl impl_gbharb = { harb_setup, harb_frame, harb_done };
