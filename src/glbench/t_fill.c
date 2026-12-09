/* t_fill.c - GF1FIL, textured fill (docs/tests.md), rebuilt from DOSBench's S1 fill tests (synth.c): 8 layers
 * covering the screen and a little past it, each a quad of a 256x256 texture sampled bilinear at about one
 * texel a pixel (no mipmaps: none would be chosen), offset per layer so the layers differ. Laid out in pixels
 * and drawn through the full perspective transform (r_cam_pixels), as synth.c does. No depth, blend or cull,
 * so the image is the last layer. Reports Mpixels/s: 8 screens a frame over the measured time. */
#include "gb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LAYERS 8
#define EYE_D 10.0f

typedef struct fill {
    r_mesh mesh;
    GLuint tex;
} fill;

static int fill_setup(tctx *t)
{
    fill *s = (fill *)calloc(1, sizeof *s);
    uint8_t *img = (uint8_t *)malloc(256 * 256 * 4);
    float x0 = -2.0f, y0 = -2.0f, x1 = (float)gb.w + 2.0f, y1 = (float)gb.h + 2.0f;
    int i, k;
    t->p = s;
    if (!s || !img || rm_init(&s->mesh, LAYERS * 4, LAYERS * 6) < 0) {
        free(img);
        return -1;
    }
    for (i = 0; i < LAYERS; i++) {
        const float p[4][3] = { { x0, y0, 0 }, { x1, y0, 0 }, { x1, y1, 0 }, { x0, y1, 0 } };
        float uv[4][2];
        for (k = 0; k < 4; k++) {                 /* 256 pixels a repeat, shifted per layer */
            uv[k][0] = p[k][0] / 256.0f + (float)i * 0.125f;
            uv[k][1] = p[k][1] / 256.0f + (float)i * 0.0625f;
        }
        rm_quad(&s->mesh, p, uv, 0xFFFFFFFFu);
    }
    ri_checker(img, 256, 256, 8, 0xE6DC5Au, 0x5A8CC8u, 3);
    s->tex = r_tex_make(img, 256, 256, 0);
    free(img);
    if (!s->tex || rm_one_span(&s->mesh) < 0 || r_mesh_upload(&s->mesh) < 0)   /* (32 vertices: one span) */
        return -1;
    t->pixels = (double)LAYERS * gb.w * gb.h;
    t->tris = 2.0 * LAYERS;
    snprintf(t->note, sizeof t->note, "layers=%d vbo=%d", LAYERS, s->mesh.vbo != 0);
    return 0;
}

static void fill_frame(tctx *t, int f)
{
    fill *s = (fill *)t->p;
    r_cam cam;
    (void)f;                                      /* every frame the same */
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    r_cam_load(&cam, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(0, s->tex);
    r_texenv(0, GL_MODULATE);
    r_tex(1, 0);
    r_mesh_draw(&s->mesh, 1, 0);
}

static void fill_done(tctx *t)
{
    fill *s = (fill *)t->p;
    if (s) {
        r_tex_free(&s->tex);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbfill = { fill_setup, fill_frame, fill_done };
