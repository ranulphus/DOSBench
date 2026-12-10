/* t_ext.c - extension tests with geometry of their own (docs/tests.md):
 *
 *   GF5CUB  (dx7, GL_ARB_texture_cube_map)  cube-map reflection fill: 8 layers covering the screen, each a wall of
 *           16x12 cells a unit in front of the camera, its normals bulging like a lens about a point of its own;
 *           GL_REFLECTION_MAP_ARB generates the coordinates into a cube map of six 128x128 faces (linear, no
 *           mipmaps: the Radeons can't mipmap one; conformance t42's set-up). Mpixels/s
 *   GF5BIL, GF5TRI, GF5ANI (base; GF5ANI GL_EXT_texture_filter_anisotropic)  a floor receding from the camera to
 *           2 degrees under the horizon (conformance t37's), 4 layers of it covering the screen, a mipmapped
 *           256x256 checker: bilinear (GL_LINEAR_MIPMAP_NEAREST), trilinear (GL_LINEAR_MIPMAP_LINEAR), and trilinear
 *           at 16x anisotropy (the card's most, if less: the note's af). The preset's anisotropy is not applied:
 *           the three differ in the filter alone. Mpixels/s
 *   GF5MSA  (base)  MSAA's cost: the same scene at whatever samples the screen has (-samples; a run asked for some
 *           but given none is skipped): 4 layers covering the screen, each a 32x24 grid of triangles with its
 *           inner corners jittered (edges at every angle), Gouraud and textured, depth-tested and written. The note
 *           says samples=; the cost is one run's rate over another's at 0 (docs/glosbench.md). Mpixels/s
 *   GF5OCC  (base, GL_ARB_occlusion_query)  a wall sliding across the screen, then 256 16x16 quads in a 16x16
 *           grid behind its plane, each drawn in a query of its own (depth tested, not written), from a pool of 64
 *           query objects (DOS-GL holds 64 at most): 4 rounds a frame, each round's results read before the pool
 *           is used again, as an engine with a pool does. Kqueries/s (kquery_s); the note's visible= and samples=
 *           are the saved frame's
 *   GF5SPR  (base, GL_ARB_point_sprite or GL_NV_point_sprite)  point sprites: 1024 of 32 pixels, then 4096 of 8,
 *           from a vertex buffer (positions and colours), each a soft round particle (a 32x32 mipmapped texture,
 *           GL_COORD_REPLACE, modulated by its colour), alpha blended over a clear, no depth; the cloud turning about
 *           the screen's middle, always inside it. Kpoints/s (kpoint_s); Mpixels/s the sprites' squares */
#include "gb.h"
#include "dgk/app.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EYE_D 10.0f

static uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static void put(r_mesh *m, float x, float y, float z, const float n[3], uint32_t rgba, float u, float v)
{
    r_vtx p;
    p.pos[0] = x;
    p.pos[1] = y;
    p.pos[2] = z;
    p.nrm[0] = n[0];
    p.nrm[1] = n[1];
    p.nrm[2] = n[2];
    p.rgba[0] = (uint8_t)(rgba >> 24);
    p.rgba[1] = (uint8_t)(rgba >> 16);
    p.rgba[2] = (uint8_t)(rgba >> 8);
    p.rgba[3] = (uint8_t)rgba;
    p.uv0[0] = p.uv1[0] = u;
    p.uv0[1] = p.uv1[1] = v;
    rm_vertex(m, &p);
}

/* A grid of gx x gy cells' triangles over the vertices just added (row by row, (gx + 1) a row from base). */
static void grid_tris(r_mesh *m, int base, int gx, int gy)
{
    int x, y;
    for (y = 0; y < gy; y++)
        for (x = 0; x < gx; x++) {
            int a = base + y * (gx + 1) + x, b = a + gx + 1;
            rm_tri(m, a, b, a + 1);
            rm_tri(m, a + 1, b, b + 1);
        }
}

static void fail_note(tctx *t, const char *why)
{
    snprintf(t->note, sizeof t->note, "why=%s", why);
}

/* ---- GF5CUB: cube-map reflection fill --------------------------------------------------------------------- */
#define CUBE_LAYERS 8
#define CUBE_GX 16
#define CUBE_GY 12
#define CUBE_FACE 128

typedef struct cube {
    r_mesh mesh;
    GLuint tex;
} cube;

static int cube_setup(tctx *t)
{
    static const uint32_t face[6][2] = { { 0xDC3C3Cu, 0x501818u }, { 0x3CC8C8u, 0x184848u }, { 0x3CC83Cu, 0x184818u },
                                         { 0xC83CC8u, 0x481848u }, { 0x3C3CDCu, 0x181850u }, { 0xDCC83Cu, 0x504818u } };
    cube *s = (cube *)calloc(1, sizeof *s);
    float b = (float)tan(30.0 * VM_PI / 180.0) * 1.02f, a = b * (float)gb.w / (float)gb.h;
    uint8_t *img;
    int i, x, y, f;
    t->p = s;
    if (!s)
        return -1;
    if (!caps.cube)
        return gb_skip(t, "GL_ARB_texture_cube_map");
    if (rm_init(&s->mesh, CUBE_LAYERS * (CUBE_GX + 1) * (CUBE_GY + 1), CUBE_LAYERS * CUBE_GX * CUBE_GY * 6) < 0)
        return -1;
    for (i = 0; i < CUBE_LAYERS; i++) {
        /* the lens's centre (cx, cy) and strength k, each layer its own */
        float cx = a * (-0.6f + 0.4f * (float)(i * 3 % 4)), cy = b * (-0.5f + 0.33f * (float)(i * 5 % 4));
        float k = 0.6f + 0.1f * (float)(i % 4);
        int base = s->mesh.nv;
        for (y = 0; y <= CUBE_GY; y++)
            for (x = 0; x <= CUBE_GX; x++) {
                float px = -a + 2.0f * a * (float)x / CUBE_GX, py = -b + 2.0f * b * (float)y / CUBE_GY, n[3], l;
                n[0] = k * (px - cx) / a;
                n[1] = k * (py - cy) / b;
                n[2] = 1.0f;
                l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                n[0] /= l;
                n[1] /= l;
                n[2] /= l;
                put(&s->mesh, px, py, -1.0f, n, 0xFFFFFFFFu, 0, 0);
            }
        grid_tris(&s->mesh, base, CUBE_GX, CUBE_GY);
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0 || r_mesh_upload(&s->mesh) < 0)
        return -1;
    img = (uint8_t *)malloc(CUBE_FACE * CUBE_FACE * 4);
    if (!img)
        return -1;
    r_tex(0, 0);
    r_unit(0);
    glGenTextures(1, &s->tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, s->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (f = 0; f < 6; f++) {
        ri_checker(img, CUBE_FACE, CUBE_FACE, 4, face[f][0], face[f][1], 50 + f);
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + (GLenum)f, 0, GL_RGBA, CUBE_FACE, CUBE_FACE, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, img);
        r_tex_bytes += CUBE_FACE * CUBE_FACE * 4;
    }
    free(img);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARB, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, 0);
    if (glGetError() != GL_NO_ERROR) {
        fail_note(t, "cube_map_refused");
        return -1;
    }
    t->pixels = (double)CUBE_LAYERS * gb.w * gb.h;
    t->tris = 2.0 * CUBE_LAYERS * CUBE_GX * CUBE_GY;
    snprintf(t->note, sizeof t->note, "layers=%d face=%d vbo=%d", CUBE_LAYERS, CUBE_FACE, s->mesh.vbo != 0);
    return 0;
}

static void cube_frame(tctx *t, int f)
{
    cube *s = (cube *)t->p;
    r_cam cam;
    (void)f;                                    /* every frame the same */
    r_cam_persp(&cam, 60.0f, (float)gb.w / (float)gb.h, 0.1f, 10.0f);
    m4_identity(&cam.view);                     /* (eye space: the reflections in it) */
    r_cam_load(&cam, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, 0);
    r_texenv(0, GL_MODULATE);
    r_unit(0);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, s->tex);
    glEnable(GL_TEXTURE_CUBE_MAP_ARB);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP_ARB);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP_ARB);
    glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_REFLECTION_MAP_ARB);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_GEN_R);
    r_mesh_draw(&s->mesh, 0, 1);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glDisable(GL_TEXTURE_CUBE_MAP_ARB);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, 0);
}

static void cube_done(tctx *t)
{
    cube *s = (cube *)t->p;
    if (s) {
        if (s->tex)
            glDeleteTextures(1, &s->tex);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbcube = { cube_setup, cube_frame, cube_done };

/* ---- GF5BIL, GF5TRI, GF5ANI: a receding floor --------------------------------------------------------------- */
#define FLOOR_LAYERS 4
#define FLOOR_G 12
#define FLOOR_PITCH 27.0f               /* degrees down: with fovy 50, the top row 2 degrees under the horizon */

typedef struct plane {
    r_mesh mesh;
    GLuint tex;
} plane;

static int plane_setup(tctx *t)
{
    static const char *const names[3] = { "bilinear", "trilinear", "aniso" };
    plane *s = (plane *)calloc(1, sizeof *s);
    int v = t->def->param, i, x, z;
    float af = caps.max_aniso < 16.0f ? caps.max_aniso : 16.0f;
    uint8_t *img;
    t->p = s;
    if (!s || v < 0 || v > 2)
        return -1;
    if (v == 2 && caps.max_aniso <= 1.0f)
        return gb_skip(t, "GL_EXT_texture_filter_anisotropic");
    if (rm_init(&s->mesh, FLOOR_LAYERS * (FLOOR_G + 1) * (FLOOR_G + 1), FLOOR_LAYERS * FLOOR_G * FLOOR_G * 6) < 0)
        return -1;
    for (i = 0; i < FLOOR_LAYERS; i++) {
        static const float n[3] = { 0, 1, 0 };
        int base = s->mesh.nv;
        for (z = 0; z <= FLOOR_G; z++)          /* x -60 to 60, z 0 to -60: past every edge of the view */
            for (x = 0; x <= FLOOR_G; x++) {
                float px = -60.0f + 120.0f * (float)x / FLOOR_G, pz = -60.0f * (float)z / FLOOR_G;
                put(&s->mesh, px, 0.0f, pz, n, 0xFFFFFFFFu, 0.5f * px + 0.125f * (float)i, 0.5f * pz + 0.0625f * (float)i);
            }
        grid_tris(&s->mesh, base, FLOOR_G, FLOOR_G);
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0 || r_mesh_upload(&s->mesh) < 0)
        return -1;
    img = (uint8_t *)malloc(256 * 256 * 4);
    if (!img)
        return -1;
    ri_checker(img, 256, 256, 16, 0xE8E0C8u, 0x485868u, 9);
    r_tex_aniso(1.0f);                          /* (the filter alone differs: not the preset's anisotropy) */
    s->tex = r_tex_make(img, 256, 256, R_TEX_MIPMAP | (v ? R_TEX_TRILINEAR : 0));
    r_tex_aniso(gb.aniso);
    free(img);
    if (!s->tex)
        return -1;
    if (v == 2)                                 /* (r_tex_make left it bound on unit 0) */
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, af);
    t->pixels = (double)FLOOR_LAYERS * gb.w * gb.h;
    t->tris = 2.0 * FLOOR_LAYERS * FLOOR_G * FLOOR_G;
    snprintf(t->note, sizeof t->note, "filter=%s af=%d layers=%d", names[v], v == 2 ? (int)af : 1, FLOOR_LAYERS);
    return 0;
}

static void plane_frame(tctx *t, int f)
{
    static const float eye[3] = { 0, 1, 0 }, up[3] = { 0, 1, 0 };
    plane *s = (plane *)t->p;
    float p = FLOOR_PITCH * (float)VM_PI / 180.0f, at[3];
    r_cam cam;
    (void)f;                                    /* every frame the same */
    at[0] = 0;
    at[1] = 1.0f - sinf(p);
    at[2] = -cosf(p);
    r_cam_persp(&cam, 50.0f, (float)gb.w / (float)gb.h, 0.1f, 100.0f);
    r_cam_look(&cam, eye, at, up);
    r_cam_load(&cam, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, s->tex);
    r_texenv(0, GL_MODULATE);
    r_mesh_draw(&s->mesh, 1, 0);
    r_tex(0, 0);
}

static void plane_done(tctx *t)
{
    plane *s = (plane *)t->p;
    if (s) {
        r_tex_free(&s->tex);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbplane = { plane_setup, plane_frame, plane_done };

/* ---- GF5MSA: multisampling's cost ------------------------------------------------------------------------- */
#define MS_LAYERS 4
#define MS_GX 32
#define MS_GY 24

typedef struct msaa {
    r_mesh mesh;
    GLuint tex;
} msaa;

static int msaa_setup(tctx *t)
{
    msaa *s = (msaa *)calloc(1, sizeof *s);
    float x0 = -2.0f, y0 = -2.0f, cw = ((float)gb.w + 4.0f) / MS_GX, ch = ((float)gb.h + 4.0f) / MS_GY;
    int i, x, y;
    uint8_t *img;
    t->p = s;
    if (!s)
        return -1;
    if (gb.samples_asked > 1 && dgk_app.samples < 2) {     /* asked for samples, given none: no cost to measure */
        snprintf(t->note, sizeof t->note, "why=needs_samples:asked_%d_got_%d", gb.samples_asked, dgk_app.samples);
        return 1;
    }
    if (rm_init(&s->mesh, MS_LAYERS * (MS_GX + 1) * (MS_GY + 1), MS_LAYERS * MS_GX * MS_GY * 6) < 0)
        return -1;
    for (i = 0; i < MS_LAYERS; i++) {
        static const float n[3] = { 0, 0, 1 };
        int base = s->mesh.nv;
        for (y = 0; y <= MS_GY; y++)
            for (x = 0; x <= MS_GX; x++) {
                uint32_t h = hash32((uint32_t)(i * 4099 + y * 97 + x) * 2654435761u);
                float px = x0 + cw * (float)x, py = y0 + ch * (float)y;
                uint32_t rgba = 0xFFu | (uint32_t)(150 + (h >> 8) % 106) << 24 | (uint32_t)(150 + (h >> 16) % 106) << 16 |
                                (uint32_t)(150 + (h >> 24) % 106) << 8;
                if (x > 0 && x < MS_GX && y > 0 && y < MS_GY) {      /* inner corners jittered up to 0.35 of a cell */
                    px += cw * 0.35f * ((float)(h & 255) / 127.5f - 1.0f);
                    py += ch * 0.35f * ((float)((h >> 4) & 255) / 127.5f - 1.0f);
                }
                put(&s->mesh, px, py, 0.0f, n, rgba, px / 256.0f + 0.125f * (float)i, py / 256.0f + 0.0625f * (float)i);
            }
        grid_tris(&s->mesh, base, MS_GX, MS_GY);
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0 || r_mesh_upload(&s->mesh) < 0)
        return -1;
    img = (uint8_t *)malloc(256 * 256 * 4);
    if (!img)
        return -1;
    ri_checker(img, 256, 256, 8, 0xE6DC5Au, 0x5A8CC8u, 3);
    s->tex = r_tex_make(img, 256, 256, 0);
    free(img);
    if (!s->tex)
        return -1;
    t->pixels = (double)MS_LAYERS * gb.w * gb.h;
    t->tris = 2.0 * MS_LAYERS * MS_GX * MS_GY;
    snprintf(t->note, sizeof t->note, "samples=%d layers=%d", dgk_app.samples, MS_LAYERS);
    return 0;
}

static void msaa_frame(tctx *t, int f)
{
    msaa *s = (msaa *)t->p;
    r_cam cam;
    (void)f;                                    /* every frame the same */
    r_clear(0.1f, 0.1f, 0.12f, 1);
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    r_cam_load(&cam, NULL);
    r_depth(1, 1);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, s->tex);
    r_texenv(0, GL_MODULATE);
    r_mesh_draw(&s->mesh, 1, 0);
    r_tex(0, 0);
}

static void msaa_done(tctx *t)
{
    msaa *s = (msaa *)t->p;
    if (s) {
        r_tex_free(&s->tex);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbmsaa = { msaa_setup, msaa_frame, msaa_done };

/* ---- GF5OCC: occlusion queries ---------------------------------------------------------------------------- */
#define QN 16                           /* a QN x QN grid of quads, a query each */
#define QPX 16                          /* their size in pixels */
#define QPOOL 64                        /* query objects, used QN * QN / QPOOL times a frame */

typedef struct occ {
    r_mesh mesh;
    GLuint q[QPOOL];
} occ;

static int occ_setup(tctx *t)
{
    static const float n[3] = { 0, 0, 1 };
    occ *s = (occ *)calloc(1, sizeof *s);
    float w2 = (float)gb.w / 2.0f, cw = (float)gb.w / QN, ch = (float)gb.h / QN;
    int i;
    t->p = s;
    if (!s)
        return -1;
    if (!caps.occ)
        return gb_skip(t, "GL_ARB_occlusion_query");
    if (rm_init(&s->mesh, 4 + QN * QN * 4, 6 + QN * QN * 6) < 0)
        return -1;
    {   /* the wall: half the screen wide, a unit nearer the eye than the quads */
        const float p[4][3] = { { 0, -2, 1 }, { w2, -2, 1 }, { w2, (float)gb.h + 2, 1 }, { 0, (float)gb.h + 2, 1 } };
        static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        rm_quad(&s->mesh, p, uv, 0x606878FFu);
    }
    for (i = 0; i < QN * QN; i++) {
        float x = cw * (float)(i % QN) + (cw - QPX) / 2, y = ch * (float)(i / QN) + (ch - QPX) / 2;
        uint32_t rgba = 0xFFu | (uint32_t)(80 + i % QN * 11) << 24 | (uint32_t)(80 + i / QN * 11) << 16 | 0xC000u;
        int b = s->mesh.nv;
        put(&s->mesh, x, y, 0, n, rgba, 0, 0);
        put(&s->mesh, x + QPX, y, 0, n, rgba, 0, 0);
        put(&s->mesh, x + QPX, y + QPX, 0, n, rgba, 0, 0);
        put(&s->mesh, x, y + QPX, 0, n, rgba, 0, 0);
        rm_tri(&s->mesh, b, b + 1, b + 2);
        rm_tri(&s->mesh, b, b + 2, b + 3);
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0 || r_mesh_upload(&s->mesh) < 0)
        return -1;
    rgl.gen_queries(QPOOL, s->q);
    if (glGetError() != GL_NO_ERROR) {
        fail_note(t, "queries_refused");
        return -1;
    }
    gb.rate_key = "kquery_s";
    gb.rate_n = QN * QN;
    gb.rate_div = 1000.0;
    t->tris = 2.0 + 2.0 * QN * QN;
    snprintf(t->note, sizeof t->note, "queries=%d pool=%d", QN * QN, QPOOL);
    return 0;
}

static void occ_frame(tctx *t, int f)
{
    occ *s = (occ *)t->p;
    unsigned long samples = 0;
    int i, round, visible = 0;
    r_cam cam;
    mat4 m;
    r_clear(0.08f, 0.08f, 0.1f, 1);
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    m4_identity(&m);                            /* the wall slides across, back to the left after half a screen */
    m4_translate(&m, (float)((f * 13) % (gb.w / 2 + 1)) - (float)gb.w / 8.0f, 0, 0);
    r_cam_load(&cam, &m);
    r_depth(1, 1);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, 0);
    r_mesh_draw_part(&s->mesh, 0, 6, 0, 0);
    r_cam_load(&cam, NULL);
    r_depth(1, 0);
    for (round = 0; round < QN * QN; round += QPOOL) {     /* a round: the pool's queries issued, then read */
        for (i = 0; i < QPOOL; i++) {
            rgl.begin_query(GL_SAMPLES_PASSED_ARB, s->q[i]);
            r_mesh_draw_part(&s->mesh, 6 + (round + i) * 6, 6, 0, 0);
            rgl.end_query(GL_SAMPLES_PASSED_ARB);
        }
        for (i = 0; i < QPOOL; i++) {
            GLuint r = 0;
            rgl.get_query_objectuiv(s->q[i], GL_QUERY_RESULT_ARB, &r);
            samples += r;
            visible += r != 0;
        }
    }
    r_depth(1, 1);
    snprintf(t->note, sizeof t->note, "queries=%d visible=%d samples=%lu", QN * QN, visible, samples);
}

static void occ_done(tctx *t)
{
    occ *s = (occ *)t->p;
    if (s) {
        if (s->q[0] && rgl.delete_queries)
            rgl.delete_queries(QPOOL, s->q);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbocc = { occ_setup, occ_frame, occ_done };

/* ---- GF5SPR: point sprites ---------------------------------------------------------------------------------- */
#define SPR_BIG 1024                    /* 32-pixel sprites, drawn first */
#define SPR_SMALL 4096                  /* 8-pixel ones over them */
#define SPR_TEX 32

typedef struct sprite {
    r_mesh mesh;                        /* the points: positions in pixels, colours; indices unused */
    GLuint tex;
} sprite;

/* A soft round particle, white, its alpha falling off from the middle (integer arithmetic: the same bytes
 * everywhere). */
static void particle(uint8_t *rgba, int n)
{
    int x, y, r2 = (n / 2) * (n / 2);
    for (y = 0; y < n; y++)
        for (x = 0; x < n; x++) {
            int dx = 2 * x + 1 - n, dy = 2 * y + 1 - n, d2 = (dx * dx + dy * dy) / 4, a = 0;
            uint8_t *p = rgba + 4 * (y * n + x);
            if (d2 < r2) {
                a = 255 * (r2 - d2) / r2;
                a = a * a / 255;                /* (softer towards the edge) */
            }
            p[0] = p[1] = p[2] = 255;
            p[3] = (uint8_t)a;
        }
}

static int sprite_setup(tctx *t)
{
    static const float n[3] = { 0, 0, 1 };
    sprite *s = (sprite *)calloc(1, sizeof *s);
    float cx = (float)gb.w / 2.0f, cy = (float)gb.h / 2.0f, rmax = (cx < cy ? cx : cy) - 18.0f, range[2] = { 1, 1 };
    uint8_t img[SPR_TEX * SPR_TEX * 4];
    int i;
    t->p = s;
    if (!s)
        return -1;
    if (!caps_ext("GL_ARB_point_sprite") && !caps_ext("GL_NV_point_sprite"))
        return gb_skip(t, "GL_ARB_point_sprite");
    glGetFloatv(GL_POINT_SIZE_RANGE, range);
    if (range[1] < 32.0f)
        return gb_skip(t, "point_size_32");
    if (rmax < 16.0f)
        return gb_skip(t, "a_larger_screen");
    if (rm_init(&s->mesh, SPR_BIG + SPR_SMALL, SPR_BIG + SPR_SMALL) < 0)
        return -1;
    for (i = 0; i < SPR_BIG + SPR_SMALL; i++) {   /* a disc of points round the middle, a quarter pixel off */
        uint32_t h = hash32((uint32_t)i * 2654435761u + 17u), c = hash32(h);
        float r = rmax * sqrtf((float)(h & 0xFFFF) / 65536.0f), a = (float)(h >> 16) * (float)(2.0 * VM_PI / 65536.0);
        uint32_t rgba = 0xE0u | (uint32_t)(96 + c % 160) << 24 | (uint32_t)(96 + (c >> 8) % 160) << 16 |
                        (uint32_t)(96 + (c >> 16) % 160) << 8;
        put(&s->mesh, floorf(cx + r * cosf(a)) + 0.25f, floorf(cy + r * sinf(a)) + 0.25f, 0.0f, n, rgba, 0, 0);
        s->mesh.idx[s->mesh.ni++] = (uint16_t)i;
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0 || r_mesh_upload(&s->mesh) < 0)
        return -1;
    particle(img, SPR_TEX);
    s->tex = r_tex_make(img, SPR_TEX, SPR_TEX, R_TEX_MIPMAP | R_TEX_CLAMP);
    if (!s->tex)
        return -1;
    t->pixels = (double)SPR_BIG * 32 * 32 + (double)SPR_SMALL * 8 * 8;
    gb.rate_key = "kpoint_s";
    gb.rate_n = SPR_BIG + SPR_SMALL;
    gb.rate_div = 1000.0;
    snprintf(t->note, sizeof t->note, "points=%d px32=%d px8=%d vbo=%d", SPR_BIG + SPR_SMALL, SPR_BIG, SPR_SMALL,
             s->mesh.vbo != 0);
    return 0;
}

static void sprite_frame(tctx *t, int f)
{
    sprite *s = (sprite *)t->p;
    float cx = (float)gb.w / 2.0f, cy = (float)gb.h / 2.0f;
    r_cam cam;
    mat4 m;
    r_clear(0.06f, 0.07f, 0.10f, 0);
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    m4_identity(&m);                            /* the cloud turns about the middle: 1.5 degrees a frame */
    m4_translate(&m, cx, cy, 0);
    m4_rotate_z(&m, 1.5f * (float)(f % 240));
    m4_translate(&m, -cx, -cy, 0);
    r_cam_load(&cam, &m);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_ALPHA);
    r_tex(1, 0);
    r_tex(0, s->tex);
    r_texenv(0, GL_MODULATE);
    r_unit(0);
    glEnable(GL_POINT_SPRITE_ARB);
    glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE);
    glPointSize(32.0f);
    r_mesh_draw_points(&s->mesh, 0, SPR_BIG, 1);
    glPointSize(8.0f);
    r_mesh_draw_points(&s->mesh, SPR_BIG, SPR_SMALL, 1);
    glPointSize(1.0f);
    glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_FALSE);
    glDisable(GL_POINT_SPRITE_ARB);
    r_blend(R_BLEND_OFF);
    r_tex(0, 0);
}

static void sprite_done(tctx *t)
{
    sprite *s = (sprite *)t->p;
    if (s) {
        r_tex_free(&s->tex);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbsprite = { sprite_setup, sprite_frame, sprite_done };
