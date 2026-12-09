/* t_smoke.c - the smoke tests (docs/tests.md): one lit, textured, spinning torus, 300 frames, to prove the
 * whole pipeline (registry, renderer, timing, records) on every tier.
 *
 *   GB0SMK (base)  fixed function: GL lighting from one directional light over the vertex colours, the
 *                  checker on unit 0 and, where the card has two units, a detail noise on unit 1 with its
 *                  own UV set; vertex buffers where offered, else client arrays
 *   GB0SM9 (dx9)   the same torus through an ARB vertex program (transform, the same light) and an ARB
 *                  fragment program (both textures, the colour) into a 256x256 render target, then that
 *                  target on a screen-filling quad */
#include "gb.h"
#include "dgk/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEG 48                          /* the torus: segments round the ring, and round the tube */
#define RING 24
#define FRAMES 300
#define RT_SIZE 256

static const float light_dir[4] = { 0.45f, 0.80f, 0.40f, 0.0f };     /* towards the light, in the world */

int gb_torus_make(gb_torus *t)
{
    uint8_t *img = (uint8_t *)malloc(256 * 256 * 4);
    memset(t, 0, sizeof *t);
    if (!img || rm_init(&t->mesh, (SEG + 1) * (RING + 1), SEG * RING * 6) < 0) {
        free(img);
        return -1;
    }
    rm_torus(&t->mesh, 1.0f, 0.42f, SEG, RING);
    if (t->mesh.overflow || rm_windows(&t->mesh) < 0 || r_mesh_upload(&t->mesh) < 0) {
        free(img);
        rm_free(&t->mesh);
        return -1;
    }
    ri_checker(img, 256, 256, 8, 0xE8D8B0u, 0x8090A8u, 1);
    t->base = r_tex_make(img, 256, 256, R_TEX_MIPMAP);
    ri_noise(img, 64, 64, 8, 150, 255, 2);
    t->detail = r_tex_make(img, 64, 64, R_TEX_MIPMAP | R_TEX_DXT1);
    free(img);
    return t->base && t->detail ? 0 : -1;
}

void gb_torus_free(gb_torus *t)
{
    r_tex_free(&t->base);
    r_tex_free(&t->detail);
    r_mesh_release(&t->mesh);
}

void gb_torus_model(mat4 *m, int f)
{
    m4_identity(m);
    m4_rotate_y(m, 1.2f * (float)f);
    m4_rotate_x(m, 25.0f + 0.5f * (float)f);
}

static void torus_camera(r_cam *cam, float aspect)
{
    static const float eye[3] = { 0.0f, 0.9f, 3.2f }, at[3] = { 0, 0, 0 }, up[3] = { 0, 1, 0 };
    r_cam_persp(cam, 50.0f, aspect, 0.5f, 20.0f);
    r_cam_look(cam, eye, at, up);
}

/* ---- GB0SMK: fixed function ----------------------------------------------------------------------------- */
typedef struct smoke {
    gb_torus torus;
    int units;
} smoke;

static int smoke_setup(tctx *t)
{
    smoke *s = (smoke *)calloc(1, sizeof *s);
    t->p = s;
    if (!s || gb_torus_make(&s->torus) < 0)
        return -1;
    s->units = caps.units >= 2 ? 2 : 1;
    t->tris = s->torus.mesh.ni / 3;
    t->frames = FRAMES;
    t->capture_frame = FRAMES / 2;
    snprintf(t->note, sizeof t->note, "units=%d vbo=%d dxt1=%d draws=%d", s->units, s->torus.mesh.vbo != 0,
             r_tex_dxt1(), r_mesh_draws(&s->torus.mesh));
    return 0;
}

static void smoke_frame(tctx *t, int f)
{
    static const float amb[4] = { 0.30f, 0.30f, 0.34f, 1 }, dif[4] = { 0.85f, 0.85f, 0.80f, 1 };
    smoke *s = (smoke *)t->p;
    r_cam cam;
    mat4 m;
    r_clear(0.12f, 0.14f, 0.20f, 1);
    torus_camera(&cam, (float)gb.w / (float)gb.h);
    r_cam_load(&cam, NULL);                      /* the light's direction is in the world */
    glLightfv(GL_LIGHT0, GL_POSITION, light_dir);
    glLightfv(GL_LIGHT0, GL_AMBIENT, amb);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHTING);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    gb_torus_model(&m, f);
    r_cam_load(&cam, &m);
    r_depth(1, 1);
    r_cull(1);
    r_blend(R_BLEND_OFF);
    r_tex(0, s->torus.base);
    r_texenv(0, GL_MODULATE);
    if (s->units > 1) {
        r_tex(1, s->torus.detail);
        r_texenv(1, GL_MODULATE);
    }
    r_mesh_draw(&s->torus.mesh, s->units, 1);
    r_tex(1, 0);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_LIGHTING);
}

static void smoke_done(tctx *t)
{
    smoke *s = (smoke *)t->p;
    if (s)
        gb_torus_free(&s->torus);
    free(s);
    t->p = NULL;
}

const test_impl impl_gbsmoke = { smoke_setup, smoke_frame, smoke_done };

/* ---- GB0SM9: ARB programs into a render target ---------------------------------------------------------- */
/* The light as GB0SMK's: env[0] the direction towards it in eye space, env[1] the ambient; the normal through
 * the modelview's inverse transpose. */
static const char vp_text[] =
    "!!ARBvp1.0\n"
    "ATTRIB pos = vertex.position;\n"
    "ATTRIB nrm = vertex.normal;\n"
    "PARAM mvp[4] = { state.matrix.mvp };\n"
    "PARAM mvit[4] = { state.matrix.modelview.invtrans };\n"
    "PARAM light = program.env[0];\n"
    "PARAM amb = program.env[1];\n"
    "TEMP n, d;\n"
    "DP4 result.position.x, mvp[0], pos;\n"
    "DP4 result.position.y, mvp[1], pos;\n"
    "DP4 result.position.z, mvp[2], pos;\n"
    "DP4 result.position.w, mvp[3], pos;\n"
    "DP3 n.x, mvit[0], nrm;\n"
    "DP3 n.y, mvit[1], nrm;\n"
    "DP3 n.z, mvit[2], nrm;\n"
    "DP3 d.w, n, n;\n"
    "RSQ d.w, d.w;\n"
    "MUL n.xyz, n, d.w;\n"
    "DP3 d.x, n, light;\n"
    "MAX d.x, d.x, 0;\n"
    "ADD d.x, d.x, amb.x;\n"
    "MUL result.color.xyz, vertex.color, d.x;\n"
    "MOV result.color.w, vertex.color.w;\n"
    "MOV result.texcoord[0], vertex.texcoord[0];\n"
    "MOV result.texcoord[1], vertex.texcoord[1];\n"
    "END\n";

static const char fp_text[] =
    "!!ARBfp1.0\n"
    "TEMP a, b;\n"
    "TEX a, fragment.texcoord[0], texture[0], 2D;\n"
    "TEX b, fragment.texcoord[1], texture[1], 2D;\n"
    "MUL a, a, b;\n"
    "MUL result.color, a, fragment.color;\n"
    "END\n";

typedef struct prog {
    gb_torus torus;
    r_mesh quad;
    GLuint vp, fp;
    r_rt rt;
} prog;

static int prog_setup(tctx *t)
{
    static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    float x = gb.w > gb.h ? (float)gb.h / (float)gb.w : 1.0f;           /* the square target kept square */
    const float corners[4][3] = { { -x, -1, 0 }, { x, -1, 0 }, { x, 1, 0 }, { -x, 1, 0 } };
    prog *s = (prog *)calloc(1, sizeof *s);
    t->p = s;
    if (!s)
        return -1;
    if (caps.units < 2 || !caps.vp || !caps.fp || !caps.fbo) {     /* (the tier says so first: a safeguard) */
        snprintf(t->note, sizeof t->note, "why=needs_dx9");
        return 1;
    }
    if (gb_torus_make(&s->torus) < 0 || rm_init(&s->quad, 4, 6) < 0)
        return -1;
    rm_quad(&s->quad, corners, uv, 0xFFFFFFFFu);
    if (rm_one_span(&s->quad) < 0 || r_mesh_upload(&s->quad) < 0)
        return -1;
    s->vp = r_prog_make(GL_VERTEX_PROGRAM_ARB, vp_text, "GB0SM9.vp");
    s->fp = s->vp ? r_prog_make(GL_FRAGMENT_PROGRAM_ARB, fp_text, "GB0SM9.fp") : 0;
    if (!s->vp || !s->fp) {                      /* (the whole message is on the GB-PROG line) */
        char *c;
        snprintf(t->note, sizeof t->note, "why=program:%.48s", r_prog_error);
        for (c = t->note + 4; *c; c++)
            if (*c == ' ' || *c == '=')
                *c = '_';
        return -1;
    }
    if (r_rt_make(&s->rt, RT_SIZE, RT_SIZE) < 0) {
        snprintf(t->note, sizeof t->note, "why=render_target_incomplete");
        return -1;
    }
    t->tris = s->torus.mesh.ni / 3 + 2;
    t->frames = FRAMES;
    t->capture_frame = FRAMES / 2;
    snprintf(t->note, sizeof t->note, "vbo=%d dxt1=%d rt=%dx%d", s->torus.mesh.vbo != 0, r_tex_dxt1(), RT_SIZE,
             RT_SIZE);
    return 0;
}

static void prog_frame(tctx *t, int f)
{
    static const float amb[4] = { 0.30f, 0, 0, 0 };
    prog *s = (prog *)t->p;
    r_cam cam, flat;
    mat4 m;
    float l[4];
    int k;
    /* the torus into the target */
    r_rt_bind(&s->rt);
    r_clear(0.12f, 0.14f, 0.20f, 1);
    torus_camera(&cam, 1.0f);
    for (k = 0; k < 3; k++)                      /* the light towards eye space: the view's rotation */
        l[k] = cam.view.m[k] * light_dir[0] + cam.view.m[4 + k] * light_dir[1] + cam.view.m[8 + k] * light_dir[2];
    l[3] = 0;
    gb_torus_model(&m, f);
    r_cam_load(&cam, &m);
    r_depth(1, 1);
    r_cull(1);
    r_blend(R_BLEND_OFF);
    r_tex(0, s->torus.base);
    r_tex(1, s->torus.detail);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    rgl.bind_program(GL_VERTEX_PROGRAM_ARB, s->vp);
    rgl.bind_program(GL_FRAGMENT_PROGRAM_ARB, s->fp);
    rgl.program_env_4fv(GL_VERTEX_PROGRAM_ARB, 0, l);
    rgl.program_env_4fv(GL_VERTEX_PROGRAM_ARB, 1, amb);
    r_mesh_draw(&s->torus.mesh, 2, 1);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    r_tex(1, 0);
    /* the target on the screen */
    r_rt_bind(NULL);
    r_clear(0.12f, 0.14f, 0.20f, 1);
    m4_identity(&flat.proj);
    m4_identity(&flat.view);
    r_cam_load(&flat, NULL);
    r_depth(0, 0);
    r_cull(0);
    r_tex(0, s->rt.tex);
    r_texenv(0, GL_REPLACE);
    r_mesh_draw(&s->quad, 1, 0);
    r_texenv(0, GL_MODULATE);
}

static void prog_done(tctx *t)
{
    prog *s = (prog *)t->p;
    if (s) {
        r_prog_free(&s->vp);
        r_prog_free(&s->fp);
        r_rt_free(&s->rt);
        r_mesh_release(&s->quad);
        gb_torus_free(&s->torus);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbprog = { prog_setup, prog_frame, prog_done };
