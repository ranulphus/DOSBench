/* gtmodel.c - the models GTOWN's test builds each frame where they are (gt.h, gtown.h's gt_model): the toy
 * vehicles (a car, a bus, a van, a little truck, near and far, and their wheel), the trees and people drawn by
 * distance (a smooth model near, a plainer one further: past that the test's billboards), the windmill's sails;
 * and the instances (trees, people) the town and the farmland place.
 *
 * The vehicles after Fifth Wheel's lorry and Pilot Islands' models: rounded lofted bodies (smooth normals across
 * them), a glasshouse whose windows have their pillars and frames in the vehicle atlas, bumpers, lamps, number
 * plates, a grille, dark wheel arches; big wheels with bright hubs. Colours: alpha 1 the paint, 2 a lamp's own
 * colour, 3 the second paint (trousers), 4 hair, else as they are (lit by the test). */
#include "gt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gt_inst *insts;
int ninsts;
static int capi;

gt_inst *inst_add(int kind, float x, float y, float z, float size, uint32_t rgb)
{
    gt_inst *in;
    if (ninsts >= capi) {
        capi = capi ? capi * 2 : 256;
        insts = (gt_inst *)realloc(insts, (size_t)capi * sizeof *insts);
    }
    in = &insts[ninsts++];
    memset(in, 0, sizeof *in);
    v3(in->pos, x, y, z);
    in->size = size;
    in->kind = (uint8_t)kind;
    in->rgb[0] = (uint8_t)(rgb >> 16), in->rgb[1] = (uint8_t)(rgb >> 8), in->rgb[2] = (uint8_t)rgb;
    in->rgb2[0] = 0x4A, in->rgb2[1] = 0x5A, in->rgb2[2] = 0x8A;
    return in;
}

void inst_occluder(const gt_inst *in)
{
    float c[3], s = in->size * ((in->flags & GT_INF_FAR) ? 0.8f : 1.0f);
    switch (in->kind) {
    case GT_IN_LOLLY: v3(c, in->pos[0], in->pos[1] + 2.9f * s, in->pos[2]); occ_blob(c, 1.40f * s, 1.50f * s); break;
    case GT_IN_CONE: v3(c, in->pos[0], in->pos[1] + 2.5f * s, in->pos[2]); occ_blob(c, 1.05f * s, 2.2f * s); break;
    case GT_IN_OAK: v3(c, in->pos[0], in->pos[1] + 3.3f * s, in->pos[2]); occ_blob(c, 2.0f * s, 1.7f * s); break;
    default: break;
    }
}

/* ---- Pieces ------------------------------------------------------------------------------------------------ */
static void vquad(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, int what,
                  uint32_t rgb, uint8_t alpha)
{
    float uv[4];
    int first = b->nv;
    veh_uv(what, uv);
    gquad_r(b, p0, p1, p2, p3, uv, rgb);
    g_alpha(b, first, alpha);
}

/* a flat rectangle facing +x (front) or -x at x, from (y0, z0) to (y1, z1): seen from outside its u runs to the
 * viewer's right */
static void face_x(gbatch *b, float x, float y0, float y1, float z0, float z1, int front, int what, uint32_t rgb,
                   uint8_t alpha)
{
    float p[4][3];
    if (front) {                        /* seen from +x: +z on the left */
        v3(p[0], x, y0, z1); v3(p[1], x, y0, z0); v3(p[2], x, y1, z0); v3(p[3], x, y1, z1);
    } else {
        v3(p[0], x, y0, z0); v3(p[1], x, y0, z1); v3(p[2], x, y1, z1); v3(p[3], x, y1, z0);
    }
    vquad(b, p[0], p[1], p[2], p[3], what, rgb, alpha);
}

/* the same facing +z (right side) or -z at z, from (x0, y0) to (x1, y1) */
static void face_z(gbatch *b, float z, float x0, float x1, float y0, float y1, int right, int what, uint32_t rgb,
                   uint8_t alpha)
{
    float p[4][3];
    if (right) {                        /* seen from +z: +x on the right */
        v3(p[0], x0, y0, z); v3(p[1], x1, y0, z); v3(p[2], x1, y1, z); v3(p[3], x0, y1, z);
    } else {
        v3(p[0], x1, y0, z); v3(p[1], x0, y0, z); v3(p[2], x0, y1, z); v3(p[3], x1, y1, z);
    }
    vquad(b, p[0], p[1], p[2], p[3], what, rgb, alpha);
}

/* a dark wheel arch on both sides: a half disc round the wheel at x, its middle cy, radius r, on the sides at +-z */
static void arches(gbatch *b, float x, float cy, float r, float z, int n)
{
    float dark[4], c[3], nm[3];
    int s, k;
    veh_uv(VH_DARK, dark);
    for (s = -1; s <= 1; s += 2) {
        int f;
        v3(nm, 0, 0, (float)s);
        v3(c, x, cy, s * z);
        f = gv(b, c, nm, 0xFFFFFFu, 0.5f * (dark[0] + dark[2]), 0.5f * (dark[1] + dark[3]));
        for (k = 0; k <= n; k++) {
            float a = (10 + 160.0f * k / n) * GT_PI / 180, p[3];
            v3(p, x + r * cosf(a), cy + r * sinf(a), s * z);
            gv(b, p, nm, 0xFFFFFFu, dark[0] + (dark[2] - dark[0]) * k / n, dark[1]);
        }
        for (k = 0; k < n; k++)
            if (s > 0)
                gtri(b, f, f + 1 + k, f + 2 + k);
            else
                gtri(b, f, f + 2 + k, f + 1 + k);
        g_alpha(b, f, 255);
    }
}

static void bumper(gbatch *b, float x0, float x1, float y0, float y1, float hz, int front)
{
    float lo[3], hi[3], uv[4];
    int first = b->nv;
    veh_uv(VH_CHROME, uv);
    v3(lo, x0, y0, -hz);
    v3(hi, x1, y1, hz);
    g_box(b, lo, hi, (front ? 2 : 1) | 8 | 16 | 32, 0xE4E8EEu, uv);
    g_alpha(b, first, 255);
}

static void lamps(gbatch *b, float x, float y0, float y1, float zi, float zo, int front)
{
    int s;
    for (s = -1; s <= 1; s += 2) {
        float z0 = s < 0 ? -zo : zi, z1 = s < 0 ? -zi : zo;
        face_x(b, x, y0, y1, z0, z1, front, front ? VH_HEADLAMP : VH_TAILLAMP, front ? 0xFFF6DAu : 0xF84838u, 2);
    }
}

/* ---- The wheel: its axle along z, its face (the hub) at +z; radius 1, half-width 0.31 (scaled) ----------- */
static void wheel(gbatch *b, int far)
{
    float hub[4], tyre[4], p[4][3];
    int n = far ? 5 : 8, k;
    veh_uv(VH_HUB, hub);
    veh_uv(VH_TYRE, tyre);
    for (k = 0; k < n && !far; k++) {
        float a0 = 2 * GT_PI * k / n, a1 = 2 * GT_PI * (k + 1) / n;
        int base = b->nv, j;
        v3(p[0], cosf(a0), sinf(a0), -0.31f);
        v3(p[1], cosf(a1), sinf(a1), -0.31f);
        v3(p[2], cosf(a1), sinf(a1), 0.31f);
        v3(p[3], cosf(a0), sinf(a0), 0.31f);
        gquad_r(b, p[0], p[1], p[2], p[3], tyre, 0xFFFFFFu);
        for (j = 0; j < 4; j++) {
            float a = (j == 0 || j == 3) ? a0 : a1;
            v3(b->v[base + j].n, cosf(a), sinf(a), 0);
        }
    }
    {
        int f = b->nv;
        float nm[3] = { 0, 0, 1 };
        for (k = 0; k < n; k++) {
            float a = 2 * GT_PI * k / n, q[3];
            v3(q, cosf(a), sinf(a), 0.31f);
            gv(b, q, nm, 0xFFFFFFu, lerpf(hub[0], hub[2], 0.5f + 0.5f * cosf(a)), lerpf(hub[1], hub[3], 0.5f - 0.5f * sinf(a)));
        }
        for (k = 1; k + 1 < n; k++)
            gtri(b, f, f + k, f + k + 1);
    }
    g_alpha(b, 0, 255);
}

static void paint_bands(float uvr[][4], uint32_t *col, uint8_t *al, int n)
{
    float white[4];
    int k;
    veh_uv(VH_WHITE, white);
    for (k = 0; k < n; k++) {
        memcpy(uvr[k], white, sizeof white);
        col[k] = 0xFFFFFFu;
        al[k] = 1;
    }
}

/* the glasshouse: a trapezoid prism from its foot (x0..x1 at yb, half width wb) to its top (t0..t1 at yt, wt),
 * its sides split at the middle pillar; the roof a little rounded slab in the paint */
static void glasshouse(gbatch *b, float x0, float x1, float yb, float wb, float t0, float t1, float yt, float wt,
                       int far, int side_glass)
{
    float p[8][3], mb, mt;
    int s;
    mb = lerpf(x0, x1, 0.46f), mt = lerpf(t0, t1, 0.40f);
    for (s = -1; s <= 1; s += 2) {      /* the sides: rear half, front half (each its half of the picture) */
        float a[3], bb[3], c[3], d[3], uv[4];
        int first;
        veh_uv(side_glass, uv);
        if (far) {
            v3(a, x0, yb, s * wb); v3(bb, x1, yb, s * wb); v3(c, t1, yt, s * wt); v3(d, t0, yt, s * wt);
            if (s > 0) vquad(b, a, bb, c, d, side_glass, 0xFFFFFFu, 255);
            else vquad(b, bb, a, d, c, side_glass, 0xFFFFFFu, 255);
            continue;
        }
        {
            float half[4], um = lerpf(uv[0], uv[2], 0.5f);
            /* rear half */
            v3(a, x0, yb, s * wb); v3(bb, mb, yb, s * wb); v3(c, mt, yt, s * wt); v3(d, t0, yt, s * wt);
            half[0] = uv[0], half[1] = uv[1], half[2] = um, half[3] = uv[3];
            first = b->nv;
            if (s > 0) gquad_r(b, a, bb, c, d, half, 0xFFFFFFu);
            else { float h2[4] = { um, uv[1], uv[0], uv[3] }; gquad_r(b, bb, a, d, c, h2, 0xFFFFFFu); }
            g_alpha(b, first, 255);
            /* front half */
            v3(a, mb, yb, s * wb); v3(bb, x1, yb, s * wb); v3(c, t1, yt, s * wt); v3(d, mt, yt, s * wt);
            half[0] = um, half[2] = uv[2];
            first = b->nv;
            if (s > 0) gquad_r(b, a, bb, c, d, half, 0xFFFFFFu);
            else { float h2[4] = { uv[2], uv[1], um, uv[3] }; gquad_r(b, bb, a, d, c, h2, 0xFFFFFFu); }
            g_alpha(b, first, 255);
        }
    }
    /* windscreen (seen from the front: +z on the left) and rear window */
    v3(p[0], x1, yb, wb); v3(p[1], x1, yb, -wb); v3(p[2], t1, yt, -wt); v3(p[3], t1, yt, wt);
    vquad(b, p[0], p[1], p[2], p[3], VH_WINDSCREEN, 0xFFFFFFu, 255);
    v3(p[4], x0, yb, -wb); v3(p[5], x0, yb, wb); v3(p[6], t0, yt, wt); v3(p[7], t0, yt, -wt);
    vquad(b, p[4], p[5], p[6], p[7], VH_REAR_GLASS, 0xFFFFFFu, 255);
    {   /* the roof */
        static const float prof[4][2] = { { 1, -1 }, { 0.78f, 1 }, { -0.78f, 1 }, { -1, -1 } };
        float uvr[4][4];
        uint32_t col[4];
        uint8_t al[4];
        loft_ring r[2];
        int first = b->nv;
        paint_bands(uvr, col, al, 4);
        r[0].x = t0 - 0.03f, r[0].cy = yt + 0.03f, r[0].cz = 0, r[0].hh = 0.035f, r[0].hw = wt + 0.03f;
        r[1] = r[0];
        r[1].x = t1 + 0.03f;
        g_loft(b, r, 2, prof, 4, col, al, far ? 0 : 3, (const float (*)[4])uvr);
        if (!far)
            g_smooth(b, first);
    }
}

static void wheels_at(gt_model *m, float xf, float xr, float y, float z, float r)
{
    int k;
    m->nwheels = 4;
    for (k = 0; k < 4; k++) {
        m->wheel[k][0] = k < 2 ? xf : xr;
        m->wheel[k][1] = y;
        m->wheel[k][2] = k & 1 ? z : -z;
    }
    m->wr = r;
}

/* ---- The car ----------------------------------------------------------------------------------------------- */
static void car(gt_model *mm, int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_CAR_FAR : GT_MOD_CAR), GT_M_PROPS, GT_LOD_ALL);
    gt_model *m = &mm[far ? GT_MOD_CAR_FAR : GT_MOD_CAR];
    static const float prof[6][2] = { { 1, -0.6f }, { 1, 0.45f }, { 0.80f, 1 }, { -0.80f, 1 }, { -1, 0.45f }, { -1, -0.6f } };
    float uvr[6][4];
    uint32_t col[6];
    uint8_t al[6];
    int first = b->nv;
    paint_bands(uvr, col, al, 6);
    if (!far) {
        const loft_ring rings[6] = { { -1.97f, 0.71f, 0, 0.18f, 0.70f }, { -1.87f, 0.70f, 0, 0.30f, 0.84f },
                                     { -1.56f, 0.70f, 0, 0.34f, 0.88f }, { 1.40f, 0.66f, 0, 0.32f, 0.88f },
                                     { 1.82f, 0.63f, 0, 0.25f, 0.84f }, { 1.97f, 0.62f, 0, 0.14f, 0.70f } };
        g_loft(b, rings, 6, prof, 6, col, al, 3, (const float (*)[4])uvr);
        g_smooth(b, first);
        glasshouse(b, -1.25f, 0.70f, 1.00f, 0.72f, -0.98f, 0.15f, 1.55f, 0.58f, 0, VH_SIDE_GLASS);
        arches(b, 1.18f, 0.42f, 0.50f, 0.885f, 4);
        arches(b, -1.18f, 0.42f, 0.50f, 0.885f, 4);
        bumper(b, 1.93f, 2.05f, 0.40f, 0.58f, 0.86f, 1);
        bumper(b, -2.05f, -1.93f, 0.40f, 0.58f, 0.86f, 0);
        face_x(b, 2.055f, 0.43f, 0.54f, -0.20f, 0.20f, 1, VH_PLATE_FRONT, 0xFFFFFFu, 255);
        face_x(b, -2.055f, 0.43f, 0.54f, -0.20f, 0.20f, 0, VH_PLATE_REAR, 0xFFFFFFu, 255);
        face_x(b, 1.975f, 0.58f, 0.70f, -0.30f, 0.30f, 1, VH_GRILLE, 0xFFFFFFu, 255);
        lamps(b, 1.975f, 0.59f, 0.72f, 0.36f, 0.64f, 1);
        lamps(b, -1.975f, 0.68f, 0.82f, 0.40f, 0.66f, 0);
    } else {
        const loft_ring rings[2] = { { -1.96f, 0.70f, 0, 0.32f, 0.86f }, { 1.96f, 0.66f, 0, 0.30f, 0.86f } };
        g_loft(b, rings, 2, prof, 6, col, al, 3, (const float (*)[4])uvr);
        glasshouse(b, -1.25f, 0.70f, 0.98f, 0.70f, -0.98f, 0.15f, 1.55f, 0.58f, 1, VH_SIDE_GLASS);
    }
    wheels_at(m, 1.18f, -1.18f, 0.42f, 0.84f, 0.42f);
    v3(m->head[0], 2.0f, 0.66f, -0.50f);
    v3(m->head[1], 2.0f, 0.66f, 0.50f);
    v3(m->tail[0], -2.0f, 0.75f, -0.53f);
    v3(m->tail[1], -2.0f, 0.75f, 0.53f);
    m->half_len = 2.0f;
    m->half_wid = 0.95f;
}

/* ---- The bus ----------------------------------------------------------------------------------------------- */
static void bus(gt_model *mm, int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_BUS_FAR : GT_MOD_BUS), GT_M_PROPS, GT_LOD_ALL);
    gt_model *m = &mm[far ? GT_MOD_BUS_FAR : GT_MOD_BUS];
    static const float prof[8][2] = { { 1, -1 }, { 1, 0.12f }, { 1, 0.80f }, { 0.86f, 1 }, { -0.86f, 1 }, { -1, 0.80f },
                                      { -1, 0.12f }, { -1, -1 } };
    float uvr[8][4], win[4], white[4];
    uint32_t col[8];
    uint8_t al[8];
    int k, first = b->nv;
    paint_bands(uvr, col, al, 8);
    veh_uv(VH_BUS_WINDOWS, win);
    veh_uv(VH_WHITE, white);
    memcpy(uvr[1], win, sizeof win);
    memcpy(uvr[5], win, sizeof win);
    uvr[5][0] = win[2], uvr[5][2] = win[0];     /* (the left side's runs the other way: the door end forward) */
    al[1] = al[5] = 255;
    for (k = 2; k <= 4; k++)
        col[k] = 0xF4F2EAu, al[k] = 255;          /* a white roof */
    if (!far) {
        const loft_ring rings[4] = { { -4.60f, 1.62f, 0, 1.20f, 1.10f }, { -4.45f, 1.65f, 0, 1.25f, 1.20f },
                                     { 4.45f, 1.65f, 0, 1.25f, 1.20f }, { 4.60f, 1.62f, 0, 1.20f, 1.10f } };
        g_loft(b, rings, 4, prof, 8, col, al, 3, (const float (*)[4])uvr);
        face_x(b, 4.61f, 1.20f, 2.78f, -1.06f, 1.06f, 1, VH_BUS_FRONT, 0xFFFFFFu, 255);
        face_x(b, -4.61f, 1.55f, 2.70f, -0.98f, 0.98f, 0, VH_BUS_REAR, 0xFFFFFFu, 255);
        face_z(b, 1.205f, 2.55f, 3.55f, 0.48f, 2.35f, 1, VH_TRUCK_GLASS, 0xFFFFFFu, 255);    /* the door */
        arches(b, 3.0f, 0.52f, 0.64f, 1.205f, 4);
        arches(b, -2.9f, 0.52f, 0.64f, 1.205f, 4);
        bumper(b, 4.60f, 4.72f, 0.36f, 0.62f, 1.16f, 1);
        bumper(b, -4.72f, -4.60f, 0.36f, 0.62f, 1.16f, 0);
        lamps(b, 4.615f, 0.72f, 0.98f, 0.62f, 0.98f, 1);
        lamps(b, -4.615f, 0.80f, 1.10f, 0.70f, 1.00f, 0);
    } else {
        const loft_ring rings[2] = { { -4.55f, 1.65f, 0, 1.25f, 1.16f }, { 4.55f, 1.65f, 0, 1.25f, 1.16f } };
        g_loft(b, rings, 2, prof, 8, col, al, 3, (const float (*)[4])uvr);
        face_x(b, 4.56f, 1.20f, 2.78f, -1.06f, 1.06f, 1, VH_BUS_FRONT, 0xFFFFFFu, 255);
    }
    (void)first;
    (void)white;
    wheels_at(m, 3.0f, -2.9f, 0.52f, 1.08f, 0.52f);
    v3(m->head[0], 4.7f, 0.85f, -0.8f);
    v3(m->head[1], 4.7f, 0.85f, 0.8f);
    v3(m->tail[0], -4.7f, 0.95f, -0.86f);
    v3(m->tail[1], -4.7f, 0.95f, 0.86f);
    m->half_len = 4.7f;
    m->half_wid = 1.25f;
}

/* ---- The van: a tall box with a sloping cab --------------------------------------------------------------- */
static void van(gt_model *mm, int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_VAN_FAR : GT_MOD_VAN), GT_M_PROPS, GT_LOD_ALL);
    gt_model *m = &mm[far ? GT_MOD_VAN_FAR : GT_MOD_VAN];
    static const float prof[6][2] = { { 1, -0.7f }, { 1, 0.72f }, { 0.86f, 1 }, { -0.86f, 1 }, { -1, 0.72f }, { -1, -0.7f } };
    float uvr[6][4], side[4];
    uint32_t col[6];
    uint8_t al[6];
    int first = b->nv, s;
    paint_bands(uvr, col, al, 6);
    veh_uv(VH_VAN_SIDE, side);
    memcpy(uvr[0], side, sizeof side);
    uvr[4][0] = side[2], uvr[4][1] = side[1], uvr[4][2] = side[0], uvr[4][3] = side[3];
    if (!far) {
        const loft_ring rings[6] = { { -2.32f, 1.20f, 0, 0.72f, 0.88f }, { -2.24f, 1.22f, 0, 0.79f, 0.95f },
                                     { 1.15f, 1.22f, 0, 0.79f, 0.95f }, { 1.72f, 1.06f, 0, 0.63f, 0.95f },
                                     { 2.22f, 0.83f, 0, 0.38f, 0.92f }, { 2.34f, 0.80f, 0, 0.26f, 0.80f } };
        float p[4][3];
        g_loft(b, rings, 6, prof, 6, col, al, 3, (const float (*)[4])uvr);
        g_smooth(b, first);
        /* the windscreen on the cab's slope, the cab's side windows */
        v3(p[0], 1.70f, 1.66f, 0.74f); v3(p[1], 1.70f, 1.66f, -0.74f); v3(p[2], 1.17f, 1.99f, -0.74f); v3(p[3], 1.17f, 1.99f, 0.74f);
        vquad(b, p[0], p[1], p[2], p[3], VH_WINDSCREEN, 0xFFFFFFu, 255);
        for (s = -1; s <= 1; s += 2) {
            float z = s * 0.957f;
            v3(p[0], 0.95f, 1.30f, z); v3(p[1], 1.62f, 1.30f, z); v3(p[2], 1.20f, 1.86f, z); v3(p[3], 0.95f, 1.86f, z);
            if (s > 0) vquad(b, p[0], p[1], p[2], p[3], VH_TRUCK_GLASS, 0xFFFFFFu, 255);
            else vquad(b, p[1], p[0], p[3], p[2], VH_TRUCK_GLASS, 0xFFFFFFu, 255);
        }
        face_x(b, -2.325f, 1.25f, 1.80f, -0.60f, 0.60f, 0, VH_REAR_GLASS, 0xFFFFFFu, 255);
        arches(b, 1.50f, 0.42f, 0.52f, 0.957f, 4);
        arches(b, -1.50f, 0.42f, 0.52f, 0.957f, 4);
        bumper(b, 2.30f, 2.42f, 0.40f, 0.58f, 0.90f, 1);
        bumper(b, -2.44f, -2.32f, 0.40f, 0.58f, 0.90f, 0);
        face_x(b, 2.425f, 0.43f, 0.54f, -0.20f, 0.20f, 1, VH_PLATE_FRONT, 0xFFFFFFu, 255);
        face_x(b, -2.445f, 0.43f, 0.54f, -0.20f, 0.20f, 0, VH_PLATE_REAR, 0xFFFFFFu, 255);
        face_x(b, 2.345f, 0.66f, 0.84f, -0.32f, 0.32f, 1, VH_GRILLE, 0xFFFFFFu, 255);
        lamps(b, 2.345f, 0.66f, 0.84f, 0.38f, 0.70f, 1);
        lamps(b, -2.325f, 0.70f, 1.05f, 0.60f, 0.82f, 0);
    } else {
        const loft_ring rings[3] = { { -2.30f, 1.22f, 0, 0.79f, 0.94f }, { 1.20f, 1.22f, 0, 0.79f, 0.94f },
                                     { 2.32f, 0.82f, 0, 0.36f, 0.92f } };
        float p[4][3];
        g_loft(b, rings, 3, prof, 6, col, al, 3, (const float (*)[4])uvr);
        v3(p[0], 1.76f, 1.60f, 0.74f); v3(p[1], 1.76f, 1.60f, -0.74f); v3(p[2], 1.22f, 1.99f, -0.74f); v3(p[3], 1.22f, 1.99f, 0.74f);
        vquad(b, p[0], p[1], p[2], p[3], VH_WINDSCREEN, 0xFFFFFFu, 255);
    }
    wheels_at(m, 1.50f, -1.50f, 0.42f, 0.86f, 0.42f);
    v3(m->head[0], 2.4f, 0.75f, -0.54f);
    v3(m->head[1], 2.4f, 0.75f, 0.54f);
    v3(m->tail[0], -2.38f, 0.88f, -0.71f);
    v3(m->tail[1], -2.38f, 0.88f, 0.71f);
    m->half_len = 2.42f;
    m->half_wid = 1.0f;
}

/* ---- The little truck: a cab, a flatbed with crates ---------------------------------------------------- */
static void truck(gt_model *mm, int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_TRUCK_FAR : GT_MOD_TRUCK), GT_M_PROPS, GT_LOD_ALL);
    gt_model *m = &mm[far ? GT_MOD_TRUCK_FAR : GT_MOD_TRUCK];
    static const float prof[6][2] = { { 1, -0.7f }, { 1, 0.55f }, { 0.80f, 1 }, { -0.80f, 1 }, { -1, 0.55f }, { -1, -0.7f } };
    float uvr[6][4], lo[3], hi[3], crate[4], white[4];
    uint32_t col[6];
    uint8_t al[6];
    int first = b->nv;
    paint_bands(uvr, col, al, 6);
    veh_uv(VH_CRATES, crate);
    veh_uv(VH_WHITE, white);
    {
        const loft_ring near_r[4] = { { 1.30f, 1.48f, 0, 0.86f, 0.98f }, { 1.40f, 1.50f, 0, 0.92f, 1.04f },
                                      { 2.50f, 1.42f, 0, 0.90f, 1.04f }, { 2.64f, 1.38f, 0, 0.80f, 0.94f } };
        const loft_ring far_r[2] = { { 1.30f, 1.48f, 0, 0.90f, 1.02f }, { 2.62f, 1.40f, 0, 0.86f, 1.02f } };
        g_loft(b, far ? far_r : near_r, far ? 2 : 4, prof, 6, col, al, 3, (const float (*)[4])uvr);
        if (!far)
            g_smooth(b, first);
    }
    face_x(b, far ? 2.625f : 2.645f, 1.55f, 2.15f, -0.82f, 0.82f, 1, VH_TRUCK_GLASS, 0xFFFFFFu, 255);
    /* the bed, its crates */
    first = b->nv;
    v3(lo, -2.75f, 0.86f, -1.05f);
    v3(hi, 1.28f, 1.06f, 1.05f);
    g_box(b, lo, hi, 1 | 8 | 16 | 32, 0xB89A78u, white);
    v3(lo, -2.55f, 1.06f, -0.9f);
    v3(hi, -0.85f, 1.86f, 0.9f);
    g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, crate);
    if (!far) {
        v3(lo, -0.70f, 1.06f, -0.85f);
        v3(hi, 0.95f, 1.62f, 0.85f);
        g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xF0E8E0u, crate);
        v3(lo, -2.40f, 0.52f, -0.62f);
        v3(hi, 2.40f, 0.86f, 0.62f);
        g_box(b, lo, hi, 16 | 32, 0x3A3A44u, white);
    }
    g_alpha(b, first, 255);
    if (!far) {
        int s;
        for (s = -1; s <= 1; s += 2) {
            float p[4][3], z = s * 1.045f;
            v3(p[0], 1.62f, 1.62f, z); v3(p[1], 2.42f, 1.62f, z); v3(p[2], 2.42f, 2.15f, z); v3(p[3], 1.62f, 2.15f, z);
            if (s > 0) vquad(b, p[0], p[1], p[2], p[3], VH_TRUCK_GLASS, 0xFFFFFFu, 255);
            else vquad(b, p[1], p[0], p[3], p[2], VH_TRUCK_GLASS, 0xFFFFFFu, 255);
        }
        arches(b, 2.0f, 0.46f, 0.56f, 1.045f, 4);
        bumper(b, 2.62f, 2.76f, 0.42f, 0.66f, 1.02f, 1);
        face_x(b, 2.645f, 0.70f, 0.96f, -0.36f, 0.36f, 1, VH_GRILLE, 0xFFFFFFu, 255);
        lamps(b, 2.645f, 0.72f, 0.92f, 0.46f, 0.80f, 1);
        lamps(b, -2.755f, 0.66f, 0.84f, 0.62f, 0.94f, 0);
        face_x(b, -2.76f, 0.62f, 0.74f, -0.22f, 0.22f, 0, VH_PLATE_REAR, 0xFFFFFFu, 255);
    }
    wheels_at(m, 2.0f, -1.6f, 0.46f, 0.90f, 0.46f);
    v3(m->head[0], 2.75f, 0.82f, -0.63f);
    v3(m->head[1], 2.75f, 0.82f, 0.63f);
    v3(m->tail[0], -2.78f, 0.75f, -0.78f);
    v3(m->tail[1], -2.78f, 0.75f, 0.78f);
    m->half_len = 2.78f;
    m->half_wid = 1.06f;
}

/* ---- Trees: a unit model (scaled by the instance), the crown in the tint (alpha 1), the trunk as it is ---- */
static void tree_lolly(int mid)
{
    gbatch *b = gb_get(MODEL0 + (mid ? GT_MOD_LOLLY_MID : GT_MOD_LOLLY), GT_M_PROPS, GT_LOD_ALL);
    float bark[4], leaves[4], c[3] = { 0, 0, 0 }, r[3];
    int first;
    props_uv(PR_BARK, bark);
    props_uv(PR_LEAVES, leaves);
    g_frustum(b, c, 0.18f, 0.13f, 0, 2.0f, mid ? 3 : 6, 0.3f, 0x9A7A5Au, bark, 0);
    g_alpha(b, 0, 255);
    first = b->nv;
    v3(c, 0, 2.9f, 0);
    v3(r, 1.45f, 1.55f, 1.45f);
    g_blob(b, c, r, mid ? 9 : 11, mid ? 4 : 6, 0xFFFFFFu, leaves, 4242u, mid ? 0.05f : 0.09f);
    g_alpha(b, first, 1);
}

static void tree_cone(int mid)
{
    gbatch *b = gb_get(MODEL0 + (mid ? GT_MOD_CONE_MID : GT_MOD_CONE), GT_M_PROPS, GT_LOD_ALL);
    float bark[4], leaves[4], c[3] = { 0, 0, 0 };
    int first, n = mid ? 8 : 11;
    props_uv(PR_BARK, bark);
    props_uv(PR_LEAVES, leaves);
    g_prism(b, c, 0.14f, 0, 1.0f, mid ? 3 : 5, 0.2f, 0x9A7A5Au, bark, 0);
    g_alpha(b, 0, 255);
    first = b->nv;
    g_cone(b, c, 1.30f, 0.8f, 3.4f, n, 0.1f, 0xF0F0F0u, leaves, 1);
    if (!mid)
        g_cone(b, c, 1.08f, 2.0f, 4.3f, n, 0.4f, 0xFAFAFAu, leaves, 1);
    g_cone(b, c, 0.82f, mid ? 2.4f : 3.2f, 5.1f, n, 0.7f, 0xFFFFFFu, leaves, 1);
    g_alpha(b, first, 1);
}

static void tree_oak(int mid)
{
    gbatch *b = gb_get(MODEL0 + (mid ? GT_MOD_OAK_MID : GT_MOD_OAK), GT_M_PROPS, GT_LOD_ALL);
    float bark[4], leaves[4], c[3] = { 0, 0, 0 }, r[3];
    int first;
    props_uv(PR_BARK, bark);
    props_uv(PR_LEAVES, leaves);
    g_frustum(b, c, 0.26f, 0.16f, 0, 2.4f, mid ? 3 : 6, 0.5f, 0x8E6E52u, bark, 0);
    g_alpha(b, 0, 255);
    first = b->nv;
    v3(c, -0.55f, 3.2f, 0.2f);
    v3(r, 1.35f, 1.20f, 1.35f);
    g_blob(b, c, r, mid ? 7 : 8, 3, 0xF2F2F2u, leaves, 77u, 0.08f);
    v3(c, 0.65f, 3.0f, -0.35f);
    v3(r, 1.25f, 1.15f, 1.25f);
    g_blob(b, c, r, mid ? 7 : 8, 3, 0xFAFAFAu, leaves, 78u, 0.08f);
    v3(c, 0.05f, 4.05f, 0.1f);
    v3(r, 1.30f, 1.10f, 1.30f);
    g_blob(b, c, r, mid ? 7 : 8, 3, 0xFFFFFFu, leaves, 79u, 0.08f);
    g_alpha(b, first, 1);
}

/* ---- A peg person: a round body in the clothes' colour (trousers below), a ball head, hair -------------- */
static void person(int mid)
{
    gbatch *b = gb_get(MODEL0 + (mid ? GT_MOD_PERSON_MID : GT_MOD_PERSON), GT_M_PROPS, GT_LOD_ALL);
    float white[4], skin[4], c[3] = { 0, 0, 0 }, r[3];
    int first, k, n = mid ? 4 : 7;
    veh_uv(VH_WHITE, white);
    veh_uv(VH_SKIN, skin);
    g_frustum(b, c, 0.20f, 0.19f, 0, 0.50f, n, 0.3f, 0xFFFFFFu, white, 0);
    g_alpha(b, 0, 3);                   /* trousers */
    first = b->nv;
    g_frustum(b, c, 0.19f, 0.17f, 0.50f, 0.92f, n, 0.3f, 0xFFFFFFu, white, 0);
    v3(c, 0, 0.92f, 0);
    v3(r, 0.17f, 0.10f, 0.17f);
    g_dome(b, c, r, n, 1, 0xFFFFFFu, white);
    g_alpha(b, first, 1);               /* the clothes */
    first = b->nv;
    v3(c, 0, 1.19f, 0);
    v3(r, 0.155f, 0.165f, 0.155f);
    g_blob(b, c, r, mid ? 4 : 7, mid ? 2 : 3, 0xF2C8A8u, skin, 5u, 0);
    g_alpha(b, first, 255);
    for (k = first; k < b->nv; k++)     /* the top of the head and the back of it: hair */
        if (b->v[k].p[1] > 1.21f || (b->v[k].p[1] > 1.13f && b->v[k].p[0] < -0.06f))
            b->v[k].alpha = 4;
}

/* ---- The windmill's sails: four boards round the hub, turning about x ------------------------------------- */
static void sails(void)
{
    gbatch *b = gb_get(MODEL0 + GT_MOD_SAILS, GT_M_PROPS, GT_LOD_ALL);
    float lo[3], hi[3], white[4], sail[4];
    int k;
    veh_uv(VH_WHITE, white);
    veh_uv(VH_SAIL, sail);
    for (k = 0; k < 4; k++) {
        float a = k * GT_PI / 2, d[3], s[3], p[4][3];
        int j;
        v3(d, 0, cosf(a), sinf(a));
        v3(s, 0, -sinf(a), cosf(a));
        for (j = 0; j < 4; j++) {
            float rr = (j == 0 || j == 3) ? 0.9f : 8.2f, w = (j >= 2) ? 1.7f : 0.12f;
            v3(p[j], 0.35f, d[1] * rr + s[1] * w, d[2] * rr + s[2] * w);
        }
        /* seen from +x: d out, s to its left... both faces */
        {
            int first = b->nv;
            gquad_r(b, p[0], p[1], p[2], p[3], sail, 0xFFFFFFu);
            {
                float q[4][3];
                for (j = 0; j < 4; j++) {
                    memcpy(q[j], p[3 - j], 12);
                    q[j][0] = 0.30f;
                }
                gquad_r(b, q[0], q[1], q[2], q[3], sail, 0xE8E0D8u);
            }
            g_alpha(b, first, 255);
        }
    }
    {
        int first = b->nv;
        v3(lo, 0.25f, -8.2f, -0.12f);
        v3(hi, 0.40f, 8.2f, 0.12f);
        g_box(b, lo, hi, 1 | 2 | 16 | 32, 0x6A5040u, white);
        v3(lo, 0.25f, -0.12f, -8.2f);
        v3(hi, 0.40f, 0.12f, 8.2f);
        g_box(b, lo, hi, 1 | 2 | 4 | 8, 0x6A5040u, white);
        v3(lo, 0.0f, -0.45f, -0.45f);
        v3(hi, 0.55f, 0.45f, 0.45f);
        g_box(b, lo, hi, 2 | 4 | 8 | 16 | 32, 0x3A3A44u, white);
        g_alpha(b, first, 255);
    }
}

void models_build(gt_model *mm)
{
    car(mm, 0);
    car(mm, 1);
    bus(mm, 0);
    bus(mm, 1);
    van(mm, 0);
    van(mm, 1);
    truck(mm, 0);
    truck(mm, 1);
    wheel(gb_get(MODEL0 + GT_MOD_WHEEL, GT_M_PROPS, GT_LOD_ALL), 0);
    wheel(gb_get(MODEL0 + GT_MOD_WHEEL_FAR, GT_M_PROPS, GT_LOD_ALL), 1);
    tree_lolly(0);
    tree_lolly(1);
    tree_cone(0);
    tree_cone(1);
    tree_oak(0);
    tree_oak(1);
    person(0);
    person(1);
    sails();
}
