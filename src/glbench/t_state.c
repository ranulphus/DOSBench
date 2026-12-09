/* t_state.c - the state-change tests (docs/tests.md): DOSBench's S4 rebuilt (synth.c's state tests, their meaning
 * kept). 8192 textured 16-pixel triangles (white, a 64x64 checker modulating them, bilinear), three vertices of
 * their own each, laid out in pixels over the screen (and again over the first ones when the screen has room for
 * fewer), drawn from client arrays in chunks of k triangles, a draw call a chunk. The registry's param is
 * k + 1000 x what changes before each chunk: 0 nothing (GF4D1, GF4D16), 1 the texture, between two (GF4T1,
 * GF4T16), 2 the blend, alpha blending off and on (GF4B1, GF4B16). Ktris/s. The cost of a change is the frame time
 * over the draw-only test's with the same k (its derive baseline), over the changes: the runner writes it as
 * us_change when the baseline ran first in the same mode, and tools/report.py derives it from any two records. */
#include "gb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EYE_D 10.0f
#define TRIS 8192

typedef struct state {
    r_mesh mesh;
    GLuint tex[2];
    int k, what;
} state;

static int state_setup(tctx *t)
{
    state *s = (state *)calloc(1, sizeof *s);
    float leg = sqrtf(32.0f), cell = leg + 1.0f;
    int cols = (int)((gb.w - 20) / cell), rows = (int)((gb.h - 20) / cell), i;
    uint8_t *img;
    t->p = s;
    if (!s)
        return -1;
    s->k = t->def->param % 1000;
    s->what = t->def->param / 1000;
    if (s->k < 1 || cols < 1 || rows < 1)
        return gb_skip(t, "a_larger_screen");
    if (rm_init(&s->mesh, TRIS * 3, TRIS * 3) < 0)
        return -1;
    for (i = 0; i < TRIS; i++) {
        int c = i % (cols * rows), k;
        float x0 = 10 + (float)(c % cols) * cell, y0 = 10 + (float)(c / cols) * cell;
        const float p[3][2] = { { x0, y0 }, { x0, y0 + leg }, { x0 + leg, y0 } };
        for (k = 0; k < 3; k++) {
            r_vtx v;
            memset(&v, 0, sizeof v);
            v.pos[0] = p[k][0];
            v.pos[1] = p[k][1];
            v.nrm[2] = 1.0f;
            v.rgba[0] = v.rgba[1] = v.rgba[2] = v.rgba[3] = 255;
            v.uv0[0] = v.uv1[0] = p[k][0] / 64.0f;
            v.uv0[1] = v.uv1[1] = p[k][1] / 64.0f;
            rm_vertex(&s->mesh, &v);
        }
        rm_tri(&s->mesh, i * 3, i * 3 + 1, i * 3 + 2);
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0)
        return -1;
    img = (uint8_t *)malloc(64 * 64 * 4);
    if (!img)
        return -1;
    ri_checker(img, 64, 64, 8, 0xE6DC5Au, 0x5A8CC8u, 11);
    s->tex[0] = r_tex_make(img, 64, 64, 0);
    ri_checker(img, 64, 64, 4, 0xC87850u, 0x50A078u, 12);
    s->tex[1] = r_tex_make(img, 64, 64, 0);
    free(img);
    if (!s->tex[0] || !s->tex[1])
        return -1;
    t->tris = TRIS;
    t->pixels = 16.0 * TRIS;
    snprintf(t->note, sizeof t->note, "changes=%d draws=%d k=%d", s->what ? TRIS / s->k : 0, TRIS / s->k, s->k);
    return 0;
}

static void state_frame(tctx *t, int f)
{
    state *s = (state *)t->p;
    int c, n = TRIS / s->k;
    r_cam cam;
    (void)f;                                    /* every frame the same */
    r_clear(0x20 / 255.0f, 0x10 / 255.0f, 0x10 / 255.0f, 0);
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    r_cam_load(&cam, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, s->tex[0]);
    r_texenv(0, GL_MODULATE);
    for (c = 0; c < n; c++) {
        if (s->what == 1)
            r_tex(0, s->tex[c & 1]);
        else if (s->what == 2)
            r_blend(c & 1 ? R_BLEND_ALPHA : R_BLEND_OFF);
        r_mesh_draw_part(&s->mesh, c * s->k * 3, s->k * 3, 1, 0);
    }
    r_blend(R_BLEND_OFF);
    r_tex(0, 0);
}

static void state_done(tctx *t)
{
    state *s = (state *)t->p;
    if (s) {
        r_tex_free(&s->tex[0]);
        r_tex_free(&s->tex[1]);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbstate = { state_setup, state_frame, state_done };
