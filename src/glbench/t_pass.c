/* t_pass.c - the render-pass tests (docs/tests.md): drawing into framebuffer objects.
 *
 *   GF5RTT  (dx9, GL_EXT_framebuffer_object)  render to texture: 4 passes a frame into two 256x256 targets (a
 *           colour texture and a depth renderbuffer each, r_rt_make) in turn, each cleared and then covered by a
 *           turned quad: the first a checker tiled 4 times, turned with the frame; the others the last target's
 *           texture turned 4 degrees back and forth; then the last target stretched over the screen. Mpixels/s:
 *           the targets' pixels and the screen's
 *   GF5SHD  (dx9, GL_ARB_depth_texture and GL_ARB_shadow)  a shadow map as conformance t54 makes one: a 512x512
 *           depth texture as a framebuffer's only attachment drawn from the sun (orthographic, polygon offset),
 *           then the scene from the camera in its colours, then again with GL_EQUAL and no depth writes, the map
 *           compared through eye-linear texture coordinates (the texture matrix a bias times the sun's projection
 *           and view times the camera's view inverted), GL_BLEND with white over grey 0.6, multiplied onto the
 *           frame: 0.6 in shadow, 1 lit. The scene: a 40x40 ground (16x16 cells) and three tori spinning above
 *           it; the ground covers the screen. Mpixels/s: the map's pixels and the screen's twice (the ground's;
 *           the tori over it not counted) */
#include "gb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A quad over the whole view (normalised device coordinates), its texture coordinates 0 to tiles. */
static void quad_ndc(r_mesh *m, float tiles)
{
    static const float p[4][3] = { { -1, -1, 0 }, { 1, -1, 0 }, { 1, 1, 0 }, { -1, 1, 0 } };
    const float uv[4][2] = { { 0, 0 }, { tiles, 0 }, { tiles, tiles }, { 0, tiles } };
    rm_quad(m, p, uv, 0xFFFFFFFFu);
}

static void identity_cam(r_cam *c)
{
    m4_identity(&c->proj);
    m4_identity(&c->view);
}

/* ---- GF5RTT: render to texture ---------------------------------------------------------------------------- */
#define RTT_SIZE 256
#define RTT_PASSES 4

typedef struct rtt {
    r_rt rt[2];
    r_mesh quad;
    GLuint base;
} rtt;

static int rtt_setup(tctx *t)
{
    rtt *s = (rtt *)calloc(1, sizeof *s);
    uint8_t *img;
    t->p = s;
    if (!s)
        return -1;
    if (!caps.fbo)
        return gb_skip(t, "GL_EXT_framebuffer_object");
    if (rm_init(&s->quad, 8, 12) < 0)
        return -1;
    quad_ndc(&s->quad, 1.0f);                   /* indices 0-5: a target's texture; 6-11: the checker tiled */
    quad_ndc(&s->quad, 4.0f);
    if (rm_one_span(&s->quad) < 0 || r_mesh_upload(&s->quad) < 0)
        return -1;
    img = (uint8_t *)malloc(256 * 256 * 4);
    if (!img)
        return -1;
    ri_checker(img, 256, 256, 8, 0xE8D8B0u, 0x506890u, 13);
    s->base = r_tex_make(img, 256, 256, 0);
    free(img);
    if (!s->base)
        return -1;
    if (r_rt_make(&s->rt[0], RTT_SIZE, RTT_SIZE) < 0 || r_rt_make(&s->rt[1], RTT_SIZE, RTT_SIZE) < 0) {
        snprintf(t->note, sizeof t->note, "why=render_target_incomplete");
        return -1;
    }
    t->pixels = (double)RTT_PASSES * RTT_SIZE * RTT_SIZE + (double)gb.w * gb.h;
    t->tris = 2.0 * (RTT_PASSES + 1);           /* (each pass covers its target: cos 4 + sin 4 < 1.08) */
    snprintf(t->note, sizeof t->note, "passes=%d rt=%dx%d", RTT_PASSES, RTT_SIZE, RTT_SIZE);
    return 0;
}

static void rtt_frame(tctx *t, int f)
{
    rtt *s = (rtt *)t->p;
    r_cam flat;
    mat4 m;
    int p;
    identity_cam(&flat);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    for (p = 0; p < RTT_PASSES; p++) {
        r_rt_bind(&s->rt[p & 1]);
        r_clear(0.1f, 0.1f, 0.15f, 1);
        r_depth(0, 0);
        m4_identity(&m);                        /* turned, and grown to cover the target whatever the turn */
        if (p == 0) {
            m4_rotate_z(&m, (float)(f * 3 % 360));
            m4_scale(&m, 1.42f, 1.42f, 1.0f);
        } else {
            m4_rotate_z(&m, p & 1 ? 4.0f : -4.0f);
            m4_scale(&m, 1.08f, 1.08f, 1.0f);
        }
        r_cam_load(&flat, &m);
        r_tex(0, p ? s->rt[(p - 1) & 1].tex : s->base);
        r_texenv(0, GL_REPLACE);
        r_mesh_draw_part(&s->quad, p ? 0 : 6, 6, 1, 0);
    }
    r_rt_bind(NULL);
    r_cam_load(&flat, NULL);
    r_tex(0, s->rt[(RTT_PASSES - 1) & 1].tex);
    r_mesh_draw_part(&s->quad, 0, 6, 1, 0);
    r_texenv(0, GL_MODULATE);
    r_tex(0, 0);
}

static void rtt_done(tctx *t)
{
    rtt *s = (rtt *)t->p;
    if (s) {
        r_rt_free(&s->rt[0]);
        r_rt_free(&s->rt[1]);
        r_tex_free(&s->base);
        r_mesh_release(&s->quad);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbrtt = { rtt_setup, rtt_frame, rtt_done };

/* ---- GF5SHD: a shadow map --------------------------------------------------------------------------------- */
#define MAP 512
#define GROUND 20.0f                    /* the ground: -GROUND to GROUND in x and z */
#define GROUND_G 16
#define TORI 3

typedef struct shadow {
    r_rt map;
    r_mesh ground, torus;
} shadow;

static void ortho(mat4 *m, float l, float r, float b, float t, float n, float f)
{
    m4_identity(m);
    m->m[0] = 2.0f / (r - l);
    m->m[5] = 2.0f / (t - b);
    m->m[10] = -2.0f / (f - n);
    m->m[12] = -(r + l) / (r - l);
    m->m[13] = -(t + b) / (t - b);
    m->m[14] = -(f + n) / (f - n);
}

static int shadow_setup(tctx *t)
{
    shadow *s = (shadow *)calloc(1, sizeof *s);
    int x, z;
    t->p = s;
    if (!s)
        return -1;
    if (!caps.fbo || !caps.depth_tex || !caps.shadow)
        return gb_skip(t, !caps.fbo ? "GL_EXT_framebuffer_object" : !caps.depth_tex ? "GL_ARB_depth_texture"
                                                                                    : "GL_ARB_shadow");
    if (rm_init(&s->ground, (GROUND_G + 1) * (GROUND_G + 1), GROUND_G * GROUND_G * 6) < 0 ||
        rm_init(&s->torus, 33 * 17, 32 * 16 * 6) < 0)
        return -1;
    for (z = 0; z <= GROUND_G; z++)
        for (x = 0; x <= GROUND_G; x++) {
            r_vtx v;
            int on = (x + z) & 1;
            memset(&v, 0, sizeof v);
            v.pos[0] = -GROUND + 2.0f * GROUND * (float)x / GROUND_G;
            v.pos[2] = -GROUND + 2.0f * GROUND * (float)z / GROUND_G;
            v.nrm[1] = 1.0f;
            v.rgba[0] = (uint8_t)(on ? 96 : 84);
            v.rgba[1] = (uint8_t)(on ? 176 : 160);
            v.rgba[2] = (uint8_t)(on ? 90 : 80);
            v.rgba[3] = 255;
            rm_vertex(&s->ground, &v);
        }
    for (z = 0; z < GROUND_G; z++)
        for (x = 0; x < GROUND_G; x++) {
            int a = z * (GROUND_G + 1) + x, b = a + GROUND_G + 1;
            rm_tri(&s->ground, a, b, a + 1);
            rm_tri(&s->ground, a + 1, b, b + 1);
        }
    rm_torus(&s->torus, 1.0f, 0.42f, 32, 16);
    if (s->ground.overflow || s->torus.overflow || rm_one_span(&s->ground) < 0 || rm_windows(&s->torus) < 0 ||
        r_mesh_upload(&s->ground) < 0 || r_mesh_upload(&s->torus) < 0)
        return -1;
    if (r_rt_make_depth(&s->map, MAP, MAP) < 0) {
        snprintf(t->note, sizeof t->note, "why=depth_target_incomplete");
        return -1;
    }
    r_tex(0, s->map.tex);                       /* the compare: lit where the fragment is no farther than the map */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE_ARB, GL_COMPARE_R_TO_TEXTURE_ARB);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC_ARB, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE_ARB, GL_LUMINANCE);
    r_tex(0, 0);
    t->pixels = (double)MAP * MAP + 2.0 * gb.w * gb.h;
    t->tris = 3.0 * (s->ground.ni / 3 + TORI * (s->torus.ni / 3));
    snprintf(t->note, sizeof t->note, "map=%d passes=3 vbo=%d", MAP, s->ground.vbo != 0);
    return 0;
}

static void torus_model(mat4 *m, int k, int f)
{
    static const float at[TORI][3] = { { -5.0f, 2.2f, -3.0f }, { 0.5f, 2.8f, 1.0f }, { 5.5f, 2.0f, -4.0f } };
    m4_identity(m);
    m4_translate(m, at[k][0], at[k][1], at[k][2]);
    m4_rotate_y(m, 1.5f * (float)f + 40.0f * (float)k);
    m4_rotate_x(m, 60.0f + 30.0f * (float)k + 0.7f * (float)f);
    m4_scale(m, 1.6f, 1.6f, 1.6f);
}

/* The ground and the tori under a camera, with their colours (col) or the current one. */
static void scene(const shadow *s, const r_cam *c, int f, int col)
{
    mat4 m;
    int k;
    r_cam_load(c, NULL);
    r_mesh_draw_col(&s->ground, 0, 0, col);
    for (k = 0; k < TORI; k++) {
        torus_model(&m, k, f);
        r_cam_load(c, &m);
        r_mesh_draw_col(&s->torus, 0, 0, col);
    }
}

static void shadow_frame(tctx *t, int f)
{
    static const float sun_eye[3] = { 12, 24, 9 }, cam_eye[3] = { 0, 10, 6 }, cam_at[3] = { 0, 0, -2 };
    static const float origin[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 }, white[4] = { 1, 1, 1, 1 };
    static const float sp[4] = { 1, 0, 0, 0 }, tp[4] = { 0, 1, 0, 0 }, rp[4] = { 0, 0, 1, 0 }, qp[4] = { 0, 0, 0, 1 };
    shadow *s = (shadow *)t->p;
    r_cam sun, cam;
    mat4 tm, inv;
    /* the sun's pass: depth only */
    ortho(&sun.proj, -30, 30, -30, 30, 1, 60);
    r_cam_look(&sun, sun_eye, origin, up);
    r_rt_bind(&s->map);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, 0);
    r_depth(1, 1);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    scene(s, &sun, f, 0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    /* the camera's pass, coloured */
    r_rt_bind(NULL);
    r_clear(0.55f, 0.65f, 0.8f, 1);
    r_cam_persp(&cam, 50.0f, (float)gb.w / (float)gb.h, 0.5f, 80.0f);
    r_cam_look(&cam, cam_eye, cam_at, up);
    scene(s, &cam, f, 1);
    /* the shadow's pass: eye-linear coordinates (planes under the identity) into the sun's view of the map */
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTexGenfv(GL_S, GL_EYE_PLANE, sp);
    glTexGenfv(GL_T, GL_EYE_PLANE, tp);
    glTexGenfv(GL_R, GL_EYE_PLANE, rp);
    glTexGenfv(GL_Q, GL_EYE_PLANE, qp);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    glTexGeni(GL_Q, GL_TEXTURE_GEN_MODE, GL_EYE_LINEAR);
    r_tex(0, s->map.tex);
    r_texenv(0, GL_BLEND);
    r_unit(0);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, white);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_GEN_R);
    glEnable(GL_TEXTURE_GEN_Q);
    m4_identity(&tm);
    m4_translate(&tm, 0.5f, 0.5f, 0.5f);
    m4_scale(&tm, 0.5f, 0.5f, 0.5f);
    m4_mul(&tm, &tm, &sun.proj);
    m4_mul(&tm, &tm, &sun.view);
    m4_rigid_inverse(&inv, &cam.view);
    m4_mul(&tm, &tm, &inv);
    glMatrixMode(GL_TEXTURE);
    glLoadMatrixf(tm.m);
    glMatrixMode(GL_MODELVIEW);
    glDepthFunc(GL_EQUAL);
    r_depth(1, 0);
    r_blend(R_BLEND_MUL);
    glColor4f(0.6f, 0.6f, 0.6f, 1.0f);
    scene(s, &cam, f, 0);
    glColor4f(1, 1, 1, 1);
    r_blend(R_BLEND_OFF);
    r_depth(1, 1);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glDisable(GL_TEXTURE_GEN_Q);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    r_texenv(0, GL_MODULATE);
    r_tex(0, 0);
}

static void shadow_done(tctx *t)
{
    shadow *s = (shadow *)t->p;
    if (s) {
        r_rt_free(&s->map);
        r_mesh_release(&s->ground);
        r_mesh_release(&s->torus);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbshadow = { shadow_setup, shadow_frame, shadow_done };
