/* hbmodel.c - GHARB's models (hb.h, gharb.h): the boats with lofted hulls (the ferry, the tug, three fishing boats,
 * a sloop under sail and one moored), the container ship and its cargo, the cranes' trolley and the yard's straddle
 * carrier, two buoys. Each in its own frame (x forward, y up from the keel or the ground, z to the right), its
 * colours unlit and its alpha the paint's gloss; the test places and lights them with GL's lights each frame, the
 * near model within lod_dist and the far one (HB_MOD_FAR: a few hundred vertices, one or two of the 256-vertex
 * spans) past it. */
#include "hb.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define G_HULL 72                       /* the gloss of a painted hull: some 28% of the reflection */
#define G_HOUSE 40
#define G_STEEL 26
#define G_NONE 0

static float uvp[PR_COUNT][4];
static float draft[HB_MODELS];
static float wline[HB_MODELS][5];       /* half length, middle, half beam, transom share, sides' height */
static uint32_t wrgb[HB_MODELS];        /* the sides' colour as the water mirrors it */
static float lodd[HB_MODELS];           /* the far model from this far on */
static float plan[HB_MODELS][3];        /* the hull's plan at its widest (gharb.h) */
static int building_far;                /* (the far models' hulls leave the plan alone) */
static gbatch *mb;                      /* the model being built */
static uint8_t mg;                      /* the gloss of what is added now */

static void use(int id)
{
    int base = id >= HB_MOD_COUNT ? id - HB_MOD_COUNT : id;
    mb = gb_get(MODEL0 + id, base == HB_MOD_CARGO ? HB_M_CONTAINER : HB_M_PROPS, HB_LOD_ALL);
}

static void gloss_from(int first)
{
    int i;
    for (i = first; i < mb->nv; i++)
        mb->v[i].alpha = mg;
}

/* ---- Pieces --------------------------------------------------------------------------------------------- */
/* a quad p0 p1 p2 p3 (anticlockwise from outside, p0 its bottom left), the atlas rectangle uvr over it */
static void quad(const float *p0, const float *p1, const float *p2, const float *p3, uint32_t rgb, const float *uvr)
{
    const float uv[4][2] = { { uvr[0], uvr[3] }, { uvr[2], uvr[3] }, { uvr[2], uvr[1] }, { uvr[0], uvr[1] } };
    int f = mb->nv;
    gquad(mb, p0, p1, p2, p3, uv, rgb, -1);
    gloss_from(f);
}

static void quad2(const float *p0, const float *p1, const float *p2, const float *p3, uint32_t rgb, const float *uvr)
{
    quad(p0, p1, p2, p3, rgb, uvr);
    quad(p1, p0, p3, p2, rgb, uvr);
}

/* the quad cut along its bottom (p0 p1) and top (p3 p2) into n tiles, each the rectangle once (windows) */
static void tiles(const float *p0, const float *p1, const float *p2, const float *p3, int n, uint32_t rgb,
                  const float *uvr)
{
    int k, j;
    for (k = 0; k < n; k++) {
        float a[3], b[3], c[3], d[3], t0 = (float)k / n, t1 = (float)(k + 1) / n;
        for (j = 0; j < 3; j++) {
            a[j] = lerpf(p0[j], p1[j], t0), b[j] = lerpf(p0[j], p1[j], t1);
            c[j] = lerpf(p3[j], p2[j], t1), d[j] = lerpf(p3[j], p2[j], t0);
        }
        quad(a, b, c, d, rgb, uvr);
    }
}

static void box(float x0, float y0, float z0, float x1, float y1, float z1, int faces, uint32_t rgb, int what)
{
    float lo[3], hi[3];
    int f = mb->nv;
    v3(lo, x0, y0, z0);
    v3(hi, x1, y1, z1);
    g_box(mb, lo, hi, faces, rgb, uvp[what]);
    gloss_from(f);
}

static void post(float x, float z, float r, float y0, float y1, int n, uint32_t rgb, int what)
{
    float c[3];
    int f = mb->nv;
    v3(c, x, 0, z);
    g_prism(mb, c, r, y0, y1, n, HB_PI / 4, rgb, uvp[what], 0);
    gloss_from(f);
}

static void member(float ax, float ay, float az, float bx, float by, float bz, float r, int n, uint32_t rgb, int what)
{
    float a[3], c[3];
    int f = mb->nv;
    v3(a, ax, ay, az);
    v3(c, bx, by, bz);
    g_member(mb, a, c, r, n, rgb, uvp[what]);
    gloss_from(f);
}

static void blob(float x, float y, float z, float rx, float ry, float rz, int n, int rows, uint32_t rgb, int what,
                 float lumpy)
{
    float c[3], r[3];
    int f = mb->nv;
    v3(c, x, y, z);
    v3(r, rx, ry, rz);
    g_blob(mb, c, r, n, rows, rgb, uvp[what], (uint32_t)(x * 31 + y * 7 + z * 3 + 1000), lumpy);
    gloss_from(f);
}

/* a tube from a to b of n sides (radius r at a, r1 at b), its ends closed when caps */
static void tube(const float *a, const float *b, float r, float r1, int n, uint32_t rgb, const float *uvr, int caps)
{
    float d[3], s[3], t[3], up[3], ring[2][16][3], nm[16][3];
    int i, k, f = mb->nv, e;
    v3(d, b[0] - a[0], b[1] - a[1], b[2] - a[2]);
    if (norm3(d) < 1e-5f)
        return;
    if (fabsf(d[1]) < 0.9f) v3(up, 0, 1, 0); else v3(up, 1, 0, 0);
    cross3(s, d, up);
    norm3(s);
    cross3(t, s, d);
    n = n > 16 ? 16 : n;
    for (i = 0; i < n; i++) {
        float ang = 2 * HB_PI * i / n;
        for (k = 0; k < 3; k++) {
            nm[i][k] = s[k] * cosf(ang) + t[k] * sinf(ang);
            ring[0][i][k] = a[k] + nm[i][k] * r;
            ring[1][i][k] = b[k] + nm[i][k] * r1;
        }
    }
    for (i = 0; i <= n; i++) {
        int j = i % n;
        float u = lerpf(uvr[0], uvr[2], (float)i / n);
        gv(mb, ring[0][j], nm[j], rgb, u, uvr[3]);
        gv(mb, ring[1][j], nm[j], rgb, u, uvr[1]);
    }
    for (i = 0; i < n; i++) {
        int q = f + 2 * i;
        gtri(mb, q, q + 3, q + 2);
        gtri(mb, q, q + 1, q + 3);
    }
    for (e = 0; caps && e < 2; e++) {
        float en[3] = { e ? d[0] : -d[0], e ? d[1] : -d[1], e ? d[2] : -d[2] };
        int c0 = mb->nv;
        for (i = 0; i < n; i++)
            gv(mb, ring[e][i], en, rgb, lerpf(uvr[0], uvr[2], 0.5f), lerpf(uvr[1], uvr[3], 0.5f));
        for (i = 1; i + 1 < n; i++)
            if (e)
                gtri(mb, c0, c0 + i + 1, c0 + i);
            else
                gtri(mb, c0, c0 + i, c0 + i + 1);
    }
    gloss_from(f);
}

static void tubev(float ax, float ay, float az, float bx, float by, float bz, float r, float r1, int n, uint32_t rgb,
                  int what, int caps)
{
    float a[3], b[3];
    v3(a, ax, ay, az);
    v3(b, bx, by, bz);
    tube(a, b, r, r1, n, rgb, uvp[what], caps);
}

/* A cabin from x0 (aft) to x1 (forward), y0 up to y1, half wide hw (hwt at its top: a little tumblehome), its front
 * raked back rf and its back forward rb at the top: its sides' and front's upper part windows (win: tiles about tw
 * metres each; -1 none), the rest plain (rgb); a door in its back (door: 1) or its starboard side (2); a roof over it
 * out by ov in the colour roof (ov < 0: none). */
static void cabin(float x0, float x1, float y0, float y1, float hw, float hwt, float rf, float rb, uint32_t rgb, int win,
                  float tw, int door, float ov, uint32_t roof)
{
    float A0[3], A1[3], F0[3], F1[3], a0[3], a1[3], f0[3], f1[3], Am0[3], Am1[3], Fm0[3], Fm1[3], ym = y0 + 0.42f * (y1 - y0);
    float t = (ym - y0) / (y1 - y0), hwm = lerpf(hw, hwt, t);
    const float *pw = uvp[PR_WHITE];
    v3(A0, x0, y0, hw), v3(A1, x0, y0, -hw), v3(F0, x1, y0, hw), v3(F1, x1, y0, -hw);
    v3(a0, x0 + rb, y1, hwt), v3(a1, x0 + rb, y1, -hwt), v3(f0, x1 - rf, y1, hwt), v3(f1, x1 - rf, y1, -hwt);
    v3(Am0, x0 + rb * t, ym, hwm), v3(Am1, x0 + rb * t, ym, -hwm), v3(Fm0, x1 - rf * t, ym, hwm), v3(Fm1, x1 - rf * t, ym, -hwm);
    if (win < 0) {
        quad(A0, F0, f0, a0, rgb, pw);
        quad(F1, A1, a1, f1, rgb, pw);
        quad(F0, F1, f1, f0, rgb, pw);
    } else {
        int n = (int)((x1 - x0) / tw + 0.5f), nf = (int)(2 * hw / tw + 0.5f);
        n = n < 1 ? 1 : n, nf = nf < 1 ? 1 : nf;
        quad(A0, F0, Fm0, Am0, rgb, pw);
        tiles(Am0, Fm0, f0, a0, n, rgb, uvp[win]);
        quad(F1, A1, Am1, Fm1, rgb, pw);
        tiles(Fm1, Am1, a1, f1, n, rgb, uvp[win]);
        quad(F0, F1, Fm1, Fm0, rgb, pw);
        tiles(Fm0, Fm1, f1, f0, nf, rgb, uvp[win]);
    }
    quad(A1, A0, a0, a1, rgb, pw);
    if (door == 1 && hw > 0.5f) {          /* a door in the back, just off it */
        float d0[3], d1[3], d2[3], d3[3], dh = fminf(1.95f, (y1 - y0) * 0.86f);
        v3(d0, x0 - 0.02f, y0, -0.40f), v3(d1, x0 - 0.02f, y0, 0.40f);
        v3(d2, x0 - 0.02f + rb * dh / (y1 - y0), y0 + dh, 0.40f), v3(d3, x0 - 0.02f + rb * dh / (y1 - y0), y0 + dh, -0.40f);
        quad(d0, d1, d2, d3, rgb, uvp[PR_DOOR]);
    } else if (door == 2 && x1 - x0 > 1.2f) {
        float d0[3], d1[3], d2[3], d3[3], dh = fminf(1.95f, (y1 - y0) * 0.86f), xd = x0 + 0.35f;
        v3(d0, xd, y0, hw + 0.02f), v3(d1, xd + 0.8f, y0, hw + 0.02f);
        v3(d2, xd + 0.8f, y0 + dh, lerpf(hw, hwt, dh / (y1 - y0)) + 0.02f), v3(d3, xd, y0 + dh, lerpf(hw, hwt, dh / (y1 - y0)) + 0.02f);
        quad(d0, d1, d2, d3, rgb, uvp[PR_DOOR]);
    }
    if (ov >= 0)
        box(x0 + rb - ov, y1, -hwt - ov, x1 - rf + ov, y1 + 0.14f, hwt + ov, 63 & ~4, roof, PR_WHITE);
    else
        quad(a0, f0, f1, a1, rgb, pw);
}

/* a railing from a to b, h tall: the cut-out rail, a tile about every 3 m, both ways */
static void rail(float ax, float ay, float az, float bx, float by, float bz, float h)
{
    float l = sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay) + (bz - az) * (bz - az));
    int n = (int)(l / 3.0f + 0.5f), k;
    n = n < 1 ? 1 : n;
    for (k = 0; k < n; k++) {
        float t0 = (float)k / n, t1 = (float)(k + 1) / n, p0[3], p1[3], p2[3], p3[3];
        v3(p0, lerpf(ax, bx, t0), lerpf(ay, by, t0), lerpf(az, bz, t0));
        v3(p1, lerpf(ax, bx, t1), lerpf(ay, by, t1), lerpf(az, bz, t1));
        v3(p2, p1[0], p1[1] + h, p1[2]);
        v3(p3, p0[0], p0[1] + h, p0[2]);
        quad2(p0, p1, p2, p3, 0xF4F4F2u, uvp[PR_RAIL]);
    }
}

/* a decal on the hull's sides (both, each read from the outside): the atlas rectangle what over x0..x1, y0..y1,
 * just off the hull's surface, in pieces about 1.5 m long (a flat quad would cut into the curve of the bow) */
static void hull_decal(const hull_spec *h, int what, float x0, float x1, float y0, float y1)
{
    const float *r = uvp[what];
    int side, k, n = (int)ceilf((x1 - x0) / 1.5f);
    for (side = 0; side < 2; side++)
        for (k = 0; k < n; k++) {
            float sg = side ? -1.0f : 1.0f, xa = lerpf(x0, x1, (float)k / n), xb = lerpf(x0, x1, (float)(k + 1) / n);
            float ua = lerpf(r[0], r[2], (float)k / n), ub = lerpf(r[0], r[2], (float)(k + 1) / n), p[4][3], uv[4];
            float na = 2 * xa / h->len, nb = 2 * xb / h->len;
            v3(p[0], xa, y0, sg * (hull_z(h, na, y0) + 0.05f));
            v3(p[1], xb, y0, sg * (hull_z(h, nb, y0) + 0.05f));
            v3(p[2], xb, y1, sg * (hull_z(h, nb, y1) + 0.05f));
            v3(p[3], xa, y1, sg * (hull_z(h, na, y1) + 0.05f));
            uv[1] = r[1], uv[3] = r[3];
            if (side) {                 /* (port: read from the bow aft as seen from outside) */
                uv[0] = r[0] + r[2] - ub, uv[2] = r[0] + r[2] - ua;
                quad(p[1], p[0], p[3], p[2], 0xFFFFFFu, uv);
            } else {
                uv[0] = ua, uv[2] = ub;
                quad(p[0], p[1], p[2], p[3], 0xFFFFFFu, uv);
            }
        }
}

/* the plan of what was added from vertex from on (the hull, the bulb): its x extent, its widest either side */
static void plan_scan(int id, int from)
{
    int i;
    if (building_far)
        return;
    plan[id][0] = 1e9f, plan[id][1] = -1e9f, plan[id][2] = 0;
    for (i = from; i < mb->nv; i++) {
        const float *p = mb->v[i].p;
        plan[id][0] = fminf(plan[id][0], p[0]);
        plan[id][1] = fmaxf(plan[id][1], p[0]);
        plan[id][2] = fmaxf(plan[id][2], fabsf(p[2]));
    }
}

/* the hull, its waterline and its mirrored colour kept for the pack (the near model's) */
static int hull_from;
static void hull_of(int id, const hull_spec *h, const float *deck_uvr)
{
    int f = mb->nv;
    g_hull(mb, h, deck_uvr);
    hull_from = f;
    plan_scan(id, f);
    if (id < HB_MOD_COUNT) {
        draft[id] = h->draft;
        hull_waterline(h, &wline[id][0], &wline[id][1], &wline[id][2], &wline[id][3]);
        wline[id][4] = h->depth - h->draft;
        wrgb[id] = rgb_scale(h->top, 0.62f);
    }
}

static void tyre(float x, float y, float z)
{
    blob(x, y, z, 0.42f, 0.42f, 0.15f, 6, 2, 0x1E1E20u, PR_RUBBER, 0.0f);
}

/* ---- The fishing boats ---------------------------------------------------------------------------------------- */
/* Three of them, two of each along the town's quay: a stern trawler (a gantry over the stern, the net drum, the
 * trawl doors, the wheelhouse forward), a purse seiner (the wheelhouse aft, a tall mast with its derrick and power
 * block, outriggers raised, the net heaped on the afterdeck), a lamp boat (a small cabin, a rack of lamps, booms
 * spread wide). Their liveries their own. */
static hull_spec fish_hull(int kind, float len, int far)
{
    hull_spec h;
    memset(&h, 0, sizeof h);
    h.len = len, h.beam = len * 0.33f, h.depth = 2.9f, h.draft = 1.45f, h.sheer_bow = 1.35f, h.sheer_stern = 0.45f;
    h.flare = 0.22f, h.bow_flare = 0.18f, h.entry = 1.25f, h.transom = 0.64f, h.deadrise = 0.65f;
    h.gloss = G_HULL, h.stations = far ? 6 : 11, h.sides = far ? 3 : 6, h.coarse = far;
    h.bulwark = far ? 0 : 0.75f;
    h.rail_h = 0.75f;
    h.deck = 0x9C8A6Cu, h.inner = 0xE6E2D6u;
    switch (kind) {
    case 0: h.bottom = 0x8E2A22u, h.boot = 0xF2F2F0u, h.top = 0x1E5AA8u, h.rail = 0xF2F2F0u, h.boot_h = 0.22f; break;
    case 1: h.bottom = 0x8E2A22u, h.boot = 0xF2F2F0u, h.top = 0x1E8A5Eu, h.rail = 0xF0C83Au, h.boot_h = 0.20f; break;
    default: h.bottom = 0x2E6CC0u, h.boot = 0x2E6CC0u, h.top = 0xF2F2EEu, h.rail = 0xC8302Au, h.boot_h = 0.45f; break;
    }
    return h;
}

static float build_fish(int id, int kind, float len, int far)
{
    hull_spec h = fish_hull(kind, len, far);
    float hx = 0.5f * len, hb = 0.5f * h.beam, dk;
    int s;
    use(far ? HB_MOD_FAR(id) : id);
    hull_of(id, &h, uvp[PR_DECK]);
    dk = hull_deck(&h, 0.0f) - (far ? 0.0f : 0.0f);
    mg = G_HOUSE;
    if (far) {                          /* the far one: the hull, the house, the mast, the gantry or booms */
        float xh = kind == 1 ? -0.55f * hx : 0.0f;
        box(xh, dk, -hb * 0.5f, xh + 0.38f * hx, dk + 2.3f, hb * 0.5f, 63 & ~4, 0xF2F2EEu, PR_WINDOWS);
        mg = G_STEEL;
        post(kind == 1 ? 0.05f * hx : 0.62f * hx, 0, 0.09f, dk, dk + (kind == 1 ? 8.0f : 5.5f), 3, 0xE8E8E4u, PR_WHITE);
        if (kind == 0) {
            member(-0.84f * hx, dk, -hb * 0.8f, -0.84f * hx, dk + 3.8f, -hb * 0.8f, 0.10f, 3, 0xF0A020u, PR_METAL);
            member(-0.84f * hx, dk, hb * 0.8f, -0.84f * hx, dk + 3.8f, hb * 0.8f, 0.10f, 3, 0xF0A020u, PR_METAL);
            member(-0.84f * hx, dk + 3.8f, -hb * 0.8f, -0.84f * hx, dk + 3.8f, hb * 0.8f, 0.10f, 3, 0xF0A020u, PR_METAL);
        } else
            for (s = -1; s <= 1; s += 2)
                member(0.05f * hx, dk + 1.0f, 0, 0.05f * hx - 0.5f, dk + (kind == 1 ? 6.0f : 3.2f), s * (kind == 1 ? 3.5f : 6.5f),
                       0.07f, 3, 0xD8D4C8u, PR_WOOD);
        return hx;
    }
    switch (kind) {
    case 0: {                           /* the stern trawler */
        float xw0 = 0.02f * hx, xw1 = 0.42f * hx;
        cabin(xw0, xw1, dk, dk + 2.35f, hb * 0.52f, hb * 0.46f, 0.38f, 0.0f, 0xF2F2EEu, PR_WHEEL, 1.1f, 2, 0.18f, 0xF8F8F4u);
        cabin(-0.30f * hx, xw0, dk, dk + 1.7f, hb * 0.56f, hb * 0.54f, 0.0f, 0.0f, 0xEDEDE6u, PR_PORTHOLES, 1.8f, 1, 0.1f, 0xE0E0DAu);
        mg = G_STEEL;
        post(0.25f * hx, 0, 0.07f, dk + 2.5f, dk + 6.3f, 4, 0xF2F2EEu, PR_WHITE);          /* the mast on the house */
        box(0.25f * hx - 0.6f, dk + 4.9f, -0.12f, 0.25f * hx + 0.6f, dk + 5.05f, 0.12f, 63, 0x303234u, PR_METAL);  /* radar */
        member(0.25f * hx, dk + 5.6f, -0.7f, 0.25f * hx, dk + 5.6f, 0.7f, 0.04f, 3, 0xF2F2EEu, PR_WHITE);
        post(0.80f * hx, 0, 0.08f, dk, dk + 4.4f, 4, 0xF2F2EEu, PR_WHITE);                  /* the foremast */
        member(0.80f * hx, dk + 1.6f, 0, 0.50f * hx, dk + 3.0f, 0, 0.05f, 3, 0xD8D4C8u, PR_WOOD);
        /* the gantry over the stern (an A-frame, orange), its blocks, the net drum, the trawl doors */
        for (s = -1; s <= 1; s += 2) {
            member(-0.86f * hx, dk, s * hb * 0.82f, -0.92f * hx, dk + 4.2f, s * hb * 0.70f, 0.11f, 4, 0xF0A020u, PR_METAL);
            member(-0.62f * hx, dk, s * hb * 0.82f, -0.92f * hx, dk + 4.2f, s * hb * 0.70f, 0.07f, 4, 0xF0A020u, PR_METAL);
            box(-0.92f * hx - 0.2f, dk + 3.3f, s * hb * 0.55f - 0.12f, -0.92f * hx + 0.2f, dk + 3.9f, s * hb * 0.55f + 0.12f, 63,
                0x303234u, PR_METAL);
            box(-0.60f * hx, dk + 0.1f, s * (hb + 0.12f) - 0.06f, -0.60f * hx + 1.5f, dk + 1.0f, s * (hb + 0.12f) + 0.06f, 63,
                0x3A2A26u, PR_RUST);
        }
        member(-0.92f * hx, dk + 4.2f, -hb * 0.74f, -0.92f * hx, dk + 4.2f, hb * 0.74f, 0.12f, 4, 0xF0A020u, PR_METAL);
        mg = G_NONE;
        tubev(-0.62f * hx, dk + 0.85f, -hb * 0.55f, -0.62f * hx, dk + 0.85f, hb * 0.55f, 0.62f, 0.62f, 8, 0xFFFFFFu, PR_NET, 1);
        blob(-0.40f * hx, dk + 0.35f, 0, 0.9f, 0.4f, hb * 0.45f, 6, 2, 0xFFFFFFu, PR_NET, 0.3f);
        for (s = 0; s < 4; s++)         /* orange floats along the gantry's foot */
            blob(-0.76f * hx, dk + 0.25f, -hb * 0.45f + 0.30f * hb * s, 0.22f, 0.22f, 0.22f, 5, 2, 0xF06A1Eu, PR_WHITE, 0);
        break;
    }
    case 1: {                           /* the purse seiner */
        float xw0 = -0.78f * hx, xw1 = -0.38f * hx;
        cabin(xw0, xw1, dk, dk + 2.5f, hb * 0.58f, hb * 0.52f, 0.30f, 0.0f, 0xF6F2E2u, PR_WHEEL, 1.1f, 2, 0.18f, 0x1E8A5Eu);
        mg = G_STEEL;
        post(-0.55f * hx, 0, 0.06f, dk + 2.6f, dk + 5.2f, 4, 0xF6F2E2u, PR_WHITE);
        box(-0.55f * hx - 0.5f, dk + 4.2f, -0.1f, -0.55f * hx + 0.5f, dk + 4.35f, 0.1f, 63, 0x303234u, PR_METAL);
        post(0.05f * hx, 0, 0.12f, dk, dk + 8.2f, 4, 0xF0C83Au, PR_WHITE);                  /* the tall mast */
        member(0.05f * hx, dk + 0.8f, 0, 0.62f * hx, dk + 5.4f, -0.9f, 0.09f, 4, 0xF0C83Au, PR_METAL);   /* the derrick */
        blob(0.62f * hx, dk + 5.2f, -0.9f, 0.32f, 0.42f, 0.32f, 6, 3, 0x2A2C30u, PR_METAL, 0);   /* the power block */
        member(0.05f * hx, dk + 8.0f, 0, 0.62f * hx, dk + 5.6f, -0.9f, 0.02f, 3, 0x303030u, PR_METAL);
        for (s = -1; s <= 1; s += 2) {  /* the outriggers, raised */
            member(0.05f * hx, dk + 1.2f, s * 0.3f, 0.05f * hx - 0.8f, dk + 6.6f, s * 3.6f, 0.06f, 3, 0xD8D4C8u, PR_WOOD);
            member(0.05f * hx, dk + 8.0f, 0, 0.05f * hx - 0.8f, dk + 6.6f, s * 3.6f, 0.015f, 3, 0x303030u, PR_METAL);
        }
        member(0.05f * hx, dk + 8.0f, 0, 0.95f * hx, dk + 1.2f, 0, 0.015f, 3, 0x303030u, PR_METAL);   /* the forestay */
        mg = G_NONE;
        blob(-0.05f * hx, dk + 0.55f, 0, 1.9f, 0.62f, hb * 0.62f, 7, 3, 0xFFFFFFu, PR_NET, 0.35f);   /* the net */
        blob(0.30f * hx, dk + 0.25f, hb * 0.3f, 0.7f, 0.3f, 0.5f, 5, 2, 0xF06A1Eu, PR_WHITE, 0.3f); /* floats */
        box(0.55f * hx, dk, -0.5f, 0.55f * hx + 0.8f, dk + 0.6f, 0.5f, 63 & ~4, 0x3A6A8Au, PR_WHITE);     /* fish boxes */
        break;
    }
    default: {                          /* the lamp boat */
        float xw0 = -0.12f * hx, xw1 = 0.22f * hx;
        cabin(xw0, xw1, dk, dk + 2.15f, hb * 0.50f, hb * 0.45f, 0.30f, 0.0f, 0x2E6CC0u, PR_WHEEL, 1.0f, 2, 0.16f, 0xF2F2EEu);
        mg = G_STEEL;
        post(0.10f * hx, 0, 0.08f, dk + 2.3f, dk + 5.6f, 4, 0xF2F2EEu, PR_WHITE);
        for (s = -1; s <= 1; s += 2)    /* the booms, spread */
            member(0.10f * hx, dk + 2.6f, 0, 0.10f * hx - 1.4f, dk + 4.2f, s * 6.6f, 0.06f, 3, 0xD8D4C8u, PR_WOOD);
        for (s = 0; s < 4; s++) {       /* the lamp rack down the deck */
            float x = (-0.75f + 0.24f * s) * hx;
            post(x, 0, 0.04f, dk, dk + 2.1f, 3, 0x9A9EA4u, PR_METAL);
            box(x - 0.18f, dk + 2.0f, -0.35f, x + 0.18f, dk + 2.25f, 0.35f, 63, 0xF8F6E8u, PR_LANTERN);
        }
        post(0.82f * hx, 0, 0.06f, dk, dk + 3.0f, 4, 0xF2F2EEu, PR_WHITE);
        mg = G_NONE;
        blob(-0.70f * hx, dk + 0.4f, 0, 1.2f, 0.45f, hb * 0.55f, 6, 2, 0xFFFFFFu, PR_NET, 0.3f);
        blob(0.50f * hx, dk + 0.3f, 0, 0.8f, 0.32f, 0.7f, 5, 2, 0xC8302Au, PR_ROPE, 0.25f);  /* a coil of rope */
        break;
    }
    }
    {
        float sh = hull_deck(&h, 0.64f) + h.bulwark;   /* (the sheer there: the name on the topsides under the rail) */
        hull_decal(&h, kind == 0 ? PR_NAME0 : kind == 1 ? PR_NAME1 : PR_NAME2, 0.40f * hx, 0.86f * hx, sh - 1.30f, sh - 0.84f);
    }
    for (s = 0; s < 3; s++)             /* tyres on the quay's side, a fender forward */
        tyre((-0.45f + 0.4f * s) * hx, dk + 0.1f, -hb - 0.16f);
    return hx;
}

/* ---- The ferry ---------------------------------------------------------------------------------------------- */
static hull_spec ferry_hull(int far)
{
    hull_spec h;
    memset(&h, 0, sizeof h);
    h.len = 64, h.beam = 14, h.depth = 7.4f, h.draft = 3.2f, h.sheer_bow = 1.8f, h.sheer_stern = 0.5f, h.flare = 0.06f;
    h.bow_flare = 0.20f, h.entry = 1.6f, h.transom = 0.80f, h.deadrise = 0.4f;
    h.bottom = 0x8E2A22u, h.boot = 0x1C3C78u, h.top = 0xF4F4F2u, h.deck = 0x8E9A9Cu, h.rail = 0x1C4C9Au, h.boot_h = 1.7f;
    h.gloss = G_HULL, h.stations = far ? 8 : 16, h.sides = far ? 3 : 6, h.rail_h = 0.5f, h.coarse = far;
    return h;
}

static float build_ferry(int far)
{
    hull_spec h = ferry_hull(far);
    float d0 = 7.4f, d1 = 10.0f, d2 = 12.6f, d3 = 15.0f;
    int s;
    use(far ? HB_MOD_FAR(HB_MOD_FERRY) : HB_MOD_FERRY);
    hull_of(HB_MOD_FERRY, &h, uvp[PR_DECK]);
    mg = G_HOUSE;
    if (far) {
        box(-26, d0, -6.4f, 20, d1, 6.4f, 63 & ~4, 0xF2F2F0u, PR_WINDOWS);
        box(-20, d1, -6.0f, 15, d2, 6.0f, 63 & ~4, 0xF2F2F0u, PR_WINDOWS);
        box(6, d2, -6.6f, 15, d3, 6.6f, 63 & ~4, 0xF4F4F2u, PR_BRIDGE);
        box(-15.5f, d2, -1.7f, -11.5f, 18.6f, 1.7f, 63 & ~4, 0xFFFFFFu, PR_FUNNEL);
        return 32.0f;
    }
    /* the decks: the accommodation, the deck over it, the bridge deck with its wings; window bands, raked fronts */
    cabin(-25, 21, d0, d1, 6.5f, 6.4f, 1.4f, 0.0f, 0xF2F2F0u, PR_WINDOWS, 6.0f, 1, 0.55f, 0xEAEAE6u);
    cabin(-19, 15.5f, d1 + 0.14f, d2, 5.9f, 5.8f, 1.2f, 0.0f, 0xF2F2F0u, PR_WINDOWS, 6.0f, 1, 0.4f, 0xEAEAE6u);
    cabin(6, 14.6f, d2 + 0.14f, d3, 4.6f, 4.5f, 0.9f, 0.0f, 0xF4F4F2u, PR_BRIDGE, 4.0f, 1, 0.3f, 0xF4F4F2u);
    box(10.5f, d2 + 1.0f, -7.0f, 13.9f, d3 - 0.1f, -4.6f, 63, 0xF4F4F2u, PR_BRIDGE);       /* the bridge wings */
    box(10.5f, d2 + 1.0f, 4.6f, 13.9f, d3 - 0.1f, 7.0f, 63, 0xF4F4F2u, PR_BRIDGE);
    /* rails round the open decks: the promenade on the accommodation's roof, the upper deck, the bow and stern */
    for (s = -1; s <= 1; s += 2) {
        rail(-25.4f, d1 + 0.14f, s * 6.9f, 20.0f, d1 + 0.14f, s * 6.9f, 1.0f);
        rail(-19.3f, d2 + 0.14f, s * 6.3f, 6.0f, d2 + 0.14f, s * 6.3f, 1.0f);
        rail(-31.5f, d0 + 0.3f, s * 5.4f, -25.0f, d0 + 0.3f, s * 6.6f, 1.0f);
        rail(21.0f, d0 + 0.4f, s * 6.6f, 30.0f, d0 + 1.3f, s * 2.0f, 1.0f);
    }
    rail(-25.4f, d1 + 0.14f, -6.9f, -25.4f, d1 + 0.14f, 6.9f, 1.0f);
    rail(-31.6f, d0 + 0.3f, -5.4f, -31.6f, d0 + 0.3f, 5.4f, 1.0f);
    /* the funnel: raked, oval, the line's colours */
    mg = G_HOUSE;
    {
        float a[3], b[3];
        v3(a, -13.5f, d2, 0);
        v3(b, -15.0f, 19.6f, 0);
        tube(a, b, 2.1f, 1.8f, 10, 0xFFFFFFu, uvp[PR_FUNNEL], 1);
    }
    /* the mast over the bridge, its radar and yard; lifeboats on davits each side; the stern door */
    mg = G_STEEL;
    post(11.5f, 0, 0.16f, d3 + 0.14f, 21.5f, 4, 0xF4F4F2u, PR_WHITE);
    member(11.5f, 19.5f, -1.6f, 11.5f, 19.5f, 1.6f, 0.07f, 3, 0xF4F4F2u, PR_WHITE);
    box(10.6f, d3 + 1.6f, -0.15f, 12.4f, d3 + 1.8f, 0.15f, 63, 0x303234u, PR_METAL);
    for (s = -1; s <= 1; s += 2) {
        int k;
        for (k = 0; k < 2; k++) {
            float x = -7.0f + 9.0f * k;
            mg = G_HULL;
            blob(x, d1 + 1.0f, s * 6.5f, 3.1f, 0.7f, 1.0f, 8, 3, 0xF06A1Eu, PR_WHITE, 0.0f);
            mg = G_STEEL;
            member(x - 2.2f, d1 + 0.2f, s * 5.9f, x - 2.2f, d1 + 2.2f, s * 6.6f, 0.07f, 3, 0xE8E8E4u, PR_METAL);
            member(x + 2.2f, d1 + 0.2f, s * 5.9f, x + 2.2f, d1 + 2.2f, s * 6.6f, 0.07f, 3, 0xE8E8E4u, PR_METAL);
        }
    }
    {
        float p0[3], p1[3], p2[3], p3[3];
        v3(p0, -32.05f, 3.9f, -4.0f), v3(p1, -32.05f, 3.9f, 4.0f), v3(p2, -32.05f, 7.0f, 4.0f), v3(p3, -32.05f, 7.0f, -4.0f);
        quad(p0, p1, p2, p3, 0x3A3E44u, uvp[PR_METAL]);
    }
    /* the hull's portholes along the car deck, its name on the bows */
    mg = G_HULL;
    {
        float xn0 = -0.75f, xn1 = 0.55f;
        int side;
        for (side = 0; side < 2; side++) {
            float sg = side ? -1.0f : 1.0f, p[4][3], y0 = 5.7f, y1 = 6.6f;
            int k;
            for (k = 0; k < 6; k++) {
                float a = lerpf(xn0, xn1, k / 6.0f), b = lerpf(xn0, xn1, (k + 1) / 6.0f);
                v3(p[0], a * 32, y0, sg * (hull_z(&h, a, y0) + 0.03f));
                v3(p[1], b * 32, y0, sg * (hull_z(&h, b, y0) + 0.03f));
                v3(p[2], b * 32, y1, sg * (hull_z(&h, b, y1) + 0.03f));
                v3(p[3], a * 32, y1, sg * (hull_z(&h, a, y1) + 0.03f));
                if (side)
                    quad(p[1], p[0], p[3], p[2], 0xF4F4F2u, uvp[PR_PORTHOLES]);
                else
                    quad(p[0], p[1], p[2], p[3], 0xF4F4F2u, uvp[PR_PORTHOLES]);
            }
        }
    }
    hull_decal(&h, PR_FERRYNAME, 17.0f, 27.0f, 6.9f, 7.9f);
    return 32.0f;
}

/* ---- The tug ------------------------------------------------------------------------------------------------ */
static float build_tug(int far)
{
    hull_spec h;
    int k;
    memset(&h, 0, sizeof h);
    h.len = 26, h.beam = 9.5f, h.depth = 4.6f, h.draft = 2.8f, h.sheer_bow = 1.4f, h.sheer_stern = 0.5f, h.flare = 0.08f;
    h.bow_flare = 0.1f, h.entry = 1.0f, h.transom = 0.70f, h.deadrise = 0.5f;
    h.bottom = 0x222428u, h.boot = 0xF2F2F0u, h.top = 0xD0302Au, h.deck = 0x6E7276u, h.rail = 0x222428u, h.boot_h = 0.3f;
    h.gloss = G_HULL, h.stations = far ? 6 : 12, h.sides = far ? 3 : 6, h.bulwark = far ? 0 : 0.8f, h.inner = 0xD0302Au;
    h.coarse = far;
    use(far ? HB_MOD_FAR(HB_MOD_TUG) : HB_MOD_TUG);
    hull_of(HB_MOD_TUG, &h, uvp[PR_DECK]);
    mg = G_HOUSE;
    if (far) {
        box(-3, 3.8f, -3.4f, 7, 8.6f, 3.4f, 63 & ~4, 0xF2F2F0u, PR_WINDOWS);
        box(-1.5f, 8.6f, -0.8f, 0.4f, 10.2f, 0.8f, 63 & ~4, 0xFFFFFFu, PR_FUNNEL);
        return 13.0f;
    }
    cabin(-3, 7, 3.8f, 6.6f, 3.4f, 3.3f, 0.4f, 0.0f, 0xF2F2F0u, PR_PORTHOLES, 2.5f, 1, 0.2f, 0xEAEAE6u);
    cabin(1, 6.5f, 6.74f, 8.8f, 2.8f, 2.6f, 0.5f, 0.0f, 0xF2F2F0u, PR_WHEEL, 1.2f, 1, 0.3f, 0xF2F2F0u);
    tubev(-0.6f, 6.6f, 0, -1.0f, 10.4f, 0, 0.9f, 0.8f, 8, 0xFFFFFFu, PR_FUNNEL, 1);
    mg = G_STEEL;
    post(4.5f, 0, 0.12f, 8.9f, 13.0f, 4, 0xF2F2F0u, PR_WHITE);
    member(4.5f, 12.0f, -1.0f, 4.5f, 12.0f, 1.0f, 0.05f, 3, 0xF2F2F0u, PR_WHITE);
    box(-9.0f, 3.8f, -0.6f, -7.6f, 4.9f, 0.6f, 63 & ~4, 0x303234u, PR_METAL);              /* the towing winch */
    for (k = 0; k < 4; k++) {           /* tyres along both sides, a big one on the stem */
        tyre(-7 + 4.0f * k, 3.4f, 4.95f);
        tyre(-7 + 4.0f * k, 3.4f, -4.95f);
    }
    blob(12.9f, 3.0f, 0, 0.7f, 0.9f, 1.8f, 8, 3, 0x1E1E20u, PR_RUBBER, 0.0f);
    return 13.0f;
}

/* ---- The sloops ------------------------------------------------------------------------------------------------ */
/* a sail: a triangle tack-head-clew of rows x cols quads, its cloth bellied to leeward (side) by camber of the
 * chord, most low down; both ways */
static void sail(const float *tack, const float *head, const float *clew, float camber, float side, int rows, int cols)
{
    float p[6][6][3], n[3], e1[3], e2[3];
    int r, c, k;
    v3(e1, head[0] - tack[0], head[1] - tack[1], head[2] - tack[2]);
    v3(e2, clew[0] - tack[0], clew[1] - tack[1], clew[2] - tack[2]);
    cross3(n, e1, e2);
    norm3(n);
    if (n[2] * side < 0)
        v3(n, -n[0], -n[1], -n[2]);
    for (r = 0; r <= rows; r++)
        for (c = 0; c <= cols; c++) {
            float v = (float)r / rows, u = (float)c / cols, lu[3], le[3], chord;
            for (k = 0; k < 3; k++) {
                lu[k] = lerpf(tack[k], head[k], v);             /* the luff */
                le[k] = lerpf(clew[k], head[k], v);             /* the leech */
            }
            chord = sqrtf((le[0] - lu[0]) * (le[0] - lu[0]) + (le[1] - lu[1]) * (le[1] - lu[1]) + (le[2] - lu[2]) * (le[2] - lu[2]));
            for (k = 0; k < 3; k++)
                p[r][c][k] = lerpf(lu[k], le[k], u) + n[k] * camber * chord * 4.0f * u * (1.0f - u) * (1.0f - 0.3f * v) *
                             (0.6f + 0.4f * (1.0f - u));
        }
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols; c++) {
            float uv[4];
            uv[0] = lerpf(uvp[PR_SAIL][0], uvp[PR_SAIL][2], (float)c / cols);
            uv[2] = lerpf(uvp[PR_SAIL][0], uvp[PR_SAIL][2], (float)(c + 1) / cols);
            uv[3] = lerpf(uvp[PR_SAIL][3], uvp[PR_SAIL][1], (float)r / rows);
            uv[1] = lerpf(uvp[PR_SAIL][3], uvp[PR_SAIL][1], (float)(r + 1) / rows);
            quad2(p[r][c], p[r][c + 1], p[r + 1][c + 1], p[r + 1][c], (r + c) & 1 ? 0xF6F6F0u : 0xFAFAF6u, uv);
        }
}

static float build_sloop(int id, int far)
{
    hull_spec h;
    float mx = 0.9f, mtop = 13.4f, dk;
    int s, under = id == HB_MOD_SAIL;
    memset(&h, 0, sizeof h);
    h.len = 9.0f, h.beam = 3.0f, h.depth = 1.6f, h.draft = 0.55f, h.sheer_bow = 0.35f, h.sheer_stern = 0.2f, h.flare = 0.06f;
    h.entry = 1.7f, h.transom = 0.70f, h.deadrise = 1.0f;
    h.bottom = 0x1E3C6Eu, h.boot = 0x1E3C6Eu, h.top = 0xF6F6F4u, h.deck = 0xC8B48Cu, h.rail = 0x1E4C8Eu, h.boot_h = 0.12f;
    if (under)
        h.top = 0xF4F0E4u, h.rail = 0xB03028u;
    h.gloss = G_HULL, h.stations = far ? 5 : 9, h.sides = far ? 3 : 5, h.coarse = far;
    use(far ? HB_MOD_FAR(id) : id);
    hull_of(id, &h, uvp[PR_WOOD]);
    dk = hull_deck(&h, 0);
    mg = G_HOUSE;
    if (far) {
        box(-1.4f, dk, -0.9f, 1.6f, dk + 0.55f, 0.9f, 63 & ~4, 0xF2F2EEu, PR_WHITE);
        mg = G_STEEL;
        post(mx, 0, 0.07f, dk, mtop, 3, 0xD8D8D8u, PR_METAL);
        if (under) {
            float t[3], hd[3], c[3];
            v3(t, mx - 0.1f, dk + 0.9f, 0), v3(hd, mx - 0.1f, mtop - 0.3f, 0), v3(c, -3.3f, dk + 1.0f, -1.2f);
            mg = G_NONE;
            sail(t, hd, c, 0.0f, -1, 1, 1);
            v3(t, 4.3f, dk + 0.2f, 0), v3(hd, mx + 0.2f, mtop - 1.2f, 0), v3(c, -0.2f, dk + 0.5f, -1.1f);
            sail(t, hd, c, 0.0f, -1, 1, 1);
        }
        return 4.5f;
    }
    cabin(-1.4f, 1.7f, dk, dk + 0.6f, 0.95f, 0.85f, 0.35f, 0.1f, 0xF2F2EEu, PR_WHEEL, 0.9f, 0, -1.0f, 0);
    box(-3.9f, dk, -1.15f, -1.4f, dk + 0.32f, -1.05f, 63, 0xF2F2EEu, PR_WHITE);          /* the cockpit's coamings */
    box(-3.9f, dk, 1.05f, -1.4f, dk + 0.32f, 1.15f, 63, 0xF2F2EEu, PR_WHITE);
    mg = G_STEEL;
    post(mx, 0, 0.08f, dk + 0.6f, mtop, 4, 0xD8D8D8u, PR_METAL);
    member(mx, 8.6f, -0.85f, mx, 8.6f, 0.85f, 0.03f, 3, 0xD8D8D8u, PR_METAL);              /* the spreaders */
    for (s = -1; s <= 1; s += 2) {      /* the shrouds, the stays */
        member(mx, mtop - 0.2f, 0, mx, 8.6f, s * 0.85f, 0.012f, 3, 0x9A9EA4u, PR_METAL);
        member(mx, 8.6f, s * 0.85f, mx - 0.1f, dk + 0.05f, s * 1.42f, 0.012f, 3, 0x9A9EA4u, PR_METAL);
    }
    member(mx, mtop - 0.1f, 0, 4.45f, dk + 0.15f, 0, 0.012f, 3, 0x9A9EA4u, PR_METAL);
    member(mx, mtop - 0.1f, 0, -4.4f, dk + 0.3f, 0, 0.012f, 3, 0x9A9EA4u, PR_METAL);
    {
        float bz = under ? -1.25f : 0.0f, bx = under ? -3.2f : -3.5f;
        member(mx, dk + 1.1f, 0, bx, dk + 1.15f, bz, 0.055f, 4, 0xC8C8C8u, PR_METAL);   /* the boom */
        if (under) {                    /* the main and the jib, bellied to leeward (port: the boat heels so) */
            float t[3], hd[3], c[3];
            mg = G_NONE;
            v3(t, mx - 0.12f, dk + 1.2f, 0), v3(hd, mx - 0.12f, mtop - 0.3f, 0), v3(c, bx, dk + 1.25f, bz);
            sail(t, hd, c, 0.10f, -1, 4, 3);
            v3(t, 4.35f, dk + 0.35f, 0), v3(hd, mx + 0.25f, mtop - 1.3f, 0), v3(c, -0.25f, dk + 0.55f, -1.15f);
            sail(t, hd, c, 0.12f, -1, 3, 3);
        } else {                        /* the main furled under its cover, the jib rolled on the stay */
            mg = G_HULL;
            tubev(mx - 0.2f, dk + 1.35f, 0, -2.9f, dk + 1.3f, 0, 0.22f, 0.12f, 6, 0x1E4C8Eu, PR_WHITE, 1);
            mg = G_NONE;
            tubev(mx + 0.25f, mtop - 1.6f, 0, 4.2f, dk + 0.6f, 0, 0.03f, 0.10f, 5, 0xF2F2EEu, PR_SAIL, 0);
            mg = G_HULL;
            for (s = 0; s < 3; s++)     /* fenders toward the pontoon */
                blob(-2.0f + 1.8f * s, dk - 0.5f, (s & 1 ? 1.0f : -1.0f) * 1.62f, 0.11f, 0.3f, 0.11f, 5, 3, 0xF2F2F0u, PR_WHITE, 0);
        }
    }
    return 4.5f;
}

/* ---- The container ship and its cargo -------------------------------------------------------------------- */
#define SHIP_LEN 130.0f
#define SHIP_BEAM 24.0f
#define SHIP_DEPTH 15.0f
static hull_spec ship_hull(int far)
{
    hull_spec h;
    memset(&h, 0, sizeof h);
    h.len = SHIP_LEN, h.beam = SHIP_BEAM, h.depth = SHIP_DEPTH, h.draft = 7.0f, h.sheer_bow = 3.2f, h.sheer_stern = 0.9f;
    h.flare = 0.03f, h.bow_flare = 0.20f, h.entry = 1.25f, h.transom = 0.80f, h.deadrise = 0.15f;
    h.bottom = 0x9E2A22u, h.boot = 0x9E2A22u, h.top = 0x1E3E7Au, h.deck = 0x8E3A2Eu, h.rail = 0xF2F2F0u, h.boot_h = 0.9f;
    h.gloss = G_HULL, h.stations = far ? 10 : 22, h.sides = far ? 4 : 7, h.rail_h = 0.55f, h.coarse = far;
    h.side_uvr = far ? NULL : uvp[PR_PLATE];
    return h;
}

static float build_ship(int far)
{
    hull_spec h = ship_hull(far);
    const float D = SHIP_DEPTH;
    int s, k;
    use(far ? HB_MOD_FAR(HB_MOD_SHIP) : HB_MOD_SHIP);
    hull_of(HB_MOD_SHIP, &h, uvp[PR_DECK]);
    /* the bulbous bow, its top just breaking the water */
    mg = G_HULL;
    blob(61.0f, 5.0f, 0, 5.2f, 2.5f, 2.3f, far ? 6 : 8, far ? 3 : 4, 0x9E2A22u, PR_WHITE, 0.0f);
    plan_scan(HB_MOD_SHIP, hull_from);  /* (the bulb in it) */
    mg = G_HOUSE;
    if (far) {
        box(-58, D, -10, -46, D + 18.0f, 10, 63 & ~4, 0xF4F4F2u, PR_WINDOWS);
        box(-56.5f, D + 18.0f, -12.4f, -48.5f, D + 20.6f, 12.4f, 63 & ~4, 0xF4F4F2u, PR_BRIDGE);
        box(-61.5f, D + 18.0f, -2.2f, -57.5f, D + 26.0f, 2.2f, 63 & ~4, 0xFFFFFFu, PR_FUNNEL2);
        return 0.5f * h.len;
    }
    /* the accommodation aft: six decks stepping in, windows all round, the bridge across the beam with its wings */
    for (k = 0; k < 6; k++) {
        float hw = k < 3 ? 9.6f : 8.4f, y0 = D + 3.0f * k, x0 = -58.0f, x1 = k < 3 ? -45.5f : -46.5f;
        cabin(x0, x1, y0, y0 + 3.0f, hw, hw, 0.0f, 0.0f, 0xF4F4F2u, PR_WINDOWS, 5.0f, k == 0 ? 1 : 0, k == 2 || k == 5 ? 0.5f : -1.0f,
              0xE8E8E4u);
    }
    cabin(-56.5f, -48.5f, D + 18.14f, D + 20.8f, 7.2f, 7.2f, 0.4f, 0.0f, 0xF6F6F4u, PR_BRIDGE, 3.5f, 0, 0.4f, 0xF0F0EEu);
    box(-51.5f, D + 18.6f, -12.4f, -48.7f, D + 20.8f, -7.2f, 63, 0xF6F6F4u, PR_BRIDGE);        /* the wings */
    box(-51.5f, D + 18.6f, 7.2f, -48.7f, D + 20.8f, 12.4f, 63, 0xF6F6F4u, PR_BRIDGE);
    for (s = -1; s <= 1; s += 2)
        rail(-58.0f, D + 9.14f, s * 9.6f, -45.5f, D + 9.14f, s * 9.6f, 1.0f);
    /* the funnel behind, the mast over the bridge, the freefall lifeboat over the stern */
    tubev(-59.5f, D + 18.0f, 0, -60.5f, D + 27.0f, 0, 2.4f, 2.2f, 10, 0xFFFFFFu, PR_FUNNEL2, 1);
    mg = G_STEEL;
    post(-52.0f, 0, 0.25f, D + 20.9f, D + 27.0f, 4, 0xF4F4F2u, PR_WHITE);
    member(-52.0f, D + 25.5f, -2.0f, -52.0f, D + 25.5f, 2.0f, 0.10f, 3, 0xF4F4F2u, PR_WHITE);
    mg = G_HULL;
    {
        float a[3], b[3];
        v3(a, -60.5f, D + 3.0f, 0);
        v3(b, -64.5f, D + 1.2f, 0);
        tube(a, b, 1.5f, 1.2f, 8, 0xF06A1Eu, uvp[PR_WHITE], 1);
    }
    /* the hatch covers under the stacks, grey-green, ribbed; the lashing bridges between the bays */
    mg = G_STEEL;
    for (k = 0; k < 7; k++) {
        float x0 = -44.6f + 13.2f * k;
        box(x0, D - 0.1f, -10.8f, x0 + 13.0f, D + 0.62f, 10.8f, 63 & ~4, 0x6E8A7Eu, PR_HATCH);
        if (k > 0)
            box(x0 - 0.25f, D + 0.62f, -11.2f, x0 + 0.05f, D + 3.0f, 11.2f, 1 | 2 | 8, 0x9A9EA4u, PR_METAL);
    }
    /* the forecastle: its deck up, a white bulwark, the windlasses, the foremast with its light */
    mg = G_HULL;
    {
        hull_spec hs = h;
        float y48 = hull_deck(&hs, 48.0f / 65.0f), y60 = hull_deck(&hs, 60.0f / 65.0f);
        for (s = -1; s <= 1; s += 2)    /* (the deck rises with the sheer: the rails along its edge) */
            rail(48.0f, y48, s * (hull_z(&hs, 48.0f / 65.0f, y48) - 0.3f), 60.0f, y60, s * (hull_z(&hs, 60.0f / 65.0f, y60) - 0.3f), 1.1f);
        mg = G_STEEL;
        box(52.0f, hull_deck(&hs, 0.8f) - 0.2f, -4.6f, 54.5f, hull_deck(&hs, 0.8f) + 1.0f, -2.2f, 63 & ~4, 0x5A6A60u, PR_METAL);
        box(52.0f, hull_deck(&hs, 0.8f) - 0.2f, 2.2f, 54.5f, hull_deck(&hs, 0.8f) + 1.0f, 4.6f, 63 & ~4, 0x5A6A60u, PR_METAL);
        post(56.0f, 0, 0.3f, hull_deck(&hs, 0.86f) - 0.2f, D + 11.0f, 4, 0xF2F2F0u, PR_WHITE);
    }
    /* the hull's marks: the name on the bows and across the stern, draught marks at the stem and the stern */
    mg = G_HULL;
    hull_decal(&h, PR_SHIPNAME, 33.0f, 53.0f, 12.2f, 13.9f);
    {
        float p0[3], p1[3], p2[3], p3[3], zs = hull_z(&h, -1.0f, D - 2.0f) * 0.82f;
        v3(p0, -65.05f, D - 3.0f, -zs), v3(p1, -65.05f, D - 3.0f, zs), v3(p2, -65.05f, D - 0.8f, zs), v3(p3, -65.05f, D - 0.8f, -zs);
        quad(p0, p1, p2, p3, 0xFFFFFFu, uvp[PR_STERNNAME]);
    }
    hull_decal(&h, PR_DRAUGHT, 57.4f, 58.6f, 7.2f, 14.6f);
    hull_decal(&h, PR_DRAUGHT, -61.6f, -60.4f, 7.2f, 14.6f);
    return 0.5f * h.len;
}

static float build_cargo(int far)
{
    static const int tiers[7] = { 3, 4, 2, 4, 3, 4, 3 };
    float y0 = SHIP_DEPTH + 0.6f;
    int bay, row, t;
    use(far ? HB_MOD_FAR(HB_MOD_CARGO) : HB_MOD_CARGO);
    mg = G_STEEL;
    for (bay = 0; bay < 7; bay++) {
        float x0 = -44.0f + 13.2f * bay, x1 = x0 + 12.2f;
        int nt = tiers[bay];
        if (far) {                      /* each bay's stack: its two sides a box a tier, its top, its ends */
            for (t = 0; t < nt; t++) {
                float uv[4];
                int liv = (int)(hash32((uint32_t)(bay * 97 + t)) % CONTAINER_LIVERIES), f = mb->nv;
                float lo[3], hi[3];
                container_uv(liv, uv);
                v3(lo, x0, y0 + 2.6f * t, -11.0f);
                v3(hi, x1, y0 + 2.6f * (t + 1), 11.0f);
                g_box(mb, lo, hi, 16 | 32 | (t == nt - 1 ? 8 : 0) | (bay == 0 || t >= tiers[bay - 1] ? 1 : 0) |
                                      (bay == 6 || t >= tiers[bay + 1] ? 2 : 0), 0xFFFFFFu, uv);
                gloss_from(f);
            }
            continue;
        }
        for (row = 0; row < 9; row++) {
            float z0 = -11.0f + 2.44f * row, z1 = z0 + 2.44f;
            for (t = 0; t < nt; t++) {
                float lo[3], hi[3], uv[4];
                int liv = (int)(hash32((uint32_t)(bay * 97 + row * 13 + t)) % CONTAINER_LIVERIES), f = mb->nv, faces;
                container_uv(liv, uv);
                v3(lo, x0, y0 + 2.6f * t, z0);
                v3(hi, x1, y0 + 2.6f * (t + 1), z1);
                /* its sides only on the stack's outer rows, its top on the top, its ends where the next bay is lower */
                faces = 0;
                if (row == 0) faces |= 16;
                if (row == 8) faces |= 32;
                if (t == nt - 1) faces |= 8;
                if (bay == 0 || t >= tiers[bay - 1]) faces |= 1;
                if (bay == 6 || t >= tiers[bay + 1]) faces |= 2;
                g_box(mb, lo, hi, faces, 0xFFFFFFu, uv);
                gloss_from(f);
            }
        }
    }
    return 58.0f;
}

/* ---- The terminal's machines ------------------------------------------------------------------------------ */
/* The cranes' trolley: its frame on the boom's rails, the driver's cab under it, the ropes and the spreader 18 m
 * below (yellow), with a container. Its origin at the boom's underside, x along the boom. */
static float build_trolley(void)
{
    int s;
    use(HB_MOD_TROLLEY);
    mg = G_STEEL;
    box(-3.2f, -0.6f, -4.6f, 3.2f, 1.6f, 4.6f, 63, 0xE8EAEAu, PR_CRANE);
    mg = G_HOUSE;
    cabin(-1.4f, 1.4f, -3.4f, -0.6f, 1.2f, 1.2f, 0.0f, 0.0f, 0xF0F0EEu, PR_WHEEL, 1.0f, 0, -1.0f, 0);   /* the cab */
    mg = G_NONE;
    for (s = -1; s <= 1; s += 2) {
        member(-1.6f, -0.6f, s * 3.0f, -1.6f, -18.0f, s * 3.0f, 0.05f, 4, 0x303030u, PR_METAL);
        member(1.6f, -0.6f, s * 3.0f, 1.6f, -18.0f, s * 3.0f, 0.05f, 4, 0x303030u, PR_METAL);
    }
    mg = G_STEEL;
    box(-1.3f, -18.8f, -6.2f, 1.3f, -18.0f, 6.2f, 63, 0xF2C41Eu, PR_HAZARD);   /* the spreader */
    box(-1.22f, -21.4f, -6.1f, 1.22f, -18.8f, 6.1f, 63, 0x2A5A9Au, PR_METAL);  /* its container */
    return 7.0f;
}

/* A straddle carrier: two lattice legs a side on wheels, the top frame, the cab high at the front, carrying a
 * container between its legs. Origin on the ground at its middle, x forward. */
static float build_straddle(void)
{
    int s, k;
    use(HB_MOD_STRADDLE);
    mg = G_STEEL;
    for (s = -1; s <= 1; s += 2) {
        float z = s * 2.4f;
        box(-5.2f, 0.4f, z - 0.35f, 5.2f, 1.4f, z + 0.35f, 63, 0xF0E8D0u, PR_WHITE);   /* the sill */
        for (k = -1; k <= 1; k += 2) {
            member(k * 4.2f, 1.4f, z, k * 3.6f, 11.6f, z, 0.32f, 4, 0xF0E8D0u, PR_WHITE);
            blob(k * 4.6f, 0.55f, z, 0.55f, 0.55f, 0.35f, 8, 3, 0x1E1E20u, PR_RUBBER, 0.0f);
        }
        member(-4.0f, 6.0f, z, 4.0f, 6.0f, z, 0.18f, 4, 0xF0E8D0u, PR_WHITE);
        member(-3.9f, 6.0f, z, 3.8f, 11.4f, z, 0.14f, 4, 0xF0E8D0u, PR_WHITE);
    }
    box(-4.4f, 11.4f, -2.9f, 4.4f, 12.8f, 2.9f, 63, 0xE8C024u, PR_HAZARD);       /* the top frame */
    mg = G_HOUSE;
    cabin(2.8f, 4.8f, 12.8f, 15.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0xF0F0EEu, PR_WHEEL, 1.0f, 0, 0.1f, 0xF0F0EEu);
    mg = G_STEEL;
    box(-4.2f, 12.8f, -1.6f, -1.2f, 14.4f, 1.6f, 63, 0xF0E8D0u, PR_WHITE);     /* the engine */
    box(-6.1f, 4.2f, -1.22f, 6.1f, 6.8f, 1.22f, 63, 0xC23A2Au, PR_RUST);       /* the box it carries */
    return 6.5f;
}

static float build_buoy(int id, uint32_t rgb, int cone)
{
    float c[3];
    int f;
    use(id);
    f = mb->nv;
    draft[id] = 0.0f;
    wline[id][2] = 1.1f;
    wline[id][4] = 0.9f;
    wrgb[id] = rgb_scale(rgb, 0.6f);
    plan[id][0] = -1.1f, plan[id][1] = 1.1f, plan[id][2] = 1.1f;
    v3(c, 0, 0, 0);
    g_prism(mb, c, 1.1f, -0.6f, 0.9f, 8, 0, rgb, uvp[PR_WHITE], 1);
    mg = G_HULL;
    gloss_from(f);
    blob(0, 0.9f, 0, 0.9f, 0.25f, 0.9f, 8, 2, rgb, PR_WHITE, 0.0f);
    member(0, 1.0f, 0, 0, 3.4f, 0, 0.1f, 4, rgb, PR_WHITE);
    f = mb->nv;
    if (cone)
        g_cone(mb, c, 0.55f, 3.2f, 4.4f, 8, 0, rgb, uvp[PR_WHITE], 1);
    else
        g_prism(mb, c, 0.45f, 3.2f, 4.3f, 8, 0, rgb, uvp[PR_WHITE], 1);
    gloss_from(f);
    return 3.0f;
}

void build_models(hb_model *models)
{
    float half[HB_MODELS];
    int k, bi, far;
    memset(half, 0, sizeof half);
    for (k = 0; k < PR_COUNT; k++)
        props_uv(k, uvp[k]);
    for (far = 0; far < 2; far++) {
        int o = far ? HB_MOD_COUNT : 0;
        building_far = far;
        half[o + HB_MOD_FERRY] = build_ferry(far);
        half[o + HB_MOD_TUG] = build_tug(far);
        half[o + HB_MOD_FISH0] = build_fish(HB_MOD_FISH0, 0, 15.5f, far);
        half[o + HB_MOD_FISH1] = build_fish(HB_MOD_FISH1, 1, 13.5f, far);
        half[o + HB_MOD_FISH2] = build_fish(HB_MOD_FISH2, 2, 14.5f, far);
        half[o + HB_MOD_SAIL] = build_sloop(HB_MOD_SAIL, far);
        half[o + HB_MOD_SLOOP] = build_sloop(HB_MOD_SLOOP, far);
        half[o + HB_MOD_SHIP] = build_ship(far);
        half[o + HB_MOD_CARGO] = build_cargo(far);
    }
    building_far = 0;
    draft[HB_MOD_CARGO] = draft[HB_MOD_SHIP];
    half[HB_MOD_TROLLEY] = build_trolley();
    half[HB_MOD_STRADDLE] = build_straddle();
    half[HB_MOD_BUOY_R] = build_buoy(HB_MOD_BUOY_R, 0xD02A22u, 0);
    half[HB_MOD_BUOY_G] = build_buoy(HB_MOD_BUOY_G, 0x1E9A4Au, 1);
    /* the far models from: the fishing boats past 120 m, the sloops 100, the tug 150, the ferry 230, the ship 280 */
    lodd[HB_MOD_FISH0] = lodd[HB_MOD_FISH1] = lodd[HB_MOD_FISH2] = 120.0f;
    lodd[HB_MOD_SAIL] = lodd[HB_MOD_SLOOP] = 100.0f;
    lodd[HB_MOD_TUG] = 150.0f;
    lodd[HB_MOD_FERRY] = 230.0f;
    lodd[HB_MOD_SHIP] = lodd[HB_MOD_CARGO] = 280.0f;
    for (bi = 0; bi < nbatches; bi++)          /* (what no gloss was given: none) */
        if (batches[bi].cell >= MODEL0)
            for (k = 0; k < batches[bi].nv; k++)
                if (batches[bi].v[k].alpha == 255)
                    batches[bi].v[k].alpha = 0;
    for (k = 0; k < HB_MODELS; k++) {
        int i, base = k >= HB_MOD_COUNT ? k - HB_MOD_COUNT : k;
        float r = 0;
        for (bi = 0; bi < nbatches; bi++)
            if (batches[bi].cell == MODEL0 + k)
                for (i = 0; i < batches[bi].nv; i++) {
                    float d = sqrtf(dot3(batches[bi].v[i].p, batches[bi].v[i].p));
                    if (d > r)
                        r = d;
                }
        memset(&models[k], 0, sizeof models[k]);
        models[k].radius = r;
        models[k].half_len = half[k];
        models[k].draft = draft[base];
        models[k].wl_half_len = wline[base][0];
        models[k].wl_mid = wline[base][1];
        models[k].wl_half_beam = wline[base][2];
        models[k].wl_transom = wline[base][3];
        models[k].wl_top = wline[base][4];
        models[k].wl_rgb = wrgb[base];
        models[k].lod_dist = k < HB_MOD_COUNT ? lodd[k] : 0;
        if (k < HB_MOD_COUNT)
            memcpy(models[k].plan, plan[k], sizeof plan[k]);
    }
}
