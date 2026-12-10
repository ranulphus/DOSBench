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
 *              carriers, the buoys: their own matrices, lit by GL's lights (the sun GL_LIGHT0, the sky's fill
 *              GL_LIGHT1, colour material), the paint glossy: a cube-map reflection on unit 1 (GL_REFLECTION_MAP)
 *              mixed in by the colour's alpha
 *   water      a grid round the eye each frame: the sea's colour and the cube map's reflection mixed by a
 *              Fresnel-like alpha (more reflection at grazing angles), its normals waving; then the sun's sparkle
 *              added: a scrolling normal map DOT3_RGB with the half-way vector, less a scrolling threshold, times four
 *   no cubes   (the Quadro2; GLBENCH_NOCUBE=1): the same reflections from a sphere map (GL_SPHERE_MAP)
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
#define NEAR_LOD 180.0f                 /* cells nearer than this draw their near models (the cranes' web, trees) */
#define W_RINGS 22                      /* the water's grid round the eye */
#define W_SEGS 24
#define SPR_MAX 64
#define NGULLS 10

typedef struct hbatch {
    r_mesh mesh;
    int mat, lod;
} hbatch;

typedef struct hmodel {
    hb_model m;
    r_mesh mesh;
} hmodel;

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
    r_mesh water, spark, spr;           /* per frame */
    int units3;                         /* a third unit: the bumped surfaces in one pass */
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
    uint32_t sz[8];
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
    if (!h || !cells || !bt || !vx || !ix || !tx || !cube || !mods || sz[0] < sizeof *h || h->version != HB_VERSION ||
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
    { 22.0f, 0, 72.0f }, { -36.0f, 0, 24.0f }, { -88.0f, 0, -10.0f }, { -116.0f, 0, -27.0f }, { -126.0f, 0, -31.5f },
};
#define FERRY_KEYS ((int)(sizeof ferry_keys / sizeof ferry_keys[0]))

static float ferry_u(float t)
{
    float u = 3.37f + 0.105f * t;
    return u > FERRY_KEYS - 1 ? FERRY_KEYS - 1 : u;
}

static void ferry_at(float t, float *pos, float *dir)
{
    float a[3], b[3], u = ferry_u(t), l;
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
    { 10.0f, 4.2f, -21.0f, 84.0f, 3.0f, 12.0f },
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
    if (rm_init(&s->water, (W_RINGS + 6) * (W_SEGS + 1), W_RINGS * W_SEGS * 6) < 0 ||
        rm_init(&s->spark, (W_RINGS + 6) * (W_SEGS + 1), W_RINGS * W_SEGS * 6) < 0 ||
        rm_init(&s->spr, SPR_MAX * 4, SPR_MAX * 6) < 0)
        return -1;
    s->water.span = (r_span *)malloc(16 * sizeof *s->water.span);
    s->spark.span = (r_span *)malloc(16 * sizeof *s->spark.span);
    s->spr.span = (r_span *)malloc(8 * sizeof *s->spr.span);
    if (!s->water.span || !s->spark.span || !s->spr.span)
        return -1;
    s->log = getenv("GHARB_LOG") && atoi(getenv("GHARB_LOG")) > 0;
    cam_fixed = getenv("GHARB_CAM") && sscanf(getenv("GHARB_CAM"), "%f,%f,%f,%f,%f,%f", &cam_put[0], &cam_put[1],
                                              &cam_put[2], &cam_put[3], &cam_put[4], &cam_put[5]) == 6;
    s->fog_start = s->head.fog_start;
    s->fog_end = s->head.fog_end;
    t->frames = HB_FRAMES;
    t->capture_frame = CAPTURE;
    snprintf(t->note, sizeof t->note, "passes=%d refl=%s s3tc=%d tnl=%d", s->units3 ? 1 : 2, s->cube ? "cube" : "sphere",
             s->s3tc, caps.hw_tnl);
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
        free(s->cells);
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

static GLuint base_tex(const harb *s, int mat)
{
    switch (mat) {
    case HB_M_ASHLAR: return s->tex[HB_T_ASHLAR];
    case HB_M_RUBBLE: return s->tex[HB_T_RUBBLE];
    case HB_M_CONTAINER: return s->tex[HB_T_CONTAINER];
    case HB_M_PAVING: return s->tex[HB_T_PAVING];
    case HB_M_ASPHALT: return s->tex[HB_T_ASPHALT];
    case HB_M_GRASS: case HB_M_FAR: return s->tex[HB_T_GRASS];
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
                r_mesh_draw_map(&b->mesh, 0, -1, 0, 1);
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
    r_tex(1, 0);
    /* vertex-lit: the far land, the props (cut-outs) */
    r_tex(0, s->tex[HB_T_GRASS]);
    draw_mat(s, HB_M_FAR, 0);
    r_tex(0, s->tex[HB_T_PROPS]);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GEQUAL, 0.5f);
    r_cull(0);
    draw_mat(s, HB_M_PROPS, 0);
    r_cull(1);
    glDisable(GL_ALPHA_TEST);
}

/* ---- The moving things ---------------------------------------------------------------------------------------- */
typedef struct inst {
    int model;
    float pos[3], dir[3];               /* where, which way its x points (level) */
    float pitch, roll;                  /* degrees: the bow up, the right side down */
} inst;

#define MAX_INST 40

static float bob(float t, float f, float ph) { return sinf(2 * PI_F * f * t + ph); }

static int instances(harb *s, float t, inst *out)
{
    int n = 0, k;
    inst *q;
    /* the ferry */
    q = &out[n++];
    q->model = HB_MOD_FERRY;
    ferry_at(t, q->pos, q->dir);
    q->pos[1] = -s->models[HB_MOD_FERRY].m.draft + 0.06f * bob(t, 0.11f, 0.3f);
    q->pitch = 0.35f * bob(t, 0.09f, 1.0f);
    q->roll = 0.5f * bob(t, 0.07f, 2.0f);
    /* the ship, moored; its cargo */
    for (k = 0; k < 2; k++) {
        q = &out[n++];
        q->model = k ? HB_MOD_CARGO : HB_MOD_SHIP;
        v3(q->pos, HB_SHIP_X, -s->models[HB_MOD_SHIP].m.draft, HB_SHIP_Z);
        v3(q->dir, 0, 0, -1);
        q->pitch = q->roll = 0;
    }
    /* the tug, up the basin past the ship */
    q = &out[n++];
    q->model = HB_MOD_TUG;
    v3(q->pos, 34.0f + 6.0f * sinf(t * 0.08f), -s->models[HB_MOD_TUG].m.draft + 0.05f * bob(t, 0.2f, 0), 126.0f - 3.1f * t);
    v3(q->dir, 0.08f * cosf(t * 0.08f), 0, -1);
    q->pitch = 0.6f * bob(t, 0.16f, 0.5f);
    q->roll = 0.9f * bob(t, 0.13f, 1.7f);
    /* the fishing boats, moored along the quay, bows east */
    for (k = 0; k < HB_FISH; k++) {
        q = &out[n++];
        q->model = HB_MOD_FISH0 + k % 3;
        v3(q->pos, hb_fish_x[k], -s->models[q->model].m.draft + 0.09f * bob(t, 0.23f + 0.02f * k, 1.3f * k), HB_FISH_Z);
        v3(q->dir, 1, 0, 0);
        q->pitch = 0.8f * bob(t, 0.19f + 0.015f * k, 0.7f * k);
        q->roll = 2.0f * bob(t, 0.15f + 0.02f * k, 2.1f * k);
    }
    /* the sailing boats: moored at the pontoon, and two under sail off the breakwater */
    for (k = 0; k < HB_SAIL_MOORED; k++) {
        q = &out[n++];
        q->model = HB_MOD_SAIL;
        v3(q->pos, HB_PONTOON_X + (k & 1 ? 3.6f : -3.6f), -s->models[HB_MOD_SAIL].m.draft + 0.07f * bob(t, 0.27f, k * 1.1f),
           -26.0f + 14.0f * (k >> 1));
        v3(q->dir, 0, 0, 1);
        q->pitch = 1.0f * bob(t, 0.21f, k * 0.9f);
        q->roll = 2.5f * bob(t, 0.17f, k * 1.7f);
    }
    for (k = 0; k < 2; k++) {
        q = &out[n++];
        q->model = HB_MOD_SAIL;
        v3(q->pos, (k ? 140.0f : -60.0f) - 3.2f * t, -s->models[HB_MOD_SAIL].m.draft + 0.1f * bob(t, 0.25f, k), k ? 332.0f : 245.0f);
        v3(q->dir, -1, 0, 0.12f);
        q->pitch = 1.5f * bob(t, 0.22f, k);
        q->roll = -14.0f + 2.0f * bob(t, 0.18f, k + 1);   /* heeled by the breeze from the south */
    }
    /* the cranes' trolleys, out over the ship and back */
    for (k = 0; k < HB_CRANES; k++) {
        q = &out[n++];
        q->model = HB_MOD_TROLLEY;
        v3(q->pos, 66.0f + 34.0f * sinf(t * 0.21f + 2.1f * k), HB_CRANE_BOOM_Y - 0.2f, hb_crane_z[k]);
        v3(q->dir, 1, 0, 0);
        q->pitch = q->roll = 0;
    }
    /* the straddle carriers along the yard's lanes */
    for (k = 0; k < 2; k++) {
        float ph = fmodf(t * 4.2f / 130.0f + 0.37f * k, 2.0f), x = ph < 1 ? 122.0f + 130.0f * ph : 122.0f + 130.0f * (2 - ph);
        q = &out[n++];
        q->model = HB_MOD_STRADDLE;
        v3(q->pos, x, HB_QUAY_Y, k ? 8.0f : -50.0f);
        v3(q->dir, ph < 1 ? 1.0f : -1.0f, 0, 0);
        q->pitch = q->roll = 0;
    }
    /* the buoys at the mouth */
    for (k = 0; k < 2; k++) {
        q = &out[n++];
        q->model = k ? HB_MOD_BUOY_G : HB_MOD_BUOY_R;
        v3(q->pos, k ? 92.0f : 54.0f, 0.15f * bob(t, 0.3f, k * 2.0f), k ? 120.0f : 150.0f);
        v3(q->dir, 1, 0, 0);
        q->pitch = 4.0f * bob(t, 0.26f, k);
        q->roll = 4.0f * bob(t, 0.31f, k + 1.0f);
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

static void draw_models(harb *s, const r_cam *cam, const float pl[6][4], float t)
{
    static const GLfloat sun_d[4] = { HB_SUN_R * 1.05f, HB_SUN_G * 1.05f, HB_SUN_B * 1.05f, 1 },
                         sun_s[4] = { 0.95f, 0.92f, 0.82f, 1 }, sky_d[4] = { 0.22f, 0.26f, 0.32f, 1 },
                         amb[4] = { HB_AMB_R * 0.80f, HB_AMB_G * 0.80f, HB_AMB_B * 0.80f, 1 }, zero[4] = { 0, 0, 0, 1 },
                         spec[4] = { 0.55f, 0.55f, 0.55f, 1 };
    GLfloat sun_p[4] = { HB_SUN_X, HB_SUN_Y, HB_SUN_Z, 0 }, sky_p[4] = { 0.15f, 1.0f, 0.1f, 0 };
    inst list[MAX_INST];
    int n = instances(s, t, list), k;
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
    /* unit 0 the props atlas, unit 1 the reflection mixed in by the paint's gloss (the colour's alpha) */
    r_tex(0, s->tex[HB_T_PROPS]);
    plain(0);
    reflection_on(s, 1);
    combine(1, GL_INTERPOLATE_ARB, GL_TEXTURE, GL_SRC_COLOR, GL_PREVIOUS_ARB, GL_SRC_COLOR, GL_PREVIOUS_ARB,
            GL_SRC_ALPHA, 1.0f);
    for (k = 0; k < n; k++) {
        const hmodel *m = &s->models[list[k].model];
        mat4 mm;
        if (!sphere_visible(pl, list[k].pos, m->m.radius))
            continue;
        inst_matrix(&list[k], &mm);
        r_tex(0, list[k].model == HB_MOD_CARGO ? s->tex[HB_T_CONTAINER] : s->tex[HB_T_PROPS]);
        r_cam_load(cam, &mm);
        r_mesh_draw_map(&m->mesh, 0, -1, 1, 1);
    }
    reflection_off(s, 1);
    plain(1);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
    glDisable(GL_COLOR_MATERIAL);
    glColor4f(1, 1, 1, 1);
    r_cam_load(cam, NULL);
}

/* ---- The water ---------------------------------------------------------------------------------------------- */
/* The water's slope at (x, z): a few long, low swells crossing (a calm morning), each fading out where the
 * grid's vertices round the eye are too far apart to follow it (dist). The sparkle's normal map has the ripples. */
static void wave_normal(float x, float z, float t, float dist, float *n)
{
    static const float w[4][4] = {      /* direction x, z (unit), wavelength m, slope */
        { 0.80f, 0.60f, 90.0f, 0.030f }, { -0.30f, 0.95f, 61.0f, 0.026f }, { 0.97f, -0.24f, 37.0f, 0.022f },
        { 0.45f, 0.89f, 23.0f, 0.018f },
    };
    float dx = 0, dz = 0, l;
    int k;
    for (k = 0; k < 4; k++) {
        float kk = 2 * PI_F / w[k][2], ph = kk * (w[k][0] * x + w[k][1] * z) - sqrtf(9.81f * kk) * t + k * 1.7f;
        float a = w[k][3] / (1.0f + dist / (w[k][2] * 2.5f)), c = cosf(ph) * a;
        dx += c * w[k][0];
        dz += c * w[k][1];
    }
    v3(n, -dx, 1.0f, -dz);
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    n[0] /= l, n[1] /= l, n[2] /= l;
}

static void build_water(harb *s, const float *eye, const float *at, float fovy, float t)
{
    static const float L[3] = { HB_SUN_X, HB_SUN_Y, HB_SUN_Z };
    float f[3], rgt[3], pitch, span, hl;
    int j, i, row0;
    r_mesh *w = &s->water, *sp = &s->spark;
    v3(f, at[0] - eye[0], 0, at[2] - eye[2]);
    hl = sqrtf(f[0] * f[0] + f[2] * f[2]);
    pitch = atan2f(at[1] - eye[1], hl);
    if (hl < 1e-4f)
        v3(f, 0, 0, -1);
    else
        f[0] /= hl, f[2] /= hl;
    v3(rgt, -f[2], 0, f[0]);
    /* the sector round the view: the horizontal half angle and a margin, all round when looking well down */
    span = 0.5f * fovy * PI_F / 180.0f * ((float)gb.w / gb.h) + 0.5f + clampf(-pitch - 0.25f, 0, 1) * 2.5f;
    if (span > PI_F)
        span = PI_F;
    dyn_reset(w);
    dyn_reset(sp);
    for (row0 = 0; row0 < W_RINGS; row0 += 7) {         /* chunks of 8 rings (8 x 29 vertices) a span */
        int row1 = row0 + 7 < W_RINGS ? row0 + 7 : W_RINGS, base;
        span_room(w, (row1 - row0 + 1) * (W_SEGS + 1));
        span_room(sp, (row1 - row0 + 1) * (W_SEGS + 1));
        base = w->nv;
        for (j = row0; j <= row1; j++) {
            float r = 0.6f + 2900.0f * powf((float)j / W_RINGS, 2.6f);
            for (i = 0; i <= W_SEGS; i++) {
                float a = -span + 2 * span * i / W_SEGS, d[3], p[3], n[3], v[3], dist, cv, fr, hh[3], fade, l, k2;
                r_vtx *o = &w->v[w->nv++], *q = &sp->v[sp->nv++];
                int c;
                v3(d, f[0] * cosf(a) + rgt[0] * sinf(a), 0, f[2] * cosf(a) + rgt[2] * sinf(a));
                v3(p, eye[0] + d[0] * r, 0, eye[2] + d[2] * r);
                v3(v, eye[0] - p[0], eye[1], eye[2] - p[2]);
                dist = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                v[0] /= dist, v[1] /= dist, v[2] /= dist;
                wave_normal(p[0], p[2], t, dist, n);
                cv = clampf(n[0] * v[0] + n[1] * v[1] + n[2] * v[2], 0, 1);
                fr = 1.0f - cv;
                fr = 0.08f + 0.92f * fr * fr * fr * fr;
                k2 = smooth01(dist / 700.0f);
                memcpy(o->pos, p, 12);
                memcpy(o->nrm, n, 12);
                o->rgba[0] = c8(lerpf(s->head.sea_rgb[0], s->head.sea_far_rgb[0], k2));
                o->rgba[1] = c8(lerpf(s->head.sea_rgb[1], s->head.sea_far_rgb[1], k2));
                o->rgba[2] = c8(lerpf(s->head.sea_rgb[2], s->head.sea_far_rgb[2], k2));
                o->rgba[3] = c8(fr);
                o->uv0[0] = p[0] / 6.0f, o->uv0[1] = p[2] / 6.0f;
                o->uv1[0] = p[0] / 4.3f, o->uv1[1] = p[2] / 4.3f;
                /* the sparkle: the half-way vector in the water's tangent space (x along u, z along v, y out),
                   shortened near and far */
                for (c = 0; c < 3; c++)
                    hh[c] = L[c] + v[c];
                l = sqrtf(hh[0] * hh[0] + hh[1] * hh[1] + hh[2] * hh[2]);
                fade = smooth01((dist - 2.0f) / 12.0f) * (1.0f - smooth01((dist - 500.0f) / 900.0f)) * 0.985f;
                *q = *o;
                q->rgba[0] = c8(0.5f + 0.5f * hh[0] / l * fade);
                q->rgba[1] = c8(0.5f + 0.5f * hh[2] / l * fade);
                q->rgba[2] = c8(0.5f + 0.5f * hh[1] / l * fade);
                q->rgba[3] = 255;
            }
        }
        for (j = 0; j < row1 - row0; j++)
            for (i = 0; i < W_SEGS; i++) {
                int a = base + j * (W_SEGS + 1) + i, b = a + W_SEGS + 1;
                /* (anticlockwise from above: the ring further out is b) */
                w->idx[w->ni++] = (uint16_t)a, w->idx[w->ni++] = (uint16_t)(b + 1), w->idx[w->ni++] = (uint16_t)b;
                w->idx[w->ni++] = (uint16_t)a, w->idx[w->ni++] = (uint16_t)(a + 1), w->idx[w->ni++] = (uint16_t)(b + 1);
                sp->idx[sp->ni++] = (uint16_t)a, sp->idx[sp->ni++] = (uint16_t)(b + 1), sp->idx[sp->ni++] = (uint16_t)b;
                sp->idx[sp->ni++] = (uint16_t)a, sp->idx[sp->ni++] = (uint16_t)(a + 1), sp->idx[sp->ni++] = (uint16_t)(b + 1);
            }
        if (row1 == W_RINGS)
            break;
        row0 = row1 - 7;            /* (the next chunk starts on this one's last ring) */
    }
    span_close(w);
    span_close(sp);
}

static void draw_water(harb *s, const r_cam *cam, float t)
{
    r_cam_load(cam, NULL);
    fog(s, 1, 0);
    r_cull(0);
    /* the sea's colour and the reflection, mixed by the Fresnel alpha */
    r_tex(1, 0);
    reflection_on(s, 0);
    combine(0, GL_INTERPOLATE_ARB, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
            GL_SRC_ALPHA, 1.0f);
    r_mesh_draw_map(&s->water, -1, -1, 1, 1);
    reflection_off(s, 0);
    plain(0);
    /* the sparkle: the normal map's dot product with the half-way vector, less the scrolling threshold, times 4 */
    r_tex(0, s->tex[HB_N_WATER]);
    combine(0, GL_DOT3_RGB_ARB, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
            GL_SRC_COLOR, 1.0f);
    glMatrixMode(GL_TEXTURE);           /* (turned off the grid's axes, a little larger: no rows of glints) */
    glLoadIdentity();
    glTranslatef(0.021f * t, 0.013f * t, 0);
    glRotatef(31.0f, 0, 0, 1);
    glScalef(0.8f, 0.8f, 1);
    glMatrixMode(GL_MODELVIEW);
    r_tex(1, s->tex[HB_T_SPARK]);
    combine(1, GL_SUBTRACT_ARB, GL_PREVIOUS_ARB, GL_SRC_COLOR, GL_TEXTURE, GL_SRC_COLOR, GL_PRIMARY_COLOR_ARB,
            GL_SRC_COLOR, 4.0f);
    r_unit(1);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glTranslatef(-0.017f * t, 0.029f * t, 0);
    glRotatef(-47.0f, 0, 0, 1);
    glMatrixMode(GL_MODELVIEW);
    r_blend(R_BLEND_ADD);
    r_depth(1, 0);
    fog(s, 1, 2);
    r_mesh_draw_map(&s->spark, 0, 1, 0, 1);
    r_blend(R_BLEND_OFF);
    r_depth(1, 1);
    fog(s, 1, 0);
    r_unit(1);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    r_unit(0);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    plain(1);
    plain(0);
    r_tex(1, 0);
    r_cull(1);
}

/* ---- The gulls ------------------------------------------------------------------------------------------------ */
static void draw_gulls(harb *s, const r_cam *cam, const float pl[6][4], float t, const float *rx, const float *ry)
{
    static const float centre[NGULLS][4] = {    /* x, y, z, radius of each one's circle */
        { -30.0f, 14.0f, -38.0f, 14.0f }, { 0.0f, 11.0f, -32.0f, 10.0f }, { 20.0f, 18.0f, -44.0f, 18.0f },
        { -50.0f, 9.0f, -30.0f, 9.0f }, { 38.0f, 26.0f, 168.0f, 16.0f }, { 44.0f, 20.0f, 176.0f, 11.0f },
        { 60.0f, 34.0f, 20.0f, 22.0f }, { -12.0f, 22.0f, -20.0f, 24.0f }, { -110.0f, 13.0f, -30.0f, 15.0f },
        { 10.0f, 8.0f, -25.0f, 7.0f },
    };
    int k;
    r_cam_load(cam, NULL);
    dyn_reset(&s->spr);
    for (k = 0; k < NGULLS; k++) {
        const float *c = centre[k];
        float a = t * (0.35f + 0.04f * k) * (k & 1 ? 1.0f : -1.0f) + k * 1.3f, p[3], uv[4];
        int beat = (int)floorf(t * (5.0f + 0.4f * k) + k) % 4;
        uint8_t col[4] = { 250, 250, 248, 255 };
        v3(p, c[0] + c[3] * cosf(a), c[1] + 1.5f * sinf(t * 0.6f + k), c[2] + c[3] * sinf(a));
        if (!sphere_visible(pl, p, 1.0f))
            continue;
        if (beat == 3)
            beat = 1;
        uv[0] = HB_GULL_U0 + HB_GULL_W * beat + 0.004f, uv[2] = uv[0] + HB_GULL_W - 0.008f;
        uv[1] = HB_GULL_V0 + 0.004f, uv[3] = HB_GULL_V0 + HB_GULL_H - 0.004f;
        sprite(&s->spr, p, rx, ry, 0.75f, 0.75f, col, uv);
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
        draw_models(s, &cam, pl, time);
        t1 = dgk_gfx_tris;
        build_water(s, eye, at, fovy, time);
        draw_water(s, &cam, time);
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
            dgk_log("HB-FRAME %d tris=%d draws=%d (bump %d %d %d lit %d %d %d %d %d %d props %d far %d models %d water %d)",
                    f, tris, draws, m[HB_M_ASHLAR], m[HB_M_RUBBLE], m[HB_M_CONTAINER], m[HB_M_PAVING], m[HB_M_ASPHALT],
                    m[HB_M_GRASS], m[HB_M_FACADE], m[HB_M_ROOF], m[HB_M_SHED], m[HB_M_PROPS], m[HB_M_FAR],
                    m[HB_M_COUNT], m[HB_M_COUNT + 1]);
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
