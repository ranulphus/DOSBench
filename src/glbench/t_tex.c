/* t_tex.c - the texture tests (docs/tests.md): DOSBench's S3 rebuilt (synth.c's tex and sub tests, their meaning
 * kept). 64x64 quads in rows of 8 from the top left (76 pixels apart), laid out in pixels and drawn through the
 * full perspective transform (r_cam_pixels), a draw a quad from client arrays as synth.c's; textures REPLACE the
 * colour; no depth, blend or cull. Mtexels/s.
 *
 *   gbtex, param 0 (GF3UPL)  a 256x256 texture (no mipmaps, bilinear) replaced whole 4 times a frame
 *                            (glTexSubImage2D of level 0, as BENCHGL's S3UPL), each time drawn on its quad at 4:1;
 *                            the texels uploaded
 *   gbtex, param N (GF3W8, GF3W24)  a working set of N 256x256 mipmapped textures, one quad each: the set's texels
 *                            drawn a frame (a card that holds the set draws both at the same rate a texture; one
 *                            that has to fetch them again falls behind: tex_kb_frame counts what was sent)
 *   gbsub, param 0 (GF3SUB)  GLQuake's lightmaps: a 128x128 page (point sampled, clamped) shown whole on 16 quads,
 *                            its 16 32x32 blocks replaced first each frame, then the quads drawn; the texels
 *                            uploaded
 *   gbsub, param 1 (GF3SBI)  the same, each block replaced just before its quad is drawn (Quake 2 refilling its
 *                            dynamic lightmap) */
#include "gb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EYE_D 10.0f
#define UPLOADS 4
#define MAX_SET 32
#define BLOCKS 16

typedef struct tex {
    r_mesh mesh;
    GLuint tex[MAX_SET];
    int n, quads, mode;
    uint8_t *img[2];            /* the two looks a texture or block alternates between */
} tex;

/* q quads of 64x64 pixels in synth.c's layout, texture coordinates the position over 64 (a repeat a quad, as
 * synth.c's), or with whole 0 to 1 across each. */
static int quads(r_mesh *m, int q, int whole)
{
    int i, k;
    if (rm_init(m, q * 4, q * 6) < 0)
        return -1;
    for (i = 0; i < q; i++) {
        float x = 16.0f + (float)(i % 8) * 76.0f, y = 16.0f + (float)(i / 8) * 76.0f;
        const float p[4][3] = { { x, y, 0 }, { x + 64, y, 0 }, { x + 64, y + 64, 0 }, { x, y + 64, 0 } };
        float uv[4][2];
        for (k = 0; k < 4; k++) {
            uv[k][0] = whole ? (float)(k == 1 || k == 2) : p[k][0] / 64.0f;
            uv[k][1] = whole ? (float)(k >= 2) : p[k][1] / 64.0f;
        }
        rm_quad(m, p, uv, 0xFFFFFFFFu);
    }
    return m->overflow ? -1 : rm_one_span(m);
}

static void begin(void)
{
    r_cam cam;
    r_clear(0x10 / 255.0f, 0x20 / 255.0f, 0x30 / 255.0f, 0);
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    r_cam_load(&cam, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
}

static void tex_free_all(tctx *t)
{
    tex *s = (tex *)t->p;
    int i;
    if (s) {
        for (i = 0; i < MAX_SET; i++)
            r_tex_free(&s->tex[i]);
        free(s->img[0]);
        free(s->img[1]);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

/* ---- Uploads and working sets ----------------------------------------------------------------------------- */
static int tex_setup(tctx *t)
{
    tex *s = (tex *)calloc(1, sizeof *s);
    int n = t->def->param, i;
    t->p = s;
    if (!s || n > MAX_SET)
        return -1;
    s->n = n;
    s->quads = n ? n : UPLOADS;
    s->img[0] = (uint8_t *)malloc(256 * 256 * 4);
    s->img[1] = (uint8_t *)malloc(256 * 256 * 4);
    if (!s->img[0] || !s->img[1] || quads(&s->mesh, s->quads, 0) < 0)
        return -1;
    if (!n) {
        ri_checker(s->img[0], 256, 256, 8, 0xE6DC5Au, 0x5A8CC8u, 7);
        ri_checker(s->img[1], 256, 256, 8, 0x5AC8A0u, 0xC85A78u, 8);
        s->tex[0] = r_tex_make(s->img[0], 256, 256, 0);
        if (!s->tex[0])
            return -1;
        t->texels = (double)UPLOADS * 256 * 256;
        snprintf(t->note, sizeof t->note, "uploads=%d size=256", UPLOADS);
    } else {
        for (i = 0; i < n; i++) {
            uint32_t a = (uint32_t)(60 + i * 71 % 150) << 16 | (uint32_t)(60 + i * 37 % 150) << 8 |
                         (uint32_t)(60 + i * 113 % 150);
            ri_checker(s->img[0], 256, 256, 8, a, 0xE6DC5Au, 20 + i);
            if (!(s->tex[i] = r_tex_make(s->img[0], 256, 256, R_TEX_MIPMAP)))
                return -1;
        }
        t->texels = (double)n * 256 * 256;
        snprintf(t->note, sizeof t->note, "textures=%d size=256", n);
    }
    t->tris = 2.0 * s->quads;
    t->pixels = 64.0 * 64 * s->quads;
    return 0;
}

static void tex_frame(tctx *t, int f)
{
    tex *s = (tex *)t->p;
    int i;
    begin();
    for (i = 0; i < s->quads; i++) {
        if (!s->n)
            r_tex_sub(s->tex[0], 0, 0, 256, 256, s->img[(f + i) & 1]);
        r_tex(0, s->tex[s->n ? i : 0]);
        r_texenv(0, GL_REPLACE);
        r_mesh_draw_part(&s->mesh, i * 6, 6, 1, 0);
    }
    r_tex(0, 0);
}

const test_impl impl_gbtex = { tex_setup, tex_frame, tex_free_all };

/* ---- Sub-image updates ------------------------------------------------------------------------------------ */
static int sub_setup(tctx *t)
{
    tex *s = (tex *)calloc(1, sizeof *s);
    int i, k;
    t->p = s;
    if (!s)
        return -1;
    s->mode = t->def->param;
    s->quads = BLOCKS;
    s->img[0] = (uint8_t *)malloc(128 * 128 * 4);
    s->img[1] = (uint8_t *)malloc(32 * 32 * 4 * BLOCKS * 2);       /* the blocks: 16, in two looks */
    if (!s->img[0] || !s->img[1] || quads(&s->mesh, BLOCKS, 1) < 0)
        return -1;
    ri_checker(s->img[0], 128, 128, 8, 0xC8C8C8u, 0x787878u, 30);
    s->tex[0] = r_tex_make(s->img[0], 128, 128, R_TEX_CLAMP | R_TEX_POINT);
    if (!s->tex[0])
        return -1;
    for (i = 0; i < BLOCKS; i++)
        for (k = 0; k < 2; k++)
            ri_noise(s->img[1] + (size_t)(k * BLOCKS + i) * 32 * 32 * 4, 32, 32, 4, 96, 255, 40 + i * 2 + k);
    t->tris = 2.0 * BLOCKS;
    t->pixels = 64.0 * 64 * BLOCKS;
    t->texels = 32.0 * 32 * BLOCKS;
    snprintf(t->note, sizeof t->note, "blocks=%d size=32 page=128 interleaved=%d", BLOCKS, s->mode);
    return 0;
}

static void sub_frame(tctx *t, int f)
{
    tex *s = (tex *)t->p;
    int i;
    begin();
    for (i = 0; i < BLOCKS; i++) {
        const uint8_t *px = s->img[1] + (size_t)(((f + i) & 1) * BLOCKS + i) * 32 * 32 * 4;
        r_tex_sub(s->tex[0], (i % 4) * 32, (i / 4) * 32, 32, 32, px);
        if (s->mode == 1) {
            r_texenv(0, GL_REPLACE);
            r_mesh_draw_part(&s->mesh, i * 6, 6, 1, 0);
        }
    }
    if (s->mode == 0) {
        r_tex(0, s->tex[0]);
        r_texenv(0, GL_REPLACE);
        for (i = 0; i < BLOCKS; i++)
            r_mesh_draw_part(&s->mesh, i * 6, 6, 1, 0);
    }
    r_tex(0, 0);
}

const test_impl impl_gbsub = { sub_setup, sub_frame, tex_free_all };
