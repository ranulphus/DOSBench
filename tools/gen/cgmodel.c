/* cgmodel.c - GCANY's models and props (cg.h): the red biplane (fuselage loft, two wings, tail, struts, landing
 * gear, pilot, a two-bladed propeller), the little train (engine and tender, cars), the hawks; and what stands in
 * the canyon: the natural bridge, the hoodoos, the railway's track and its timber trestle over the gorge, the ranch
 * (house, barn, a row of false fronts, a windmill pump, a water tank, a corral); the plants' places. */
#include "cg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gc_quad *quads;
int nquads;
static int capq;
gc_inst *insts;
int ninsts;
static int capi;
float mill_hub[4];                      /* the windmill's wheel (x, y, z) and the way it faces */

static const float WHITE[3] = { 1, 1, 1 };

gc_quad *quad_add(const float *p0, const float *p1, const float *p2, const float *p3, const float *uvr, int tex,
                  const float *alb)
{
    gc_quad *q;
    if (nquads == capq) {
        capq = capq ? capq * 2 : 256;
        quads = (gc_quad *)realloc(quads, (size_t)capq * sizeof *quads);
    }
    q = &quads[nquads++];
    memset(q, 0, sizeof *q);
    memcpy(q->p[0], p0, 12), memcpy(q->p[1], p1, 12), memcpy(q->p[2], p2, 12), memcpy(q->p[3], p3, 12);
    q->uv[0][0] = uvr[0], q->uv[0][1] = uvr[3];
    q->uv[1][0] = uvr[2], q->uv[1][1] = uvr[3];
    q->uv[2][0] = uvr[2], q->uv[2][1] = uvr[1];
    q->uv[3][0] = uvr[0], q->uv[3][1] = uvr[1];
    q->rgba[0] = (uint8_t)(clampf(alb[0], 0, 1) * 255), q->rgba[1] = (uint8_t)(clampf(alb[1], 0, 1) * 255);
    q->rgba[2] = (uint8_t)(clampf(alb[2], 0, 1) * 255), q->rgba[3] = 255;
    q->tex = (uint8_t)tex;
    return q;
}

gc_inst *inst_add(int kind, float x, float y, float z, float size)
{
    gc_inst *in;
    if (ninsts == capi) {
        capi = capi ? capi * 2 : 512;
        insts = (gc_inst *)realloc(insts, (size_t)capi * sizeof *insts);
    }
    in = &insts[ninsts++];
    memset(in, 0, sizeof *in);
    v3(in->pos, x, y, z);
    in->size = size;
    in->kind = (uint8_t)kind;
    return in;
}

/* ---- The biplane ------------------------------------------------------------------------------------------- */
static const float RED[3] = { 1, 1, 1 };       /* (its colours are in the texture: the vertex colour is white) */

static void fuselage(cbatch *b, int far_)
{
    static const loft_ring near_r[] = {
        { 2.05f, 0.00f, 0, 0.44f, 0.46f }, { 1.30f, 0.03f, 0, 0.49f, 0.52f }, { 0.10f, 0.05f, 0, 0.49f, 0.51f },
        { -1.10f, 0.08f, 0, 0.42f, 0.43f }, { -2.40f, 0.13f, 0, 0.29f, 0.29f }, { -3.70f, 0.19f, 0, 0.15f, 0.14f },
        { -4.45f, 0.22f, 0, 0.05f, 0.04f },
    };
    static const loft_ring far_r[] = {
        { 2.05f, 0.00f, 0, 0.44f, 0.46f }, { 0.10f, 0.05f, 0, 0.49f, 0.51f }, { -2.40f, 0.13f, 0, 0.29f, 0.29f },
        { -4.45f, 0.22f, 0, 0.05f, 0.04f },
    };
    /* a rounded box's section: flat sides, a rounded top deck, a flatter belly */
    static const float prof8[8][2] = { { 1, -0.55f }, { 1, 0.35f }, { 0.62f, 0.92f }, { 0, 1 }, { -0.62f, 0.92f },
                                        { -1, 0.35f }, { -1, -0.55f }, { 0, -1 } };
    static const float prof5[5][2] = { { 1, -0.6f }, { 0.75f, 0.85f }, { -0.75f, 0.85f }, { -1, -0.6f }, { 0, -1 } };
    float uv[4];
    craft_uv(CR_FABRIC, uv);
    if (far_)
        s_loft(b, far_r, 4, prof5, 5, 2, RED, uv);
    else
        s_loft(b, near_r, 7, prof8, 8, 2, RED, uv);
}

static void wheel_hex(cbatch *b, float x, float y, float z, float r, float half)
{
    float uv[4], hub[4];
    int k, base = b->nv, from = b->ni;
    craft_uv(CR_TYRE, uv);
    craft_uv(CR_METAL, hub);
    for (k = 0; k <= 6; k++) {          /* the tread */
        float a = k * CG_PI / 3, p[3], n[3];
        v3(n, cosf(a), sinf(a), 0);
        v3(p, x + r * n[0], y + r * n[1], z - half);
        cv(b, p, n, WHITE, uv[0], uv[1]);
        v3(p, x + r * n[0], y + r * n[1], z + half);
        cv(b, p, n, WHITE, uv[2], uv[3]);
    }
    for (k = 0; k < 6; k++) {
        ctri(b, base + 2 * k, base + 2 * k + 2, base + 2 * k + 3);
        ctri(b, base + 2 * k, base + 2 * k + 3, base + 2 * k + 1);
    }
    for (k = 0; k < 2; k++) {           /* the faces: a hub in the middle */
        float n[3] = { 0, 0, k ? 1.0f : -1.0f }, p[3];
        int mid, first, j;
        v3(p, x, y, z + (k ? half : -half));
        mid = cv(b, p, n, WHITE, 0.5f * (hub[0] + hub[2]), 0.5f * (hub[1] + hub[3]));
        first = b->nv;
        for (j = 0; j < 6; j++) {
            float a = j * CG_PI / 3;
            v3(p, x + r * cosf(a), y + r * sinf(a), z + (k ? half : -half));
            cv(b, p, n, WHITE, uv[0], uv[1]);
        }
        for (j = 0; j < 6; j++)
            ctri(b, mid, first + j, first + (j + 1) % 6);
    }
    c_orient(b, from);
}

static void biplane(cbatch *b, int far_)
{
    float uv[4], p[3], q[3], r[3];
    int from, k;
    from = b->ni;
    fuselage(b, far_);
    c_orient(b, from);
    craft_uv(CR_FABRIC_WING, uv);
    /* the wings: upper one piece over the fuselage, lower one through it; then the tailplane and the fin */
    from = b->ni;
    s_wing(b, 0.32f, 1.22f, -4.7f, 4.7f, 1.62f, 1.62f, 0.13f, far_ ? 4 : 5, 0, WHITE, uv);
    s_wing(b, 0.05f, -0.40f, -4.4f, 4.4f, 1.52f, 1.52f, 0.12f, far_ ? 4 : 5, 0, WHITE, uv);
    s_wing(b, -3.85f, 0.20f, -1.65f, 1.65f, 0.85f, 0.65f, 0.07f, 4, 0, WHITE, uv);
    craft_uv(CR_FABRIC, uv);
    s_wing(b, -3.95f, 0.0f, 0.15f, 1.25f, 0.95f, 0.55f, 0.07f, 4, 1, WHITE, uv);
    c_orient(b, from);
    if (!far_) {
        float wd[4], mt[4], pl[4];
        craft_uv(CR_WOOD, wd);
        craft_uv(CR_METAL, mt);
        craft_uv(CR_PILOT, pl);
        from = b->ni;
        /* the cowling's ring and a dark face, the spinner */
        {
            float c[3] = { 0, 0, 0 };
            int base = b->nv, j;
            for (j = 0; j <= 10; j++) {
                float a = j * 2 * CG_PI / 10, n[3];
                v3(n, 0.3f, sinf(a), cosf(a));
                norm3(n);
                v3(p, 2.05f, 0.47f * sinf(a), 0.49f * cosf(a));
                cv(b, p, n, WHITE, lerpf(mt[0], mt[2], j / 10.0f), mt[3]);
                v3(p, 2.42f, 0.38f * sinf(a), 0.40f * cosf(a));
                cv(b, p, n, WHITE, lerpf(mt[0], mt[2], j / 10.0f), mt[1]);
            }
            for (j = 0; j < 10; j++) {
                ctri(b, base + 2 * j, base + 2 * j + 2, base + 2 * j + 3);
                ctri(b, base + 2 * j, base + 2 * j + 3, base + 2 * j + 1);
            }
            {
                float dk[4], n[3] = { 1, 0, 0 };
                int mid, first;
                craft_uv(CR_DARK, dk);
                v3(c, 2.42f, 0, 0);
                mid = cv(b, c, n, WHITE, dk[0] + 0.01f, dk[1] + 0.01f);
                first = b->nv;
                for (j = 0; j < 10; j++) {
                    float a = j * 2 * CG_PI / 10;
                    v3(p, 2.42f, 0.38f * sinf(a), 0.40f * cosf(a));
                    cv(b, p, n, WHITE, dk[0] + 0.01f, dk[1] + 0.01f);
                }
                for (j = 0; j < 10; j++)
                    ctri(b, mid, first + j, first + (j + 1) % 10);
            }
            {   /* the spinner: a cone to the front */
                float n[3];
                int tip, first;
                v3(p, 2.80f, 0, 0);
                v3(n, 1, 0, 0);
                tip = cv(b, p, n, WHITE, mt[0], mt[1]);
                first = b->nv;
                for (j = 0; j < 6; j++) {
                    float a = j * 2 * CG_PI / 6;
                    v3(n, 0.5f, sinf(a), cosf(a));
                    norm3(n);
                    v3(p, 2.44f, 0.15f * sinf(a), 0.15f * cosf(a));
                    cv(b, p, n, WHITE, mt[2], mt[3]);
                }
                for (j = 0; j < 6; j++)
                    ctri(b, tip, first + j, first + (j + 1) % 6);
            }
        }
        c_orient(b, from);
        /* the struts: interplane pairs each side, the cabane to the upper wing */
        from = b->ni;
        for (k = 0; k < 4; k++) {
            float z = k & 1 ? 2.95f : -2.95f, x = k & 2 ? 0.75f : -0.25f;
            v3(p, x - 0.05f, -0.36f, z);
            v3(q, x + 0.05f, 1.17f, z);
            s_rod(b, p, q, 0.05f, 3, WHITE, wd);
        }
        for (k = 0; k < 2; k++) {
            float z = k ? 0.42f : -0.42f;
            v3(p, 0.10f, 0.42f, z * 0.9f);
            v3(q, 0.30f, 1.17f, z * 1.3f);
            s_rod(b, p, q, 0.04f, 3, WHITE, mt);
            v3(p, 0.75f, 0.40f, z * 0.9f);
            s_rod(b, p, q, 0.04f, 3, WHITE, mt);
        }
        /* the landing gear: a V each side down to the axle, wheels */
        for (k = 0; k < 2; k++) {
            float z = k ? 0.85f : -0.85f;
            v3(r, 0.75f, -1.08f, z);
            v3(p, 1.15f, -0.38f, z * 0.45f);
            s_rod(b, p, r, 0.045f, 3, WHITE, mt);
            v3(p, 0.10f, -0.40f, z * 0.45f);
            s_rod(b, p, r, 0.045f, 3, WHITE, mt);
        }
        v3(p, 0.75f, -1.08f, -0.85f);
        v3(q, 0.75f, -1.08f, 0.85f);
        s_rod(b, p, q, 0.035f, 3, WHITE, mt);
        c_orient(b, from);
        wheel_hex(b, 0.75f, -1.08f, -0.95f, 0.36f, 0.09f);
        wheel_hex(b, 0.75f, -1.08f, 0.95f, 0.36f, 0.09f);
        /* the pilot: helmet and goggles over the rear cockpit's rim, a windscreen */
        from = b->ni;
        {
            float c[3] = { -0.55f, 0.78f, 0 }, rr[3] = { 0.17f, 0.20f, 0.17f };
            s_ellipsoid(b, c, rr, 6, 4, WHITE, pl);
            c_orient(b, from);
        }
        {   /* the pilot's face looks forward: turn its texture's face to +x (the ellipsoid's u starts at +x) */
        }
        {
            float gl[4], a0[3], a1[3], a2[3], a3[3];
            craft_uv(CR_METAL, gl);
            v3(a0, -0.20f, 0.50f, -0.24f);
            v3(a1, -0.20f, 0.50f, 0.24f);
            v3(a2, -0.30f, 0.76f, 0.20f);
            v3(a3, -0.30f, 0.76f, -0.20f);
            cquad_r(b, a0, a1, a2, a3, gl, WHITE);
            cquad_r(b, a1, a0, a3, a2, gl, WHITE);
        }
        /* the number's disc each side of the fuselage, a hair off it */
        {
            float rd[4];
            craft_uv(CR_ROUNDEL, rd);
            for (k = 0; k < 2; k++) {
                float s = k ? 1.0f : -1.0f, z = s * 0.445f, a0[3], a1[3], a2[3], a3[3];
                v3(a0, -2.05f - 0.0f * s, -0.18f, z);
                v3(a1, -1.20f, -0.18f, z * 1.08f);
                v3(a2, -1.20f, 0.52f, z * 1.08f);
                v3(a3, -2.05f, 0.52f, z);
                if (k)                  /* (each anticlockwise from its own side, its number upright and unmirrored) */
                    cquad_r(b, a0, a1, a2, a3, rd, WHITE);
                else
                    cquad_r(b, a1, a0, a3, a2, rd, WHITE);
            }
        }
    }
    c_alpha(b, 0, 1);                   /* (all of it takes the glint) */
}

static void propeller(cbatch *b)
{
    float uv[4], p[4][3];
    int k;
    craft_uv(CR_PROP, uv);
    for (k = 0; k < 2; k++) {
        float s = k ? 1.0f : -1.0f;
        v3(p[0], 0, 0.10f * s, -0.07f);
        v3(p[1], 0, 1.25f * s, -0.05f);
        v3(p[2], 0, 1.25f * s, 0.06f);
        v3(p[3], 0, 0.10f * s, 0.09f);
        cquad_r(b, p[0], p[1], p[2], p[3], uv, WHITE);
        cquad_r(b, p[1], p[0], p[3], p[2], uv, WHITE);
    }
}

/* ---- The train: an engine with its tender, and cars ----------------------------------------------------------- */
static void wheel_disc(cbatch *b, float x, float y, float z, float r, int outward)
{
    float uv[4], p[4][3];
    craft_uv(CR_WHEEL, uv);
    v3(p[0], x - r, y - r, z), v3(p[1], x + r, y - r, z), v3(p[2], x + r, y + r, z), v3(p[3], x - r, y + r, z);
    if (outward > 0)                    /* (+z: anticlockwise seen from +z) */
        cquad_r(b, p[0], p[1], p[2], p[3], uv, WHITE);
    else
        cquad_r(b, p[1], p[0], p[3], p[2], uv, WHITE);
}

static void loco(cbatch *b)
{
    float uv[4], lo[3], hi[3], c[3];
    int k, from = b->ni;
    static const float prof[8][2] = { { 1, 0 }, { 0.71f, 0.71f }, { 0, 1 }, { -0.71f, 0.71f }, { -1, 0 },
                                      { -0.71f, -0.71f }, { 0, -1 }, { 0.71f, -0.71f } };
    loft_ring boiler[2] = { { -0.6f, 2.15f, 0, 0.78f, 0.78f }, { 3.1f, 2.15f, 0, 0.78f, 0.78f } };
    craft_uv(CR_BOILER, uv);
    s_loft(b, boiler, 2, prof, 8, 2, WHITE, uv);
    craft_uv(CR_DARK, uv);
    v3(c, 2.55f, 0, 0);
    s_frustum(b, c, 0.24f, 0.40f, 2.7f, 3.75f, 6, 2, WHITE, uv);   /* the stack, flared */
    craft_uv(CR_METAL, uv);
    {
        float d[3] = { 1.2f, 2.9f, 0 }, r[3] = { 0.36f, 0.32f, 0.36f };
        s_ellipsoid(b, d, r, 6, 3, WHITE, uv);     /* the dome */
    }
    craft_uv(CR_CAB, uv);
    v3(lo, -2.3f, 1.3f, -1.15f), v3(hi, -0.5f, 3.55f, 1.15f);
    s_box(b, lo, hi, 0x3F ^ 4, 0, WHITE, uv);
    craft_uv(CR_DARK, uv);
    v3(lo, -2.5f, 3.55f, -1.3f), v3(hi, -0.35f, 3.75f, 1.3f);
    s_box(b, lo, hi, 0x3F, 0, WHITE, uv);           /* the cab's roof */
    v3(lo, -2.5f, 0.95f, -1.2f), v3(hi, 3.3f, 1.35f, 1.2f);
    s_box(b, lo, hi, 0x3F ^ 4, 0, WHITE, uv);       /* the frame */
    craft_uv(CR_RED_STRIPE, uv);
    {   /* the cowcatcher: a red wedge, its sloping face and its sides (each anticlockwise from outside) */
        float a[3], bb[3], cc[3], d[3], e[3];
        v3(a, 3.3f, 1.35f, -1.1f), v3(bb, 3.3f, 1.35f, 1.1f), v3(cc, 4.1f, 0.45f, 0);
        v3(d, 3.3f, 0.45f, -1.1f), v3(e, 3.3f, 0.45f, 1.1f);
        cquad_r(b, a, cc, cc, d, uv, WHITE);
        cquad_r(b, cc, bb, e, cc, uv, WHITE);
        cquad_r(b, a, bb, cc, cc, uv, WHITE);
    }
    craft_uv(CR_WHITE, uv);
    v3(lo, 2.9f, 2.95f, -0.22f), v3(hi, 3.3f, 3.35f, 0.22f);
    s_box(b, lo, hi, 0x3F ^ 4, 0, WHITE, uv);       /* the headlamp */
    c_orient(b, from);
    for (k = 0; k < 3; k++) {
        wheel_disc(b, -0.3f + k * 1.15f, 0.62f, 1.22f, 0.58f, 1);
        wheel_disc(b, -0.3f + k * 1.15f, 0.62f, -1.22f, 0.58f, -1);
    }
    wheel_disc(b, 2.8f, 0.36f, 1.15f, 0.34f, 1);
    wheel_disc(b, 2.8f, 0.36f, -1.15f, 0.34f, -1);
    /* the tender behind: coal on top */
    from = b->ni;
    craft_uv(CR_FREIGHT, uv);
    v3(lo, -5.6f, 1.0f, -1.2f), v3(hi, -2.7f, 2.9f, 1.2f);
    s_box(b, lo, hi, 0x3F ^ 4 ^ 8, 0, WHITE, uv);
    craft_uv(CR_DARK, uv);
    v3(lo, -5.5f, 2.7f, -1.1f), v3(hi, -2.8f, 3.1f, 1.1f);
    s_box(b, lo, hi, 8 | 1 | 2 | 16 | 32, 0, WHITE, uv);
    c_orient(b, from);
    for (k = 0; k < 2; k++) {
        wheel_disc(b, -5.0f + k * 1.6f, 0.45f, 1.22f, 0.42f, 1);
        wheel_disc(b, -5.0f + k * 1.6f, 0.45f, -1.22f, 0.42f, -1);
    }
}

static void car(cbatch *b)
{
    float uv[4], lo[3], hi[3];
    int k, from = b->ni;
    craft_uv(CR_COACH, uv);
    v3(lo, -3.6f, 1.0f, -1.2f), v3(hi, 3.6f, 3.1f, 1.2f);
    s_box(b, lo, hi, 0x3F ^ 4 ^ 8, 0, WHITE, uv);
    craft_uv(CR_DARK, uv);
    {   /* a curved roof: three faces */
        float a[3], bb[3], cc[3], d[3];
        v3(a, -3.8f, 3.1f, -1.3f), v3(bb, 3.8f, 3.1f, -1.3f), v3(cc, 3.8f, 3.45f, -0.6f), v3(d, -3.8f, 3.45f, -0.6f);
        cquad_r(b, bb, a, d, cc, uv, WHITE);
        v3(a, -3.8f, 3.45f, -0.6f), v3(bb, 3.8f, 3.45f, -0.6f), v3(cc, 3.8f, 3.45f, 0.6f), v3(d, -3.8f, 3.45f, 0.6f);
        cquad_r(b, bb, a, d, cc, uv, WHITE);
        v3(a, -3.8f, 3.45f, 0.6f), v3(bb, 3.8f, 3.45f, 0.6f), v3(cc, 3.8f, 3.1f, 1.3f), v3(d, -3.8f, 3.1f, 1.3f);
        cquad_r(b, bb, a, d, cc, uv, WHITE);
    }
    v3(lo, -3.4f, 0.7f, -1.0f), v3(hi, 3.4f, 1.0f, 1.0f);
    s_box(b, lo, hi, 0x3F ^ 4 ^ 8, 0, WHITE, uv);
    for (k = 0; k < b->ni - from; k += 3) {
    }
    c_orient(b, from);
    for (k = 0; k < 2; k++) {
        wheel_disc(b, k ? 2.4f : -2.4f, 0.45f, 1.21f, 0.42f, 1);
        wheel_disc(b, k ? 2.4f : -2.4f, 0.45f, -1.21f, 0.42f, -1);
    }
}

/* ---- The hawks: a body and one wing (the test mirrors it and beats it) ---------------------------------------- */
static void hawk_body(cbatch *b)
{
    float uv[4], c[3] = { 0, 0, 0 }, r[3] = { 0.55f, 0.16f, 0.16f }, p[4][3];
    int from = b->ni;
    craft_uv(CR_FEATHER, uv);
    s_ellipsoid(b, c, r, 5, 3, WHITE, uv);
    c_orient(b, from);
    /* the tail: a fan behind */
    v3(p[0], -0.40f, 0, -0.06f), v3(p[1], -0.40f, 0, 0.06f), v3(p[2], -1.0f, 0.02f, 0.24f), v3(p[3], -1.0f, 0.02f, -0.24f);
    cquad_r(b, p[0], p[1], p[2], p[3], uv, WHITE);
    cquad_r(b, p[1], p[0], p[3], p[2], uv, WHITE);
}

static void hawk_wing(cbatch *b)
{
    float uv[4], p[4][3], q[4][3];
    craft_uv(CR_FEATHER, uv);
    /* the right wing from its root (0, 0, 0) out along +z: broad, the tip's feathers fingered by the texture */
    v3(p[0], 0.25f, 0, 0.08f), v3(p[1], 0.30f, 0.02f, 0.9f), v3(p[2], -0.20f, 0.02f, 0.9f), v3(p[3], -0.30f, 0, 0.08f);
    v3(q[0], 0.30f, 0.02f, 0.9f), v3(q[1], 0.12f, 0.05f, 1.55f), v3(q[2], -0.18f, 0.05f, 1.45f), v3(q[3], -0.20f, 0.02f, 0.9f);
    cquad_r(b, p[3], p[0], p[1], p[2], uv, WHITE);
    cquad_r(b, p[0], p[3], p[2], p[1], uv, WHITE);
    cquad_r(b, q[3], q[0], q[1], q[2], uv, WHITE);
    cquad_r(b, q[0], q[3], q[2], q[1], uv, WHITE);
}

/* a cottonwood's trunk and limbs (height 1: scaled by the tree's), bark; its leaves are clumps the test sets on the
 * limbs' ends (t_canyon.c's CLUMP list, the same places) */
static void trunk(cbatch *b)
{
    static const float ends[4][3] = { { 0.24f, 0.64f, 0.10f }, { -0.24f, 0.62f, -0.12f }, { 0.05f, 0.66f, -0.27f },
                                      { -0.04f, 0.86f, 0.12f } };
    float uv[4], c[3] = { 0, 0, 0 }, a[3], e[3];
    int k, from = b->ni;
    craft_uv(CR_BARK, uv);
    s_frustum(b, c, 0.055f, 0.032f, -0.05f, 0.58f, 4, 0, WHITE, uv);
    for (k = 0; k < 3; k++) {
        v3(a, 0, 0.42f + 0.06f * k, 0);
        memcpy(e, ends[k], sizeof e);
        s_rod(b, a, e, 0.02f, 3, WHITE, uv);
    }
    c_orient(b, from);
}

static void model_wheel(cbatch *b)
{
    float uv[4], p[4][3];
    props_uv(PR_WHEEL, uv);
    /* the windmill's wheel: a disc of vanes facing +x, both sides (drawn with the cut-outs) */
    v3(p[0], 0, -1.6f, -1.6f), v3(p[1], 0, -1.6f, 1.6f), v3(p[2], 0, 1.6f, 1.6f), v3(p[3], 0, 1.6f, -1.6f);
    cquad_r(b, p[0], p[1], p[2], p[3], uv, WHITE);
}

void models_build(gc_model *models)
{
    int k;
    for (k = 0; k < GC_MODELS; k++) {
        cbatch *b = cb_get(MODEL0 + k, GC_M_WOOD, GC_LOD_ALL);
        switch (k) {
        case GC_MOD_PLANE: biplane(b, 0); break;
        case GC_MOD_PLANE_FAR: biplane(b, 1); break;
        case GC_MOD_PROP: propeller(b); break;
        case GC_MOD_LOCO: loco(b); break;
        case GC_MOD_CAR: car(b); break;
        case GC_MOD_HAWK_BODY: hawk_body(b); break;
        case GC_MOD_HAWK_WING: hawk_wing(b); break;
        case GC_MOD_WHEEL: model_wheel(b); break;
        case GC_MOD_TRUNK: trunk(b); break;
        }
        {
            int j;
            float r = 0;
            for (j = 0; j < b->nv; j++) {
                float d = sqrtf(dot3(b->v[j].p, b->v[j].p));
                b->v[j].lit = 1;
                if (d > r)
                    r = d;
            }
            models[k].radius = r;
        }
        printf("canyongen: model %d: %d vertices, %d triangles\n", k, b->nv, b->ni / 3);
    }
    v3(models[GC_MOD_PLANE].hub, 2.50f, 0, 0);
    v3(models[GC_MOD_PLANE_FAR].hub, 2.50f, 0, 0);
    models[GC_MOD_LOCO].half_len = 5.0f;
    models[GC_MOD_CAR].half_len = 3.9f;
    v3(models[GC_MOD_HAWK_WING].hub, 0, 0.05f, 0.12f);
}

/* ---- Places along the river --------------------------------------------------------------------------------- */
static void river_frame(float s, float *p, float *dir, float *left)
{
    float x, z, dx, dz;
    gc_river_at(s, &x, &z, &dx, &dz);
    v3(p, x, 0, z);
    v3(dir, dx, 0, dz);
    v3(left, dz, 0, -dx);
}

/* a point at (along, left, y) in the river's frame at s */
static void at_river(float s, float along, float left, float y, float *out)
{
    float p[3], d[3], l[3];
    river_frame(s, p, d, l);
    v3(out, p[0] + d[0] * along + l[0] * left, y, p[2] + d[2] * along + l[2] * left);
}

/* ---- The natural bridge -------------------------------------------------------------------------------------- */
static void arch_mesh(int lod);

void arch_build(void)
{
    arch_mesh(GC_LOD_NEAR);
    arch_mesh(GC_LOD_FAR);
}

static void arch_mesh(int lod)
{
    enum { NRMAX = 15, NP = 8 };
    float ring[NRMAX][NP][3], p0[3], dir[3], left[3];
    int r, k, vid[NRMAX][NP + 1], NR = lod == GC_LOD_NEAR ? 15 : 8;
    cbatch *b;
    river_frame(GC_S_ARCH, p0, dir, left);
    b = cb_get_part(canyon_cell(p0[0], p0[2]), GC_M_ROCK, lod, GC_BF_SOUTH | GC_BF_NORTH);
    if (lod == GC_LOD_NEAR)
        occ_begin();
    for (r = 0; r < NR; r++) {
        float u = -1.18f + 2.36f * r / (NR - 1), across = u * 36.0f, au = fabsf(u);
        /* the span's underside rises from its feet into an arch; its top level with the benches */
        float rr = u * 6.0f + 7.0f;     /* (the noise by place along the span, the same at either level) */
        float under = -71.5f - 19.0f * powf(au, 3.2f) - 1.5f * (vnoise1(rr * 0.7f, 1601u) - 0.5f);
        float top = -60.2f + 2.0f * au * au + 0.8f * (vnoise1(rr * 0.9f, 1602u) - 0.5f);
        float thick = 6.5f + 5.5f * au * au + 1.2f * (vnoise1(rr * 0.8f, 1603u) - 0.5f);
        float sway = 2.5f * (vnoise1(rr * 0.5f, 1604u) - 0.5f);
        for (k = 0; k < NP; k++) {
            /* the section: a rounded box, its underside's corners worn round */
            static const float sec[NP][2] = { { 1, -0.7f }, { 1, 0.55f }, { 0.75f, 1 }, { -0.75f, 1 }, { -1, 0.55f },
                                              { -1, -0.7f }, { -0.55f, -1 }, { 0.55f, -1 } };
            float a = sec[k][0] * thick;
            float y = sec[k][1] > 0 ? lerpf((top + under) * 0.5f, top, sec[k][1]) : lerpf((top + under) * 0.5f, under, -sec[k][1]);
            v3(ring[r][k], p0[0] + left[0] * across + dir[0] * (a + sway), y, p0[2] + left[2] * across + dir[2] * (a + sway));
        }
    }
    /* vertices: one ring at a time, the strata texture up its faces (u across the river, v up) */
    for (r = 0; r < NR; r++)
        for (k = 0; k <= NP; k++) {
            float *q = ring[r][k % NP], n[3] = { 0, 1, 0 }, alb[3], u = (q[0] * left[0] + q[2] * left[2]) / 48.0f;
            float ac = dot3(dir, dir) > 0 ? (q[0] - p0[0]) * dir[0] + (q[2] - p0[2]) * dir[2] : 0;
            rock_albedo(q[1], q[0], q[2], alb);
            vid[r][k] = cv(b, q, n, alb, u + (k >= NP ? 0.0f : 0.0f) + ac / 48.0f * 0.0f, -q[1] / 48.0f + (k == NP ? 0 : 0));
        }
    {
        int from = b->ni, base = vid[0][0];
        for (r = 0; r + 1 < NR; r++)
            for (k = 0; k < NP; k++) {
                ctri(b, vid[r][k], vid[r + 1][k], vid[r + 1][k + 1]);
                ctri(b, vid[r][k], vid[r + 1][k + 1], vid[r][k + 1]);
            }
        /* normals from the rings, then outward-facing triangles */
        for (r = 0; r < NR; r++)
            for (k = 0; k <= NP; k++) {
                float *q = b->v[vid[r][k]].p, c[3], n[3];
                int j;
                v3(c, 0, 0, 0);
                for (j = 0; j < NP; j++)
                    c[0] += ring[r][j][0] / NP, c[1] += ring[r][j][1] / NP, c[2] += ring[r][j][2] / NP;
                for (j = 0; j < 3; j++)
                    n[j] = q[j] - c[j];
                n[1] *= 1.6f;
                norm3(n);
                memcpy(b->v[vid[r][k]].n, n, 12);
            }
        c_orient(b, from);
        (void)base;
    }
    if (lod == GC_LOD_NEAR) {
        occ_end();
        printf("canyongen: the arch at (%.0f, %.0f)\n", p0[0], p0[2]);
    }
}

/* ---- Hoodoos: spires of soft rock under a cap of hard ---------------------------------------------------------- */
/* A hoodoo: a column of soft rock, its profile bulging and pinching in (a neck under the cap), leaning a little,
 * its section lumpy, its colour its own; a cap of harder, darker rock overhanging it, a slab of its own shape.
 * Normals smoothed round the column (the seam averaged). */
static void hoodoo(float x, float z, float h, float r0, uint32_t seed, const float *tint)
{
    enum { KMAX = 8, NMAX = 9 };
    float y0 = height_at(x, z) - 1.5f, rad[KMAX], ys[KMAX], cx[KMAX], cz[KMAX];
    float lean_a = hashf(seed, 1) * 2 * CG_PI, lean = 0.05f + 0.07f * hashf(seed, 2);
    float f1 = 1.4f + 1.4f * hashf(seed, 3), ph = hashf(seed, 4) * 6.28f, s1 = hashf(seed, 5) * 6.28f, s2 = hashf(seed, 6) * 6.28f;
    int lod, k;
    for (k = 0; k < KMAX; k++) {        /* the profile: a flared foot, bulges and pinches, a neck under the cap */
        float t = k / (KMAX - 1.0f), r;
        r = (1.25f - 0.55f * t) * (1.0f + 0.22f * sinf(2 * CG_PI * t * f1 + ph) + 0.10f * (vnoise1(t * 5 + seed, seed) - 0.5f));
        if (k == 0)
            r *= 1.35f;
        if (k == KMAX - 1)
            r *= 0.55f;                 /* the neck */
        rad[k] = r0 * r;
        ys[k] = y0 + h * (k == 0 ? 0 : (t * 0.96f));
        cx[k] = x + cosf(lean_a) * lean * h * t * t, cz[k] = z + sinf(lean_a) * lean * h * t * t;
    }
    for (lod = GC_LOD_NEAR; lod <= GC_LOD_FAR; lod++) {
        cbatch *b = cb_get_part(canyon_cell(x, z), GC_M_ROCK, lod, GC_BF_SOUTH | GC_BF_NORTH);
        int n = lod == GC_LOD_NEAR ? 6 : 5, step = lod == GC_LOD_NEAR ? 2 : 3, base = b->nv, from = b->ni, rows = 0, j;
        float alb[3];
        if (lod == GC_LOD_NEAR)
            occ_begin();
        for (k = 0; k < KMAX; k += (k + step >= KMAX && k != KMAX - 1) ? KMAX - 1 - k : step) {
            for (j = 0; j <= n; j++) {
                float a = j * 2 * CG_PI / n, lump = 1 + 0.16f * cosf(2 * a + s1) + 0.09f * cosf(3 * a + s2 + k);
                float p[3], nm[3];
                v3(p, cx[k] + cosf(a) * rad[k] * lump, ys[k], cz[k] + sinf(a) * rad[k] * lump);
                v3(nm, cosf(a), 0.1f, sinf(a));
                norm3(nm);
                rock_albedo(p[1] + 34.0f, x, z, alb);
                alb[0] *= tint[0], alb[1] *= tint[1], alb[2] *= tint[2];
                cv(b, p, nm, alb, (float)j / n * rad[k] * 6.3f / 48.0f, -p[1] / 48.0f);
            }
            rows++;
            if (k == KMAX - 1)
                break;
        }
        for (k = 0; k + 1 < rows; k++)
            for (j = 0; j < n; j++) {
                int a0 = base + k * (n + 1) + j, a1 = a0 + n + 1;
                ctri(b, a0, a1, a1 + 1);
                ctri(b, a0, a1 + 1, a0 + 1);
            }
        c_orient(b, from);
        c_smooth(b, base);
        for (k = 0; k < rows; k++) {    /* (the seam's two copies share one normal) */
            cvert *va = &b->v[base + k * (n + 1)], *vb = &b->v[base + k * (n + 1) + n];
            float m[3];
            v3(m, va->n[0] + vb->n[0], va->n[1] + vb->n[1], va->n[2] + vb->n[2]);
            norm3(m);
            memcpy(va->n, m, 12), memcpy(vb->n, m, 12);
        }
        {   /* the cap: a slab wider than the neck, its own outline, tilted, darker; domed on top */
            float cr = rad[KMAX - 2] * (1.25f + 0.35f * hashf(seed, 7)), sx = 1.0f + 0.4f * hashf(seed, 8), tilt = 0.12f * (hashf(seed, 9) - 0.5f);
            float th = 1.2f + 1.4f * hashf(seed, 10), yb = ys[KMAX - 1] - 0.4f, ccx = cx[KMAX - 1], ccz = cz[KMAX - 1];
            float calb[3] = { 0.58f + 0.1f * hashf(seed, 11), 0.42f + 0.06f * hashf(seed, 12), 0.34f }, cs = cosf(s1), sn = sinf(s1);
            int cb0 = b->nv, f2 = b->ni, r2, m2 = lod == GC_LOD_NEAR ? 6 : 5, apex;
            static const float ring[3][2] = { { 0.70f, 0.0f }, { 1.0f, 0.45f }, { 0.80f, 0.85f } };  /* (radius, height) */
            for (r2 = 0; r2 < 3; r2++)
                for (j = 0; j <= m2; j++) {
                    float a = j * 2 * CG_PI / m2, wob = 1 + 0.15f * cosf(3 * a + s2), lx = cosf(a) * cr * sx * wob * ring[r2][0];
                    float lz = sinf(a) * cr * wob * ring[r2][0], p[3], nm[3];
                    v3(p, ccx + lx * cs - lz * sn, yb + th * ring[r2][1] + tilt * lx, ccz + lx * sn + lz * cs);
                    v3(nm, cosf(a), r2 == 0 ? -0.6f : r2 == 1 ? 0.2f : 0.8f, sinf(a));
                    norm3(nm);
                    cv(b, p, nm, calb, (float)j / m2 * 0.6f, -p[1] / 48.0f);
                }
            for (r2 = 0; r2 < 2; r2++)
                for (j = 0; j < m2; j++) {
                    int a0 = cb0 + r2 * (m2 + 1) + j, a1 = a0 + m2 + 1;
                    ctri(b, a0, a1, a1 + 1);
                    ctri(b, a0, a1 + 1, a0 + 1);
                }
            {
                float p[3], up[3] = { 0, 1, 0 };
                v3(p, ccx, yb + th * 1.05f, ccz);
                apex = cv(b, p, up, calb, 0.3f, -p[1] / 48.0f);
                for (j = 0; j < m2; j++)
                    ctri(b, cb0 + 2 * (m2 + 1) + j, apex, cb0 + 2 * (m2 + 1) + j + 1);
            }
            c_orient(b, f2);
            c_smooth(b, cb0);
        }
        if (lod == GC_LOD_NEAR)
            occ_end();
    }
}

void hoodoos_build(void)
{
    /* on the wide floor either side of the river (the craft threads them about 2 m left of the middle): heights,
     * girths and colours of their own */
    static const float spot[][4] = {    /* along, left, height, radius */
        { -52, 22, 17, 3.0f }, { -36, -22, 26, 3.8f }, { -8, -19, 21, 2.8f }, { 6, 19, 29, 3.6f },
        { 24, -28, 14, 3.2f }, { 34, 26, 22, 2.9f }, { 62, -22, 18, 3.4f },
    };
    static const float tints[][3] = { { 1.0f, 1.0f, 1.0f }, { 1.04f, 0.92f, 0.86f }, { 1.0f, 1.04f, 1.08f },
                                      { 1.06f, 0.86f, 0.78f }, { 0.98f, 0.98f, 1.0f }, { 1.05f, 0.95f, 0.9f },
                                      { 1.02f, 0.9f, 0.84f } };
    int k;
    for (k = 0; k < (int)(sizeof spot / sizeof spot[0]); k++) {
        float p[3];
        at_river(GC_S_HOODOO, spot[k][0], spot[k][1], 0, p);
        hoodoo(p[0], p[2], spot[k][2], spot[k][3], 1700u + (uint32_t)k * 13u, tints[k]);
    }
}

/* ---- The railway: its track along the benches, the trestle over the gorge ------------------------------------ */
static float ground_under(const float *p) { return height_at(p[0], p[2]); }

/* the track's way at its point i: from its neighbours, level */
static void track_side(int i, float *side)
{
    int i0 = i > 0 ? i - 1 : 0, i1 = i + 1 < ntrack ? i + 1 : ntrack - 1;
    float d[3];
    v3(d, track[i1][0] - track[i0][0], 0, track[i1][2] - track[i0][2]);
    norm3(d);
    v3(side, -d[2], 0, d[0]);
}

/* The land's mesh at a level of detail under (x, z): its highest triangle there (the canyon's strip and the core's
 * chunks), else the heightfield */
static float lod_ground(int lod, float x, float z)
{
    float best = -1e9f;
    int i, t;
    for (i = 0; i < nbatches; i++) {
        const cbatch *b = &batches[i];
        if (b->cell >= RING0 || (b->mat != GC_M_GROUND && b->mat != GC_M_ROCK) || (b->lod != lod && b->lod != GC_LOD_ALL))
            continue;
        for (t = 0; t + 2 < b->ni; t += 3) {
            const float *p0 = b->v[b->ix[t]].p, *p1 = b->v[b->ix[t + 1]].p, *p2 = b->v[b->ix[t + 2]].p;
            float d, u, w, y;
            if ((x < p0[0] && x < p1[0] && x < p2[0]) || (x > p0[0] && x > p1[0] && x > p2[0]) ||
                (z < p0[2] && z < p1[2] && z < p2[2]) || (z > p0[2] && z > p1[2] && z > p2[2]))
                continue;
            d = (p1[2] - p2[2]) * (p0[0] - p2[0]) + (p2[0] - p1[0]) * (p0[2] - p2[2]);
            if (fabsf(d) < 1e-9f)
                continue;
            u = ((p1[2] - p2[2]) * (x - p2[0]) + (p2[0] - p1[0]) * (z - p2[2])) / d;
            w = ((p2[2] - p0[2]) * (x - p2[0]) + (p0[0] - p2[0]) * (z - p2[2])) / d;
            if (u < -1e-4f || w < -1e-4f || u + w > 1 + 1e-4f)
                continue;
            y = u * p0[1] + w * p1[1] + (1 - u - w) * p2[1];
            best = fmaxf(best, y);
        }
    }
    return best > -1e8f ? best : height_at(x, z);
}

static int trestle_first = -1, trestle_last = -1;  /* the track's points the trestle's deck carries (trestle_build) */

/* The ties and rails: a ribbon over the bed, a quad every 8 m near (the texture's six ties), every 32 m far (the
 * same picture drawn out: the rails and the ballast's line), so the track is there wherever the bench is and the
 * train never runs on bare ground. Each level's ribbon lies on that level's mesh (never under it), with a bank of
 * the bench's ground down each side where the mesh falls away from the bed (the trestle's ends, so its deck meets
 * the ground); none on the trestle's deck. Built after the meshes. */
void track_build(void)
{
    float uv[4];
    int k, lod;
    wood_uv(WD_TIES, uv);
    for (lod = GC_LOD_NEAR; lod <= GC_LOD_FAR; lod++) {
        int step = lod == GC_LOD_NEAR ? 2 : 8;
        for (k = 0; k + step < ntrack; k += step) {
            float *a = track[k], *c = track[k + step], p[4][3], up[3] = { 0, 1, 0 }, sa[3], sc[3];
            cbatch *b = cb_get(canyon_cell(0.5f * (a[0] + c[0]), 0.5f * (a[2] + c[2])), GC_M_WOOD, lod);
            int j, v0, mid = k + step / 2, deck = mid >= trestle_first && mid <= trestle_last;
            /* each end's own side (from its neighbours) so the ribbon bends without gaps */
            track_side(k, sa);
            track_side(k + step, sc);
            for (j = 0; j < 3; j++) {
                p[0][j] = a[j] - sa[j] * 1.35f, p[1][j] = a[j] + sa[j] * 1.35f;
                p[2][j] = c[j] + sc[j] * 1.35f, p[3][j] = c[j] - sc[j] * 1.35f;
            }
            for (j = 0; j < 4; j++) {
                p[j][1] += 0.18f;
                if (!deck)
                    p[j][1] = fmaxf(p[j][1], lod_ground(lod, p[j][0], p[j][2]) + 0.12f);
            }
            v0 = cv(b, p[0], up, WHITE, uv[0], uv[1]);
            cv(b, p[1], up, WHITE, uv[2], uv[1]);
            cv(b, p[2], up, WHITE, uv[2], uv[3]);
            cv(b, p[3], up, WHITE, uv[0], uv[3]);
            {
                float e1[3], e2[3], n[3];
                int m;
                for (m = 0; m < 3; m++)
                    e1[m] = p[1][m] - p[0][m], e2[m] = p[2][m] - p[0][m];
                cross3(n, e1, e2);
                if (n[1] > 0) {
                    ctri(b, v0, v0 + 1, v0 + 2);
                    ctri(b, v0, v0 + 2, v0 + 3);
                } else {
                    ctri(b, v0, v0 + 2, v0 + 1);
                    ctri(b, v0, v0 + 3, v0 + 2);
                }
            }
            if (deck)
                continue;
            for (j = 0; j < 2; j++) {   /* a bank of fill each side where the mesh falls away: left (p3 p0), right (p1 p2) */
                const float *e0 = p[j ? 1 : 0], *e1 = p[j ? 2 : 3];
                float sg = j ? 1.0f : -1.0f, f0[3], f1[3], q[4][3], n[3], d1[3], d2[3], deep = 0, alb[3];
                int m, w0, gi, gj;
                const float *ends[2] = { e0, e1 }, *sides[2] = { sa, sc };
                float *feet[2] = { f0, f1 };
                cbatch *gb;
                for (m = 0; m < 2; m++) {   /* (1 in 1 down to under the mesh) */
                    float g = lod_ground(lod, ends[m][0] + sides[m][0] * sg * 0.8f, ends[m][2] + sides[m][2] * sg * 0.8f);
                    float drop = clampf(ends[m][1] - g + 0.3f, 0.6f, 4.0f);
                    deep = fmaxf(deep, drop);
                    v3(feet[m], ends[m][0] + sides[m][0] * sg * drop, ends[m][1] - drop, ends[m][2] + sides[m][2] * sg * drop);
                }
                if (deep < 1.2f)            /* (on the level: the ribbon on the bench is all there is) */
                    continue;
                gb = cb_get(canyon_cell(0.5f * (a[0] + c[0]), 0.5f * (a[2] + c[2])), GC_M_GROUND, lod);
                memcpy(q[0], f0, 12), memcpy(q[1], f1, 12), memcpy(q[2], e1, 12), memcpy(q[3], e0, 12);
                for (m = 0; m < 3; m++)
                    d1[m] = q[1][m] - q[0][m], d2[m] = q[3][m] - q[0][m];
                cross3(n, d1, d2);
                norm3(n);
                if (n[0] * sa[0] * sg + n[2] * sa[2] * sg < 0)
                    n[0] = -n[0], n[1] = -n[1], n[2] = -n[2];
                gi = (int)((e0[0] + GC_HALF) / GC_STEP + 0.5f), gj = (int)((e0[2] + GC_HALF) / GC_STEP + 0.5f);
                gi = gi < 0 ? 0 : gi >= GC_GRID ? GC_GRID - 1 : gi;
                gj = gj < 0 ? 0 : gj >= GC_GRID ? GC_GRID - 1 : gj;
                ground_albedo(gi, gj, alb);     /* (the bench's own ground: the bank is of it) */
                w0 = cv(gb, q[0], n, alb, q[0][0] / 24.0f, q[0][2] / 24.0f);
                for (m = 1; m < 4; m++)
                    cv(gb, q[m], n, alb, q[m][0] / 24.0f, q[m][2] / 24.0f);
                {
                    float e[3], f[3], fn[3];
                    for (m = 0; m < 3; m++)
                        e[m] = q[1][m] - q[0][m], f[m] = q[2][m] - q[0][m];
                    cross3(fn, e, f);
                    if (dot3(fn, n) > 0) {
                        ctri(gb, w0, w0 + 1, w0 + 2);
                        ctri(gb, w0, w0 + 2, w0 + 3);
                    } else {
                        ctri(gb, w0, w0 + 2, w0 + 1);
                        ctri(gb, w0, w0 + 3, w0 + 2);
                    }
                }
            }
        }
    }
}

/* Where the flight crosses under the track between its points first and last: a fractional track index, or -1 */
static float flight_crossing(float (*tr)[3], int first, int last)
{
    float t, prev[3] = { 0, 0, 0 }, at = -1, sp;
    int have = 0, k;
    for (t = 0; t <= GC_FRAMES / GC_FPS; t += 0.02f) {
        float p[3], f[3], u[3];
        gc_plane_at(t, p, f, u, &sp);
        for (k = first; have && k < last; k++) {
            float rx = p[0] - prev[0], rz = p[2] - prev[2], sx = tr[k + 1][0] - tr[k][0], sz = tr[k + 1][2] - tr[k][2];
            float qx = tr[k][0] - prev[0], qz = tr[k][2] - prev[2], den = rx * sz - rz * sx, ta, tb;
            if (fabsf(den) < 1e-9f)
                continue;
            ta = (qx * sz - qz * sx) / den;
            tb = (qx * rz - qz * rx) / den;
            if (ta >= 0 && ta < 1 && tb >= 0 && tb < 1 && lerpf(prev[1], p[1], ta) < tr[k][1])
                at = (float)k + tb;
        }
        memcpy(prev, p, 12);
        have = 1;
    }
    return at;
}

/* The trestle: bents every 8 m with lattices between them, a deck of stringers; over the river's channel, where
 * the flight crosses under it, a span with no bents (a Howe truss under the deck between the bents either side),
 * the craft flying through the gap: a bent there would stand in its way. */
#define TRESTLE_OPEN 13.0f              /* no bent nearer the flight's crossing than this, along the track (m) */
#define TRUSS_DEPTH 4.4f                /* the truss under the deck's stringers (m) */

void trestle_build(float (*tr)[3], int n)
{
    int k, first = -1, last = -1, nb = 0, j, nopen = 0;
    float bents[40][2][2][3];           /* [bent][left/right][bottom/top] */
    uint8_t open_[40];                  /* 1: no bent here (in the truss's span) */
    float lat[4], dk[4], cross;
    wood_uv(WD_DECK, dk);
    /* the span: where the ground falls away under the track */
    for (k = 0; k < n; k++)
        if (ground_under(tr[k]) < tr[k][1] - 3.0f) {
            if (first < 0)
                first = k;
            last = k;
        }
    if (first < 0) {
        printf("canyongen: no trestle: the track never leaves the ground\n");
        return;
    }
    first = first > 1 ? first - 1 : 0;
    last = last + 1 < n ? last + 1 : n - 1;
    trestle_first = first, trestle_last = last;
    cross = flight_crossing(tr, first, last);
    /* a bent every 2 track steps (8 m), its legs splayed */
    for (k = first; k <= last && nb < 40; k += 2) {
        float *t = tr[k], d[3], s[3], gl, gr, top = t[1] - 1.7f;
        int k0 = k > 0 ? k - 1 : k, k1 = k + 1 < n ? k + 1 : k;
        open_[nb] = cross >= 0 && fabsf((float)k - cross) * GC_TRACK_STEP < TRESTLE_OPEN && k > first && k < last;
        nopen += open_[nb];
        v3(d, tr[k1][0] - tr[k0][0], 0, tr[k1][2] - tr[k0][2]);
        norm3(d);
        v3(s, -d[2], 0, d[0]);
        for (j = 0; j < 2; j++) {
            float sg = j ? 1.0f : -1.0f, p[3], h, spread;
            v3(p, t[0] + s[0] * sg * 1.6f, 0, t[2] + s[2] * sg * 1.6f);
            h = ground_under(p);
            spread = 1.6f + 0.16f * (top - h);
            v3(bents[nb][j][0], t[0] + s[0] * sg * spread, 0, t[2] + s[2] * sg * spread);
            bents[nb][j][0][1] = ground_under(bents[nb][j][0]) - 0.8f;
            v3(bents[nb][j][1], t[0] + s[0] * sg * 1.6f, top, t[2] + s[2] * sg * 1.6f);
        }
        gl = bents[nb][0][0][1], gr = bents[nb][1][0][1];
        (void)gl, (void)gr;
        nb++;
    }
    /* the lattices: each bent's face, and each bay's two sides (v by height: girts level all along) */
    for (k = 0; k < nb; k++) {
        float uv[4] = { 0, 0, 1, 1 }, *bl = bents[k][0][0], *br = bents[k][1][0], *tr_ = bents[k][1][1], *tl = bents[k][0][1];
        gc_quad *q;
        if (open_[k] || tl[1] - fmaxf(bl[1], br[1]) < 1.0f)
            continue;
        q = quad_add(bl, br, tr_, tl, uv, GC_T_LATTICE, WHITE);
        q->uv[0][1] = -bl[1] / 6.0f, q->uv[1][1] = -br[1] / 6.0f, q->uv[2][1] = -tr_[1] / 6.0f, q->uv[3][1] = -tl[1] / 6.0f;
        q->uv[0][0] = q->uv[3][0] = 0, q->uv[1][0] = q->uv[2][0] = 1;
    }
    for (k = 0; k + 1 < nb; k++)
        for (j = 0; j < 2; j++) {
            float uv[4] = { 0, 0, 1, 1 }, *b0 = bents[k][j][0], *b1 = bents[k + 1][j][0], *t1 = bents[k + 1][j][1], *t0 = bents[k][j][1];
            gc_quad *q;
            if (open_[k] || open_[k + 1]) {     /* the truss's side over this bay: its panels 4 m, chords top and bottom */
                float u2[4] = { 0, 0, 2, 1.07f }, c0[3], c1[3];
                v3(c0, t0[0], t0[1] - TRUSS_DEPTH, t0[2]);
                v3(c1, t1[0], t1[1] - TRUSS_DEPTH, t1[2]);
                quad_add(c0, c1, t1, t0, u2, GC_T_LATTICE, WHITE);
                continue;
            }
            q = quad_add(b0, b1, t1, t0, uv, GC_T_LATTICE, WHITE);
            q->uv[0][1] = -b0[1] / 6.0f, q->uv[1][1] = -b1[1] / 6.0f, q->uv[2][1] = -t1[1] / 6.0f, q->uv[3][1] = -t0[1] / 6.0f;
        }
    (void)lat;
    /* the deck: a box of stringers along the span under the track (opaque, casts a shadow) */
    occ_begin();
    for (k = first; k < last; k++) {
        float *a = tr[k], *c = tr[k + 1], d[3], s[3], p[8][3];
        cbatch *b = cb_get(canyon_cell(a[0], a[2]), GC_M_WOOD, GC_LOD_ALL);
        int m;
        v3(d, c[0] - a[0], 0, c[2] - a[2]);
        norm3(d);
        v3(s, -d[2], 0, d[0]);
        for (m = 0; m < 2; m++) {
            float *e = m ? c : a, sg;
            int q;
            for (q = 0; q < 2; q++) {
                sg = q ? 1.0f : -1.0f;
                v3(p[m * 4 + q * 2], e[0] + s[0] * sg * 1.7f, e[1] + 0.05f, e[2] + s[2] * sg * 1.7f);
                v3(p[m * 4 + q * 2 + 1], e[0] + s[0] * sg * 1.7f, e[1] - 1.75f, e[2] + s[2] * sg * 1.7f);
            }
        }
        /* sides (outer faces), the underside, the top (its planks under the ties: either side of them the deck was
         * open, the river showing through from above) */
        {
            int from = b->ni, j2;
            cquad_r(b, p[1], p[5], p[4], p[0], dk, WHITE);      /* left */
            cquad_r(b, p[7], p[3], p[2], p[6], dk, WHITE);      /* right */
            cquad_r(b, p[3], p[7], p[5], p[1], dk, WHITE);      /* under */
            cquad_r(b, p[0], p[4], p[6], p[2], dk, WHITE);      /* top */
            /* outward: the sides away from the track's middle, the underside down, the top up */
            for (j2 = from; j2 < b->ni; j2 += 3) {
                cvert *v0 = &b->v[b->ix[j2]], *v1 = &b->v[b->ix[j2 + 1]], *v2 = &b->v[b->ix[j2 + 2]];
                float e1[3], e2[3], nn[3], mid[3], out[3];
                int z;
                for (z = 0; z < 3; z++) {
                    e1[z] = v1->p[z] - v0->p[z], e2[z] = v2->p[z] - v0->p[z];
                    mid[z] = (v0->p[z] + v1->p[z] + v2->p[z]) / 3;
                    out[z] = mid[z] - 0.5f * (a[z] + c[z]);
                }
                out[1] = mid[1] - (a[1] - 0.85f);
                cross3(nn, e1, e2);
                if (dot3(nn, out) < 0) {
                    uint16_t t = b->ix[j2 + 1];
                    b->ix[j2 + 1] = b->ix[j2 + 2];
                    b->ix[j2 + 2] = t;
                }
                norm3(nn);
                if (dot3(nn, out) < 0)
                    nn[0] = -nn[0], nn[1] = -nn[1], nn[2] = -nn[2];
                memcpy(v0->n, nn, 12), memcpy(v1->n, nn, 12), memcpy(v2->n, nn, 12);
            }
        }
    }
    occ_end();
    printf("canyongen: the trestle: %d bents, %d m; the flight crosses under it at track point %.1f, a truss over %d m "
           "there (%d bents left out)\n", nb - nopen, (last - first) * (int)GC_TRACK_STEP, cross, (nopen + 1) * 8, nopen);
}

/* ---- The ranch on the floodplain ---------------------------------------------------------------------------------- */
static void house(float x, float z, float yaw, float w, float d, float h, int wall, int roof_kind, int front)
{
    cbatch *b = cb_get_part(canyon_cell(x, z), GC_M_WOOD, GC_LOD_ALL, GC_BF_SOUTH | GC_BF_NORTH);
    float y = height_at(x, z) - 0.3f, lo[3], hi[3], uv[4], rf[4], cs = cosf(yaw), sn = sinf(yaw);
    int from = b->ni, us0, us1;
    occ_begin();
    wood_uv(wall, uv);
    v3(lo, x - w / 2, y, z - d / 2), v3(hi, x + w / 2, y + h, z + d / 2);
    s_box(b, lo, hi, 0x3F ^ 4 ^ 8, yaw, WHITE, uv);
    /* a gable roof along x (its ridge), overhanging */
    wood_uv(roof_kind, rf);
    {
        float rise = d * 0.32f, o = 0.5f, p[6][3], L[6][3];
        int k;
        v3(L[0], -w / 2 - o, h, -d / 2 - o), v3(L[1], w / 2 + o, h, -d / 2 - o), v3(L[2], w / 2 + o, h + rise, 0);
        v3(L[3], -w / 2 - o, h + rise, 0), v3(L[4], w / 2 + o, h, d / 2 + o), v3(L[5], -w / 2 - o, h, d / 2 + o);
        for (k = 0; k < 6; k++)
            v3(p[k], x + L[k][0] * cs - L[k][2] * sn, y + L[k][1], z + L[k][0] * sn + L[k][2] * cs);
        cquad_r(b, p[0], p[1], p[2], p[3], rf, WHITE);
        cquad_r(b, p[4], p[5], p[3], p[2], rf, WHITE);
        us0 = b->ni;                    /* its underside (the eaves seen from below), facing down */
        cquad_r(b, p[0], p[1], p[2], p[3], rf, WHITE);
        cquad_r(b, p[4], p[5], p[3], p[2], rf, WHITE);
        for (k = us0; k + 2 < b->ni; k += 3) {
            float e1[3], e2[3], nn[3];
            int j;
            for (j = 0; j < 3; j++)
                e1[j] = b->v[b->ix[k + 1]].p[j] - b->v[b->ix[k]].p[j], e2[j] = b->v[b->ix[k + 2]].p[j] - b->v[b->ix[k]].p[j];
            cross3(nn, e1, e2);
            if (nn[1] > 0) {
                uint16_t t = b->ix[k + 1];
                b->ix[k + 1] = b->ix[k + 2];
                b->ix[k + 2] = t;
                nn[0] = -nn[0], nn[1] = -nn[1], nn[2] = -nn[2];
            }
            norm3(nn);
            for (j = 0; j < 3; j++)
                memcpy(b->v[b->ix[k + j]].n, nn, 12);
        }
        us1 = b->ni;
        /* the gables' triangles */
        {
            float g[3][3], gu[3][2] = { { uv[0], uv[3] }, { uv[2], uv[3] }, { 0.5f * (uv[0] + uv[2]), uv[1] } };
            int s2;
            for (s2 = 0; s2 < 2; s2++) {
                float sx = s2 ? w / 2 : -w / 2, G2[3][3];
                int a0, a1, a2;
                float nn[3] = { s2 ? cs : -cs, 0, s2 ? sn : -sn };
                v3(G2[0], sx, h, -d / 2), v3(G2[1], sx, h, d / 2), v3(G2[2], sx, h + rise, 0);
                for (k = 0; k < 3; k++)
                    v3(g[k], x + G2[k][0] * cs - G2[k][2] * sn, y + G2[k][1], z + G2[k][0] * sn + G2[k][2] * cs);
                a0 = cv(b, g[0], nn, WHITE, gu[0][0], gu[0][1]);
                a1 = cv(b, g[1], nn, WHITE, gu[1][0], gu[1][1]);
                a2 = cv(b, g[2], nn, WHITE, gu[2][0], gu[2][1]);
                ctri(b, a0, a1, a2);
            }
        }
    }
    {   /* the walls, roof and gables: each triangle out from the building's middle, its normal its own */
        float mid[3];
        int j2;
        v3(mid, x, y + h * 0.5f, z);
        for (j2 = from; j2 < b->ni; j2 += 3) {
            cvert *v0 = &b->v[b->ix[j2]], *v1 = &b->v[b->ix[j2 + 1]], *v2 = &b->v[b->ix[j2 + 2]];
            float e1[3], e2[3], nn[3], c[3];
            int z2;
            if (j2 >= us0 && j2 < us1)
                continue;
            for (z2 = 0; z2 < 3; z2++)
                e1[z2] = v1->p[z2] - v0->p[z2], e2[z2] = v2->p[z2] - v0->p[z2],
                c[z2] = (v0->p[z2] + v1->p[z2] + v2->p[z2]) / 3 - mid[z2];
            cross3(nn, e1, e2);
            if (dot3(nn, c) < 0) {
                uint16_t t = b->ix[j2 + 1];
                b->ix[j2 + 1] = b->ix[j2 + 2];
                b->ix[j2 + 2] = t;
                nn[0] = -nn[0], nn[1] = -nn[1], nn[2] = -nn[2];
            }
            norm3(nn);
            memcpy(v0->n, nn, 12), memcpy(v1->n, nn, 12), memcpy(v2->n, nn, 12);
        }
    }
    if (front >= 0) {                   /* a false front over the +x end (the street side) */
        float fw = d + 0.6f, fh = h + d * 0.32f + 1.6f, fu[4], p[4][3], L[4][3];
        int k;
        wood_uv(front, fu);
        v3(L[0], w / 2 + 0.15f, 0, fw / 2), v3(L[1], w / 2 + 0.15f, 0, -fw / 2), v3(L[2], w / 2 + 0.15f, fh, -fw / 2);
        v3(L[3], w / 2 + 0.15f, fh, fw / 2);
        for (k = 0; k < 4; k++)
            v3(p[k], x + L[k][0] * cs - L[k][2] * sn, y + L[k][1], z + L[k][0] * sn + L[k][2] * cs);
        cquad_r(b, p[0], p[1], p[2], p[3], fu, WHITE);
        cquad_r(b, p[1], p[0], p[3], p[2], fu, WHITE);
    }
    occ_end();
}

static void windmill(float x, float z, float face)
{
    float y = height_at(x, z) - 0.2f, H = 9.0f, uv[4] = { 0, 0, 1, 1 }, p[4][3];
    int k;
    /* the tower: four tapering lattice faces */
    for (k = 0; k < 4; k++) {
        float a0 = k * CG_PI / 2 + CG_PI / 4, a1 = a0 + CG_PI / 2, rb = 1.9f, rt = 0.45f;
        gc_quad *q;
        v3(p[0], x + cosf(a0) * rb, y, z + sinf(a0) * rb);
        v3(p[1], x + cosf(a1) * rb, y, z + sinf(a1) * rb);
        v3(p[2], x + cosf(a1) * rt, y + H, z + sinf(a1) * rt);
        v3(p[3], x + cosf(a0) * rt, y + H, z + sinf(a0) * rt);
        q = quad_add(p[0], p[1], p[2], p[3], uv, GC_T_LATTICE, WHITE);
        q->uv[0][1] = q->uv[1][1] = 0, q->uv[2][1] = q->uv[3][1] = -H / 3.0f;
        q->uv[0][0] = q->uv[3][0] = 0, q->uv[1][0] = q->uv[2][0] = 0.6f;
    }
    /* the tail vane behind the wheel */
    {
        float vu[4], fx = cosf(face), fz = sinf(face);
        props_uv(PR_VANE, vu);
        v3(p[0], x - fx * 3.6f, y + H - 0.4f, z - fz * 3.6f);
        v3(p[1], x + fx * 0.2f, y + H - 0.4f, z + fz * 0.2f);
        v3(p[2], x + fx * 0.2f, y + H + 1.6f, z + fz * 0.2f);
        v3(p[3], x - fx * 3.6f, y + H + 1.6f, z - fz * 3.6f);
        quad_add(p[0], p[1], p[2], p[3], vu, GC_T_PROPS, WHITE);
        mill_hub[0] = x + fx * 0.6f, mill_hub[1] = y + H + 0.5f, mill_hub[2] = z + fz * 0.6f, mill_hub[3] = face;
    }
}

static void tank(float x, float z)
{
    cbatch *b = cb_get_part(canyon_cell(x, z), GC_M_WOOD, GC_LOD_ALL, GC_BF_SOUTH | GC_BF_NORTH);
    float y = height_at(x, z) - 0.2f, uv[4], c[3] = { x, 0, z }, mt[4];
    int k, from = b->ni;
    occ_begin();
    wood_uv(WD_TANK, uv);
    s_frustum(b, c, 2.3f, 2.3f, y + 3.2f, y + 6.6f, 8, 1, WHITE, uv);     /* (its floor: it stands on legs) */
    wood_uv(WD_ROOF, mt);
    s_frustum(b, c, 2.5f, 0.2f, y + 6.6f, y + 7.8f, 8, 3, WHITE, mt);     /* (the roof's underside past the wall, its top) */
    wood_uv(WD_PLANK_GREY, uv);
    for (k = 0; k < 4; k++) {
        float a = k * CG_PI / 2 + CG_PI / 4, p0[3], p1[3];
        v3(p0, x + cosf(a) * 2.4f, y, z + sinf(a) * 2.4f);
        v3(p1, x + cosf(a) * 1.9f, y + 3.3f, z + sinf(a) * 1.9f);
        s_rod(b, p0, p1, 0.16f, 4, WHITE, uv);
    }
    c_orient(b, from);
    occ_end();
}

void ranch_build(void)
{
    /* the floodplain (north of the river) at GC_S_RANCH: a row of false fronts facing a street up from the river,
     * the ranch house and barn beside it, the windmill and tank, a corral */
    float p[3], d0[3], l0[3], o[3];
    int k;
    river_frame(GC_S_RANCH, o, d0, l0);
    {
        static const struct { float along, left, w, d, h; int wall, roof, front; } b[] = {
            { -34, 42, 9, 6.5f, 4.2f, WD_PLANK_GREY, WD_TIN, WD_FRONT0 },
            { -24, 43, 8, 6.0f, 4.0f, WD_PLANK_RED, WD_SHINGLE, WD_FRONT2 },
            { -14.5f, 42, 9, 6.5f, 4.6f, WD_PLANK_GREY, WD_TIN, WD_FRONT1 },
            { -5, 43, 8, 5.5f, 3.8f, WD_PLANK_GREY, WD_SHINGLE, WD_FRONT3 },
        };
        float yaw = atan2f(-l0[2], -l0[0]);     /* their fronts (+x) face the river (-left) */
        for (k = 0; k < 4; k++) {
            at_river(GC_S_RANCH, b[k].along, b[k].left, 0, p);
            house(p[0], p[2], yaw, b[k].w, b[k].d, b[k].h, b[k].wall, b[k].roof, b[k].front);
        }
        at_river(GC_S_RANCH, 16, 58, 0, p);
        house(p[0], p[2], yaw + CG_PI / 2, 14, 10, 5.5f, WD_BARN, WD_TIN, -1);
        at_river(GC_S_RANCH, 22, 34, 0, p);
        house(p[0], p[2], yaw, 11, 8, 3.6f, WD_ADOBE, WD_SHINGLE, -1);
        at_river(GC_S_RANCH, 34, 46, 0, p);
        windmill(p[0], p[2], yaw + 0.6f);
        at_river(GC_S_RANCH, 39, 50, 0, p);
        tank(p[0], p[2]);
    }
    /* the corral: a ring of rail fence */
    {
        float c[3], fu[4], rad = 12.0f;
        props_uv(PR_FENCE, fu);
        at_river(GC_S_RANCH, 4, 76, 0, c);
        for (k = 0; k < 16; k++) {
            float a0 = k * 2 * CG_PI / 16, a1 = (k + 1) * 2 * CG_PI / 16, q[4][3];
            v3(q[0], c[0] + cosf(a0) * rad, 0, c[2] + sinf(a0) * rad);
            v3(q[1], c[0] + cosf(a1) * rad, 0, c[2] + sinf(a1) * rad);
            q[0][1] = height_at(q[0][0], q[0][2]) - 0.1f, q[1][1] = height_at(q[1][0], q[1][2]) - 0.1f;
            v3(q[2], q[1][0], q[1][1] + 1.7f, q[1][2]);
            v3(q[3], q[0][0], q[0][1] + 1.7f, q[0][2]);
            quad_add(q[0], q[1], q[2], q[3], fu, GC_T_PROPS, WHITE);
        }
    }
}

/* the ranch's yard: bare earth where the buildings stand (before the meshes) */
int ranch_yard(float x, float z)
{
    float o[3], d0[3], l0[3], rx, rz, along, left;
    river_frame(GC_S_RANCH, o, d0, l0);
    rx = x - o[0], rz = z - o[2];
    along = rx * d0[0] + rz * d0[2], left = rx * l0[0] + rz * l0[2];
    return (along > -44 && along < 48 && left > 26 && left < 66) || (fabsf(along - 4) < 15 && fabsf(left - 76) < 15) ||
           (fabsf(along + 18) < 5 && left > 14 && left < 30);
}
