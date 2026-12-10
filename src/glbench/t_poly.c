/* t_poly.c - the high polygon count tests (docs/tests.md), after 3DMark2001's "High Polygon Count (1 light)" and
 * "(8 lights)": GL's own lighting over a large static mesh, so on a card with GL_DGL_hw_tnl the card's lighting
 * engine, elsewhere DOS-GL's CPU lighting.
 *
 *   GF2HL1  (base)  one directional light
 *   GF2HL8  (base)  eight: two directional, three point (attenuated) and three spot lights
 *
 * Four tori with bumps (each 100 x 50 cells: 10,000 triangles, 5,151 vertices; the bumps differ per torus),
 * their smooth normals from the surface's own derivatives, the vertex colours the material's ambient and diffuse
 * (glColorMaterial), no specular; in vertex buffers where offered (else client arrays: the note's submit), each
 * split into 256-vertex spans for DOS-GL's Matrox fast path (r_mesh_draw: one draw on T&L cards), depth-tested,
 * back faces culled, each torus spinning (frame n a pure function of n). The lights are in eye space and fixed
 * while the tori turn under them. Ktris/s: the 40,000 triangles a frame submitted (about half of them back
 * faces). The note's tnl says who lit them: 1 where GL_DGL_hw_tnl is listed and neither DGL_TNL nor
 * DGL_TNL_LIGHT is 0 (DOS-GL's switches for its transform and its lighting on the card), else 0 (the CPU);
 * the extension is read from GL_EXTENSIONS itself, since a forced tier strikes it from caps but not from
 * DOS-GL. GF2HLT (dx7) stays the grid lit on the card. */
#include "gb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OBJS 4
#define SEG 100                         /* cells round each torus's ring */
#define RING 50                         /* and round its tube */

typedef struct poly {
    r_mesh mesh[OBJS];
    int lights, draws;
} poly;

/* Each torus: ring radius R, tube radius r, bumps of height a (of r), k1 round the ring and k2 round the tube,
 * its place in the view and its colours (0xRRGGBB at the inside and the outside of the tube). */
static const struct shape {
    float R, r, a;
    int k1, k2;
    float pos[3];
    uint32_t in, out;
} shapes[OBJS] = {
    { 1.00f, 0.36f, 0.22f, 7, 3, { -1.90f, 1.20f, -6.0f }, 0xC83C32u, 0xF0C878u },
    { 0.95f, 0.40f, 0.15f, 11, 2, { 1.90f, 1.20f, -6.0f }, 0x3C78C8u, 0xA0E6F0u },
    { 1.05f, 0.32f, 0.28f, 5, 4, { -1.90f, -1.20f, -6.0f }, 0x46A046u, 0xDCF08Cu },
    { 0.90f, 0.42f, 0.18f, 9, 5, { 1.90f, -1.20f, -6.0f }, 0x8C46B4u, 0xF0A0C8u },
};

/* A point of a torus at (u, v): u round the ring, v round the tube. */
static void surface(const struct shape *sh, float u, float v, float p[3])
{
    float r = sh->r * (1.0f + sh->a * sinf((float)sh->k1 * u) * cosf((float)sh->k2 * v)), w = sh->R + r * cosf(v);
    p[0] = w * cosf(u);
    p[1] = r * sinf(v);
    p[2] = w * sinf(u);
}

static uint8_t mix(uint32_t a, uint32_t b, int shift, float t)
{
    float x = (float)((a >> shift) & 255) * (1.0f - t) + (float)((b >> shift) & 255) * t;
    return (uint8_t)(x + 0.5f);
}

static int torus_make(r_mesh *m, const struct shape *sh)
{
    const float e = 1e-3f, tau = 2.0f * (float)VM_PI;
    int i, j;
    if (rm_init(m, (SEG + 1) * (RING + 1), SEG * RING * 6) < 0)
        return -1;
    for (i = 0; i <= SEG; i++)
        for (j = 0; j <= RING; j++) {
            float u = tau * (float)i / SEG, v = tau * (float)j / RING, du[3], dv[3], a[3], b[3], t;
            r_vtx x;
            memset(&x, 0, sizeof x);
            surface(sh, u, v, x.pos);
            surface(sh, u + e, v, a);           /* the normal: the derivatives' cross product, outwards */
            surface(sh, u - e, v, b);
            v3_sub(du, a, b);
            surface(sh, u, v + e, a);
            surface(sh, u, v - e, b);
            v3_sub(dv, a, b);
            v3_cross(x.nrm, dv, du);
            v3_norm(x.nrm);
            t = 0.5f - 0.5f * cosf(v);          /* the tube's inside to its outside */
            x.rgba[0] = mix(sh->in, sh->out, 16, t);
            x.rgba[1] = mix(sh->in, sh->out, 8, t);
            x.rgba[2] = mix(sh->in, sh->out, 0, t);
            x.rgba[3] = 255;
            rm_vertex(m, &x);
        }
    for (i = 0; i < SEG; i++)                   /* (rm_torus's winding: counter-clockwise from outside) */
        for (j = 0; j < RING; j++) {
            int a0 = i * (RING + 1) + j, b0 = a0 + RING + 1;
            rm_tri(m, a0, a0 + 1, b0);
            rm_tri(m, b0, a0 + 1, b0 + 1);
        }
    if (m->overflow || rm_windows(m) < 0)
        return -1;
    return r_mesh_upload(m);
}

/* Whether the card lights the draws (the note's tnl, above). */
static int card_lights(void)
{
    const char *a = getenv("DGL_TNL"), *b = getenv("DGL_TNL_LIGHT");
    return caps_ext("GL_DGL_hw_tnl") && !(a && *a == '0') && !(b && *b == '0');
}

static int poly_setup(tctx *t)
{
    poly *s = (poly *)calloc(1, sizeof *s);
    int i;
    t->p = s;
    if (!s)
        return -1;
    s->lights = t->def->param == 8 ? 8 : 1;
    for (i = 0; i < OBJS; i++) {
        if (torus_make(&s->mesh[i], &shapes[i]) < 0) {
            snprintf(t->note, sizeof t->note, "why=mesh_%d", i);
            return -1;
        }
        s->draws += r_mesh_draws(&s->mesh[i]);
    }
    t->tris = (double)OBJS * SEG * RING * 2;
    snprintf(t->note, sizeof t->note, "lights=%d objects=%d tnl=%d submit=%s draws=%d", s->lights, OBJS,
             card_lights(), s->mesh[0].vbo ? "vbo" : "arrays", s->draws);
    return 0;
}

/* The lights, in eye space: GF2HL1 the first; GF2HL8 all eight. */
typedef struct light {
    float pos[4], col[3], dir[3], cutoff, exponent, att[3];
} light;

static const light lights[8] = {
    /* directional: warm from the upper left, cool from below right */
    { { -0.40f, 0.60f, 0.70f, 0.0f }, { 0.80f, 0.76f, 0.68f }, { 0, 0, -1 }, 180.0f, 0.0f, { 1, 0, 0 } },
    { { 0.60f, -0.35f, 0.50f, 0.0f }, { 0.22f, 0.26f, 0.38f }, { 0, 0, -1 }, 180.0f, 0.0f, { 1, 0, 0 } },
    /* point: in front of the middle, upper left, lower right */
    { { 0.0f, 0.0f, -3.9f, 1.0f }, { 0.50f, 0.36f, 0.20f }, { 0, 0, -1 }, 180.0f, 0.0f, { 1.0f, 0.10f, 0.05f } },
    { { -3.4f, 2.4f, -4.8f, 1.0f }, { 0.20f, 0.45f, 0.25f }, { 0, 0, -1 }, 180.0f, 0.0f, { 1.0f, 0.05f, 0.03f } },
    { { 3.6f, -2.4f, -7.0f, 1.0f }, { 0.40f, 0.22f, 0.45f }, { 0, 0, -1 }, 180.0f, 0.0f, { 1.0f, 0.05f, 0.03f } },
    /* spot: from above onto the top two, from below onto the lower right */
    { { -1.90f, 3.2f, -3.2f, 1.0f }, { 0.55f, 0.25f, 0.20f }, { 0.0f, -0.60f, -0.80f }, 28.0f, 12.0f, { 1, 0, 0 } },
    { { 1.90f, 3.2f, -3.2f, 1.0f }, { 0.25f, 0.30f, 0.55f }, { 0.0f, -0.60f, -0.80f }, 28.0f, 12.0f, { 1, 0, 0 } },
    { { 0.8f, -3.4f, -3.4f, 1.0f }, { 0.45f, 0.45f, 0.20f }, { 0.31f, 0.61f, -0.73f }, 32.0f, 8.0f, { 1, 0, 0 } },
};

static void poly_frame(tctx *t, int f)
{
    static const float black[4] = { 0, 0, 0, 1 }, ambient[4] = { 0.14f, 0.14f, 0.16f, 1 };
    poly *s = (poly *)t->p;
    r_cam cam;
    mat4 m;
    int i;
    r_clear(0.05f, 0.06f, 0.09f, 1);
    r_cam_persp(&cam, 50.0f, (float)gb.w / (float)gb.h, 1.0f, 30.0f);
    m4_identity(&cam.view);
    r_cam_load(&cam, NULL);                     /* the lights' positions in eye space */
    for (i = 0; i < s->lights; i++) {
        const light *l = &lights[i];
        const float c[4] = { l->col[0], l->col[1], l->col[2], 1.0f };
        GLenum n = GL_LIGHT0 + (GLenum)i;
        glLightfv(n, GL_POSITION, l->pos);
        glLightfv(n, GL_AMBIENT, black);
        glLightfv(n, GL_DIFFUSE, c);
        glLightfv(n, GL_SPOT_DIRECTION, l->dir);
        glLightf(n, GL_SPOT_CUTOFF, l->cutoff);
        glLightf(n, GL_SPOT_EXPONENT, l->exponent);
        glLightf(n, GL_CONSTANT_ATTENUATION, l->att[0]);
        glLightf(n, GL_LINEAR_ATTENUATION, l->att[1]);
        glLightf(n, GL_QUADRATIC_ATTENUATION, l->att[2]);
        glEnable(n);
    }
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_LIGHTING);
    r_depth(1, 1);
    r_cull(1);
    r_blend(R_BLEND_OFF);
    r_tex(1, 0);
    r_tex(0, 0);
    for (i = 0; i < OBJS; i++) {                /* each spinning its own way */
        m4_identity(&m);
        m4_translate(&m, shapes[i].pos[0], shapes[i].pos[1], shapes[i].pos[2]);
        m4_rotate_y(&m, (float)((f * (3 + i) + i * 50) % 360));
        m4_rotate_x(&m, (float)(35 + i * 20 + (f * (2 + i % 2)) % 360));
        r_cam_load(&cam, &m);
        r_mesh_draw_col(&s->mesh[i], 0, 1, 1);
    }
    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
    for (i = 0; i < s->lights; i++)             /* (GL's defaults again: GF2HLT and the smoke test light 0) */
        glDisable(GL_LIGHT0 + (GLenum)i);
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.0f);
    glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, 0.0f);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 0.0f);
}

static void poly_done(tctx *t)
{
    poly *s = (poly *)t->p;
    int i;
    if (s)
        for (i = 0; i < OBJS; i++)
            r_mesh_release(&s->mesh[i]);
    free(s);
    t->p = NULL;
}

const test_impl impl_gbhipoly = { poly_setup, poly_frame, poly_done };
