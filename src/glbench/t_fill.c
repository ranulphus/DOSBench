/* t_fill.c - the fill tests (docs/tests.md): DOSBench's S1 rebuilt (synth.c's fill tests, their meaning kept) and
 * the fill tests of the texture extensions. LAYERS layers covering the screen and 2 pixels past each edge, each a
 * quad at a texel a pixel of its texture, shifted per layer so the layers differ; laid out in pixels and drawn
 * through the full perspective transform (r_cam_pixels), as synth.c does. No depth or cull, so the image is the
 * last layer (the blended ones excepted). Mpixels/s: LAYERS screens a frame over the measured time. The registry's
 * param picks the variant:
 *
 *   GF1FLT  0  flat colour, a colour a layer (S1FLAT)
 *   GF1GOU  1  Gouraud, the corners' colours turned a step a layer (S1GOUR)
 *   GF1PNT  2  a 256x256 checker, point sampled, modulating white (S1TEXP)
 *   GF1FIL  3  the same, bilinear (S1TEXB)
 *   GF1BLD  4  the same, the layers after the first alpha blended at half (S1BLND)
 *   GF1FOG  5  the same, under linear fog at 50% (S1FOG)
 *   GF1MTX  6  two units: the checker, then a 256x256 noise MODULATEd over it (DX6: GL_ARB_multitexture)
 *   GF5RGB  7  a 512x512 mipmapped checker at a texel a pixel, bilinear, RGBA8: GF5S3T's uncompressed twin
 *   GF5S3T  8  the same in DXT1 (GL_EXT_texture_compression_s3tc)
 *   GF5DOT  9  dot3 bump mapping: a normal map DOT3_RGB with the colour (each layer's light direction), then the
 *              checker MODULATEd on unit 1 (GL_ARB_texture_env_dot3, conformance t38's bottom row)
 *   GF5FP  10  GF1MTX's two textures through a fragment program of four instructions (GL_ARB_fragment_program) */
#include "gb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LAYERS 8
#define EYE_D 10.0f

enum { F_FLAT, F_GOURAUD, F_POINT, F_BILINEAR, F_BLEND, F_FOG, F_MTEX, F_RGB, F_DXT1, F_DOT3, F_FPROG };

static const char fp_text[] =
    "!!ARBfp1.0\n"
    "PARAM tint = program.local[0];\n"
    "PARAM bias = program.local[1];\n"
    "TEMP a, b;\n"
    "TEX a, fragment.texcoord[0], texture[0], 2D;\n"
    "TEX b, fragment.texcoord[1], texture[1], 2D;\n"
    "MUL a, a, b;\n"
    "MAD result.color, a, tint, bias;\n"
    "END\n";

typedef struct fill {
    r_mesh mesh;
    GLuint tex[2];              /* unit 0's and unit 1's (0: none) */
    GLuint fp;
    int variant;
} fill;

int gb_layers(r_mesh *m, int n, float tex_px, uint32_t rgba)
{
    float x0 = -2.0f, y0 = -2.0f, x1 = (float)gb.w + 2.0f, y1 = (float)gb.h + 2.0f;
    int i, k;
    if (rm_init(m, n * 4, n * 6) < 0)
        return -1;
    for (i = 0; i < n; i++) {
        const float p[4][3] = { { x0, y0, 0 }, { x1, y0, 0 }, { x1, y1, 0 }, { x0, y1, 0 } };
        float uv[4][2];
        for (k = 0; k < 4; k++) {               /* a texel a pixel, shifted per layer */
            uv[k][0] = p[k][0] / tex_px + (float)i * 0.125f;
            uv[k][1] = p[k][1] / tex_px + (float)i * 0.0625f;
        }
        rm_quad(m, p, uv, rgba);
        for (k = 0; k < 4; k++) {
            r_vtx *v = &m->v[m->nv - 4 + k];
            v->uv1[0] = p[k][0] / 256.0f + 0.5f + (float)i * 0.25f;
            v->uv1[1] = p[k][1] / 256.0f + 0.25f + (float)i * 0.1875f;
        }
    }
    return m->overflow ? -1 : rm_one_span(m);  /* (a few vertices: one span) */
}

static void set_rgba(r_vtx *v, uint32_t c)
{
    v->rgba[0] = (uint8_t)(c >> 24);
    v->rgba[1] = (uint8_t)(c >> 16);
    v->rgba[2] = (uint8_t)(c >> 8);
    v->rgba[3] = (uint8_t)c;
}

/* Each layer's corner colours, as synth.c's fill_setup gives them (GF5DOT's: the light's direction). */
static void colours(fill *s)
{
    static const uint32_t corners[4] = { 0xFF404000u, 0x40FF4000u, 0x4040FF00u, 0xFFFF4000u };
    /* GF5DOT: a light a layer, round the normal map's z at 37 degrees, packed as the normals are */
    static const int8_t dirs[LAYERS][2] = { { 76, 0 }, { 54, 54 }, { 0, 76 }, { -54, 54 },
                                            { -76, 0 }, { -54, -54 }, { 0, -76 }, { 54, -54 } };
    int i, k;
    for (i = 0; i < LAYERS; i++)
        for (k = 0; k < 4; k++) {
            r_vtx *v = &s->mesh.v[i * 4 + k];
            uint32_t flat = (uint32_t)(64 + (i * 53) % 192) << 24 | (uint32_t)(64 + (i * 97) % 192) << 16 | 0xA000u;
            switch (s->variant) {
            case F_FLAT:
                set_rgba(v, flat | 0xFFu);
                break;
            case F_GOURAUD:
                set_rgba(v, corners[(k + i) & 3] | 0xFFu);
                break;
            case F_BLEND:
                set_rgba(v, i > 0 ? 0xFFFFFF80u : 0xFFFFFFFFu);
                break;
            case F_DOT3:
                v->rgba[0] = (uint8_t)(128 + dirs[i][0]);
                v->rgba[1] = (uint8_t)(128 + dirs[i][1]);
                v->rgba[2] = (uint8_t)(128 + 101);         /* (0.8 of 127: the light 37 degrees off the normal) */
                v->rgba[3] = 255;
                break;
            default:
                break;                                    /* white, from gb_layers */
            }
        }
}

static int fill_setup(tctx *t)
{
    fill *s = (fill *)calloc(1, sizeof *s);
    int v = t->def->param, size = v == F_RGB || v == F_DXT1 ? 512 : 256, k;
    uint8_t *img = NULL;
    t->p = s;
    if (!s)
        return -1;
    s->variant = v;
    switch (v) {                                /* the features a variant uses beyond its tier (safeguards) */
    case F_MTEX:
        if (caps.units < 2)
            return gb_skip(t, "GL_ARB_multitexture");
        break;
    case F_DXT1:
        if (!r_tex_dxt1())
            return gb_skip(t, "GL_EXT_texture_compression_s3tc");
        break;
    case F_DOT3:
        if (caps.units < 2 || !caps.dot3 || !caps.combine)
            return gb_skip(t, "GL_ARB_texture_env_dot3");
        break;
    case F_FPROG:
        if (caps.units < 2 || !caps.fp)
            return gb_skip(t, "GL_ARB_fragment_program");
        break;
    default:
        break;
    }
    img = (uint8_t *)malloc((size_t)size * size * 4);
    if (!img || gb_layers(&s->mesh, LAYERS, (float)size, 0xFFFFFFFFu) < 0) {
        free(img);
        return -1;
    }
    colours(s);
    switch (v) {
    case F_FLAT:
    case F_GOURAUD:
        break;
    case F_RGB:
    case F_DXT1:
        ri_checker(img, 512, 512, 16, 0xD8C8A0u, 0x60709Cu, 5);
        s->tex[0] = r_tex_make(img, 512, 512, R_TEX_MIPMAP | (v == F_DXT1 ? R_TEX_DXT1 : 0));
        break;
    case F_DOT3:
        ri_bumps(img, 256, 256, 8);
        s->tex[0] = r_tex_make(img, 256, 256, 0);
        ri_checker(img, 256, 256, 8, 0xE6DC5Au, 0x5A8CC8u, 3);
        s->tex[1] = r_tex_make(img, 256, 256, 0);
        break;
    default:                                    /* GF1FIL's checker, and GF1MTX's and GF5FP's noise over it */
        ri_checker(img, 256, 256, 8, 0xE6DC5Au, 0x5A8CC8u, 3);
        s->tex[0] = r_tex_make(img, 256, 256, v == F_POINT ? R_TEX_POINT : 0);
        if (v == F_MTEX || v == F_FPROG) {
            ri_noise(img, 256, 256, 16, 140, 255, 4);
            s->tex[1] = r_tex_make(img, 256, 256, 0);
        }
        break;
    }
    free(img);
    if ((v >= F_POINT && !s->tex[0]) || ((v == F_MTEX || v == F_FPROG || v == F_DOT3) && !s->tex[1]) ||
        r_mesh_upload(&s->mesh) < 0)
        return -1;
    if (v == F_FPROG && !(s->fp = r_prog_make(GL_FRAGMENT_PROGRAM_ARB, fp_text, "GF5FP"))) {
        char *c;
        snprintf(t->note, sizeof t->note, "why=program:%.48s", r_prog_error);
        for (c = t->note + 4; *c; c++)
            if (*c == ' ' || *c == '=')
                *c = '_';
        return -1;
    }
    t->pixels = (double)LAYERS * gb.w * gb.h;
    t->tris = 2.0 * LAYERS;
    k = snprintf(t->note, sizeof t->note, "layers=%d vbo=%d", LAYERS, s->mesh.vbo != 0);
    if (v == F_RGB || v == F_DXT1)
        snprintf(t->note + k, sizeof t->note - (size_t)k, " tex=512 dxt1=%d", v == F_DXT1);
    return 0;
}

static void fill_frame(tctx *t, int f)
{
    static const float fog_rgb[4] = { 0x80 / 255.0f, 0x90 / 255.0f, 0xA0 / 255.0f, 1.0f };
    static const float tint[4] = { 1.0f, 0.94f, 0.88f, 1.0f }, bias[4] = { 0.04f, 0.05f, 0.08f, 0.0f };
    fill *s = (fill *)t->p;
    int uvs = s->tex[1] ? 2 : s->tex[0] ? 1 : 0;
    r_cam cam;
    (void)f;                                    /* every frame the same */
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    r_cam_load(&cam, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(0, s->tex[0]);
    r_texenv(0, GL_MODULATE);
    r_tex(1, s->tex[1]);
    if (s->tex[1])
        r_texenv(1, GL_MODULATE);
    switch (s->variant) {
    case F_BLEND:                               /* the first layer opaque, so the frame does not depend on the last */
        r_mesh_draw_part(&s->mesh, 0, 6, uvs, 0);
        r_blend(R_BLEND_ALPHA);
        r_mesh_draw_part(&s->mesh, 6, (LAYERS - 1) * 6, uvs, 0);
        r_blend(R_BLEND_OFF);
        break;
    case F_FOG:                                 /* every pixel EYE_D away: half fog */
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogf(GL_FOG_START, 0.0f);
        glFogf(GL_FOG_END, 2.0f * EYE_D);
        glFogfv(GL_FOG_COLOR, fog_rgb);
        glEnable(GL_FOG);
        r_mesh_draw(&s->mesh, uvs, 0);
        glDisable(GL_FOG);
        break;
    case F_DOT3:
        r_texenv(0, GL_COMBINE_ARB);
        r_unit(0);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB_ARB, GL_DOT3_RGB_ARB);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB_ARB, GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB_ARB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB_ARB, GL_PRIMARY_COLOR_ARB);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB_ARB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA_ARB, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA_ARB, GL_PRIMARY_COLOR_ARB);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA_ARB, GL_SRC_ALPHA);
        r_mesh_draw(&s->mesh, uvs, 0);
        r_texenv(0, GL_MODULATE);
        break;
    case F_FPROG:
        glEnable(GL_FRAGMENT_PROGRAM_ARB);
        rgl.bind_program(GL_FRAGMENT_PROGRAM_ARB, s->fp);
        rgl.program_local_4fv(GL_FRAGMENT_PROGRAM_ARB, 0, tint);
        rgl.program_local_4fv(GL_FRAGMENT_PROGRAM_ARB, 1, bias);
        r_mesh_draw(&s->mesh, uvs, 0);
        glDisable(GL_FRAGMENT_PROGRAM_ARB);
        break;
    default:
        r_mesh_draw(&s->mesh, uvs, 0);
        break;
    }
    r_tex(1, 0);
}

static void fill_done(tctx *t)
{
    fill *s = (fill *)t->p;
    if (s) {
        r_prog_free(&s->fp);
        r_tex_free(&s->tex[0]);
        r_tex_free(&s->tex[1]);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbfill = { fill_setup, fill_frame, fill_done };
