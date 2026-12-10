/* harbgen.c - GHARB's content (src/glbench/gharb.h, docs/tests.md): a working harbour on a bright morning, made and
 * lit on the host and written to GHARB.PAK. Ours, CC0; deterministic (the same bytes every run).
 *
 *   harbgen OUT.PAK
 *
 * The harbour: a basin walled in dressed stone, the town's quay along its north side (the fish market, the ferry's
 * terminal, warehouses, bollards, ladders, tyres hung as fenders, a pontoon for the sailing boats), the container
 * terminal down its east side (three ship-to-shore cranes of lattice and truss, stacks of containers in eight
 * liveries, a cargo office), the breakwater round its south-west with the lighthouse on its head. Behind the quay
 * the town climbs the hill in rows of whitewashed and stone houses with terracotta roofs, garden walls of rubble,
 * cypresses and pines, a church; hills all round, the sea to the south, a clear sky with a few cumulus. Then the
 * boats and machines the test moves (hbmodel.c). Each cell of the plan holds its own batches and lightmap page. */
#include "hb.h"
#include "dgk/base.h"
#include "pakw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The cells: what the test culls. The first PAGED have lightmap pages. */
enum { C_TOWN_W, C_TOWN_E, C_QUAY_W, C_QUAY_E, C_TERM_N, C_TERM_S, C_BREAK, PAGED,
       C_CRANE0 = PAGED, C_FAR_N = C_CRANE0 + HB_CRANES, C_FAR_W, C_FAR_E, C_SHORE, C_SKY, ALLCELLS };

#define APRON_Z0  (-80.0f)              /* the apron's north edge: the hill and the town start here */
#define TOWN_X0   (-270.0f)
#define TOWN_X1   130.0f
#define TOWN_Z1   (-285.0f)             /* the town's grid ends here (north); the far land beyond */
#define TERM_X1   290.0f                /* the terminal's east end */
#define WQUAY_Z1  30.0f                 /* the west quay's south end */
#define TOWN_SPLIT (-70.0f)
#define QUAY_SPLIT (-60.0f)
#define TERM_SPLIT 10.0f
#define ROWS      8
#define ROW_PITCH 21.0f
#define WALL_LOW  (-4.0f)               /* the quay walls' foot, under water */

static rng R;
static float uvp[PR_COUNT][4];
static float albedo[HB_T_COUNT][3];

static uint32_t alb(int tex, uint32_t tint)
{
    float c[3];
    int k;
    uint32_t out = 0;
    for (k = 0; k < 3; k++) {
        c[k] = albedo[tex][k] * (((tint >> (16 - 8 * k)) & 255) / 255.0f);
        out |= (uint32_t)clampf(c[k] * 255.0f + 0.5f, 0, 255) << (16 - 8 * k);
    }
    return out;
}

/* ---- The ground ------------------------------------------------------------------------------------------- */
static float row_front(int k) { return -80.5f - ROW_PITCH * k; }

/* the land's own height (no streets, no sea) */
static float land_h(float x, float z)
{
    float d = APRON_Z0 - z, h = 2.4f, wx = -205.0f - x, ex = x - TERM_X1;
    if (d > 0) {
        float dd = d < 560 ? d : 560, r = fbm(x / 260.0f + 11, z / 260.0f + 5, 64, 305u, 3);
        h += 0.27f * dd - 0.00024f * dd * dd;
        h += 30.0f * (0.5f - fabsf(2.0f * r - 1.0f)) * smooth01((d - 120.0f) / 160.0f);    /* ridges and valleys */
        h += 5.0f * (fbm(x / 90.0f + 7, z / 90.0f + 3, 64, 301u, 3) - 0.5f) * smooth01(d / 60.0f);
        h += 3.0f * sinf(x / 61.0f) * smooth01(d / 50.0f);
    }
    if (wx > 0)
        h += 0.20f * wx + 6.0f * (fbm(x / 70.0f, z / 70.0f, 64, 302u, 2) - 0.5f) * smooth01(wx / 40.0f);
    if (ex > 0)
        h += 0.20f * ex + 6.0f * (fbm(x / 70.0f, z / 70.0f, 64, 303u, 2) - 0.5f) * smooth01(ex / 40.0f);
    return h;
}

/* the coast past the harbour's walls: its z at x (west of the west quay, east of the terminal) */
static float coast_z(float x)
{
    if (x <= -205.0f)
        return WQUAY_Z1 + (-205.0f - x) * 0.42f;
    return HB_EQUAY_Z1 + (x - TERM_X1) * 0.36f;
}

/* each row's reach along the hill, narrower toward the top: the town's edge ragged */
static void row_reach(int k, float *x0, float *x1)
{
    *x0 = TOWN_X0 + 12.0f + 34.0f * hashf((uint32_t)k, 501) + 7.0f * k;
    *x1 = TOWN_X1 - 14.0f - 30.0f * hashf((uint32_t)k, 502) - 6.0f * k;
}

/* the street a row's houses face: its level at x */
static float street_y(int k, float x)
{
    return k == 0 ? HB_QUAY_Y : land_h(x, row_front(k) + 2.5f);
}

/* The ground's height: the apron and the terminal flat, the hill with its streets flat across, the coast falling
 * into the sea past the walls. */
static float ground_h(float x, float z)
{
    int k;
    if (z >= APRON_Z0 - 1e-3f) {
        if (x > -205.0f && x < TERM_X1)
            return HB_QUAY_Y;
        {
            float cz = coast_z(x), h = land_h(x, z);
            if (z > cz - 2.0f)
                h = lerpf(h, -12.0f, smooth01((z - cz + 2.0f) / 16.0f));
            return h;
        }
    }
    for (k = 1; k < ROWS; k++)
        if (z <= row_front(k) + 5.0f + 1e-3f && z >= row_front(k) - 1e-3f && x > TOWN_X0 - 1 && x < TOWN_X1 + 1)
            return street_y(k, x);
    return land_h(x, z);
}

/* the grid's lines: x for both grids; z for the hill (north of the apron) and for the land by the sea (south) */
static float xl[128], zn[64], zs[32];
static int nxl, nzn, nzs;

static void add_line(float *a, int *n, float v)
{
    a[(*n)++] = v;
}

static int cmp_f(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

static void grid_lines(void)
{
    static const float far_x[] = { -1800, -1200, -850, -600, -450, -360, -300, 165, 210, 250, 330, 420, 560, 780,
                                   1100, 1600 };
    static const float far_z[] = { -1900, -1300, -950, -700, -540, -430, -350, -310 };
    static const float south_z[] = { -60, -40, -20, 0, 15, 30, 50, 75, 105, 140, 190, 260, 360, 500 };
    int k, i;
    for (k = 0; k < (int)(sizeof far_x / sizeof far_x[0]); k++)
        add_line(xl, &nxl, far_x[k]);
    for (i = 0; i < 5; i++)
        add_line(xl, &nxl, TOWN_X0 + (-205.0f - TOWN_X0) * i / 5);
    for (i = 0; i < 10; i++)
        add_line(xl, &nxl, -205.0f + (TOWN_SPLIT + 205.0f) * i / 10);
    for (i = 0; i < 11; i++)
        add_line(xl, &nxl, TOWN_SPLIT + (HB_EQUAY_X - TOWN_SPLIT) * i / 11);
    for (i = 0; i <= 4; i++)
        add_line(xl, &nxl, HB_EQUAY_X + (TOWN_X1 - HB_EQUAY_X) * i / 4);
    add_line(xl, &nxl, TERM_X1);
    qsort(xl, (size_t)nxl, sizeof *xl, cmp_f);
    for (k = 0; k < (int)(sizeof far_z / sizeof far_z[0]); k++)
        add_line(zn, &nzn, far_z[k]);
    add_line(zn, &nzn, TOWN_Z1);
    add_line(zn, &nzn, TOWN_Z1 + 20.0f);
    add_line(zn, &nzn, TOWN_Z1 + 38.0f);
    add_line(zn, &nzn, APRON_Z0);
    for (k = 1; k < ROWS; k++) {
        add_line(zn, &nzn, row_front(k));
        add_line(zn, &nzn, row_front(k) + 5.0f);
    }
    qsort(zn, (size_t)nzn, sizeof *zn, cmp_f);
    add_line(zs, &nzs, APRON_Z0);
    for (k = 0; k < (int)(sizeof south_z / sizeof south_z[0]); k++)
        add_line(zs, &nzs, south_z[k]);
}

static int ground_chart[PAGED];

static int line_at(const float *a, int n, float v)     /* the cell of the lines a[n] that holds v */
{
    int i;
    for (i = 0; i + 2 < n && a[i + 1] <= v; i++)
        continue;
    return i;
}

/* The ground as the grid draws it: the height of its triangles at (x, z) (each quad cut p0-p2, as gquad does), for
 * the lightmaps' samples; the analytic height elsewhere (the flat apron and yard). */
static float mesh_h(float x, float z)
{
    const float *zl = z <= APRON_Z0 ? zn : zs;
    int nl = z <= APRON_Z0 ? nzn : nzs, i, j;
    float x0, x1, z0, z1, u, v, h00, h01, h11, h10;
    if (z > APRON_Z0 && x > -205.0f && x < TERM_X1)
        return ground_h(x, z);
    i = line_at(xl, nxl, x);
    j = line_at(zl, nl, z);
    x0 = xl[i], x1 = xl[i + 1], z0 = zl[j], z1 = zl[j + 1];
    u = clampf((x - x0) / (x1 - x0), 0, 1);
    v = clampf((z - z0) / (z1 - z0), 0, 1);
    h00 = ground_h(x0, z0), h01 = ground_h(x0, z1), h11 = ground_h(x1, z1), h10 = ground_h(x1, z0);
    /* p0 (x0 z0), p1 (x0 z1), p2 (x1 z1), p3 (x1 z0): triangles p0 p1 p2 (v >= u) and p0 p2 p3 */
    if (v >= u)
        return h00 + (h01 - h00) * v + (h11 - h01) * u;
    return h00 + (h10 - h00) * u + (h11 - h10) * v;
}

static void ground_normal(float x, float z, float *n)
{
    float e = 1.5f, hx = ground_h(x + e, z) - ground_h(x - e, z), hz = ground_h(x, z + e) - ground_h(x, z - e);
    v3(n, -hx / (2 * e), 1.0f, -hz / (2 * e));
    norm3(n);
}

static int far_cell(float x, float z)
{
    if (z < APRON_Z0 && x > -360 && x < 330)
        return C_FAR_N;
    return x < 0 ? C_FAR_W : C_FAR_E;
}

/* A quad of the grid: in the town (lightmapped, grass or a street's setts) or far (vertex-lit). */
static void grid_quad(float x0, float z0, float x1, float z1, int north)
{
    float p[4][3], uv[4][2], cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    int k, town = north && cx > TOWN_X0 && cx < TOWN_X1 && cz > TOWN_Z1, cell, mat, street = 0;
    gbatch *b;
    v3(p[0], x0, 0, z0);
    v3(p[1], x0, 0, z1);
    v3(p[2], x1, 0, z1);
    v3(p[3], x1, 0, z0);
    for (k = 0; k < 4; k++)
        p[k][1] = ground_h(p[k][0], p[k][2]);
    if (p[0][1] < -1.5f && p[1][1] < -1.5f && p[2][1] < -1.5f && p[3][1] < -1.5f)
        return;                             /* under the sea */
    for (k = 1; k < ROWS; k++) {
        float r0, r1;
        row_reach(k, &r0, &r1);
        if (cz < row_front(k) + 5.0f && cz > row_front(k) && cx > r0 - 6.0f && cx < r1 + 6.0f)
            street = 1;
    }
    if (town) {
        cell = cx < TOWN_SPLIT ? C_TOWN_W : C_TOWN_E;
        mat = street ? HB_M_PAVING : HB_M_GRASS;
    } else {
        cell = far_cell(cx, cz);
        mat = HB_M_FAR;
    }
    for (k = 0; k < 4; k++) {
        float tile = mat == HB_M_PAVING ? 4.0f : mat == HB_M_GRASS ? 20.0f : 75.0f;
        uv[k][0] = p[k][0] / tile;
        uv[k][1] = p[k][2] / tile;
    }
    b = gb_get(cell, mat, HB_LOD_ALL);
    if (town)
        occ_begin(OCC_SOLID, alb(mat == HB_M_PAVING ? HB_T_PAVING : HB_T_GRASS, 0xFFFFFFu));
    else
        occ_begin(OCC_SOLID, mat == HB_M_FAR ? 0x6A7A48u : 0);
    {
        int base = b->nv;
        gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, town ? 0xFFFFFFu : 0xD8D0B0u,
              town ? ground_chart[cell] : -1);
        /* the grid's own normals: smooth over the hill */
        for (k = 0; k < 4; k++)
            ground_normal(b->v[base + k].p[0], b->v[base + k].p[2], b->v[base + k].n);
        if (!town)                      /* the far land: olive low, dry and rocky high, pine woods and dry patches */
            for (k = 0; k < 4; k++) {
                const float *q = b->v[base + k].p;
                float y = q[1], t = smooth01((y - 25.0f) / 70.0f), w = fbm(q[0] / 180.0f, q[2] / 180.0f, 64, 311u, 3);
                float dry = fbm(q[0] / 130.0f + 9, q[2] / 130.0f + 4, 64, 312u, 2);
                uint32_t c = rgb_mix(0xF2F4E8u, 0xFFF0D8u, t);
                if (w > 0.52f)
                    c = rgb_mix(c, 0x7C9A70u, smooth01((w - 0.52f) * 5.0f));
                else if (dry > 0.56f)
                    c = rgb_mix(c, 0xFFE8B8u, smooth01((dry - 0.56f) * 5.0f));
                if (y < 3.0f)
                    c = rgb_mix(0xE8DCC0u, c, clampf(y / 3.0f, 0, 1));
                b->v[base + k].rgb = c;
            }
    }
    occ_end();
}

static void build_ground(void)
{
    int i, j;
    grid_lines();
    for (j = 0; j + 1 < nzn; j++)
        for (i = 0; i + 1 < nxl; i++)
            grid_quad(xl[i], zn[j], xl[i + 1], zn[j + 1], 1);
    /* by the sea: west of the west quay and east of the terminal */
    for (j = 0; j + 1 < nzs; j++)
        for (i = 0; i + 1 < nxl; i++) {
            float cx = 0.5f * (xl[i] + xl[i + 1]);
            if (cx > -205.0f && cx < TERM_X1)
                continue;
            grid_quad(xl[i], zs[j], xl[i + 1], zs[j + 1], 0);
        }
}

/* A flat rectangle of ground at y (the apron, the yard), its cell's ground chart, uv planar at tile metres. */
static void flat_rect(int cell, int mat, float x0, float z0, float x1, float z1, float y, float tile, int tex)
{
    gbatch *b = gb_get(cell, mat, HB_LOD_ALL);
    float p[4][3], uv[4][2];
    int k;
    v3(p[0], x0, y, z0);
    v3(p[1], x0, y, z1);
    v3(p[2], x1, y, z1);
    v3(p[3], x1, y, z0);
    for (k = 0; k < 4; k++) {
        uv[k][0] = p[k][0] / tile;
        uv[k][1] = p[k][2] / tile;
    }
    occ_begin(OCC_SOLID, alb(tex, 0xFFFFFFu));
    gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ground_chart[cell]);
    occ_end();
}

/* ---- Walls of dressed stone --------------------------------------------------------------------------------- */
/* A vertical wall from a to b (seen from outside: a on the left), y0 up to y1, in quads of at most seg metres (the
 * bumped surfaces' sun vectors are per vertex), one chart, ashlar or rubble at tile metres. Returns the chart. */
static int stone_wall(int cell, int mat, const float *a, const float *b, float y0, float y1, float seg, float tile,
                      float want)
{
    gbatch *bt = gb_get(cell, mat, HB_LOD_ALL);
    float s[3], t[3] = { 0, 1, 0 }, n[3], o[3], len;
    int ch, k, nseg;
    v3(s, b[0] - a[0], 0, b[2] - a[2]);
    len = norm3(s);
    cross3(n, s, t);
    v3(o, a[0], y0, a[2]);
    ch = chart_new(cell, o, s, t, n, len, y1 - y0);
    charts[ch].want = want;
    nseg = (int)ceilf(len / seg);
    occ_begin(OCC_SOLID, alb(mat == HB_M_ASHLAR ? HB_T_ASHLAR : HB_T_RUBBLE, 0xFFFFFFu));
    for (k = 0; k < nseg; k++) {
        float u0 = len * k / nseg, u1 = len * (k + 1) / nseg, p[4][3], uv[4][2];
        float base = (a[0] * 0.37f + a[2] * 0.71f) / tile;      /* (each wall's own start in the tile) */
        v3(p[0], a[0] + s[0] * u0, y0, a[2] + s[2] * u0);
        v3(p[1], a[0] + s[0] * u1, y0, a[2] + s[2] * u1);
        v3(p[2], a[0] + s[0] * u1, y1, a[2] + s[2] * u1);
        v3(p[3], a[0] + s[0] * u0, y1, a[2] + s[2] * u0);
        uv[0][0] = base + u0 / tile, uv[0][1] = (HB_QUAY_Y + 4.0f - y0) / tile;
        uv[1][0] = base + u1 / tile, uv[1][1] = uv[0][1];
        uv[2][0] = uv[1][0], uv[2][1] = (HB_QUAY_Y + 4.0f - y1) / tile;
        uv[3][0] = uv[0][0], uv[3][1] = uv[2][1];
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
    }
    occ_end();
    return ch;
}

/* A sloped face (the breakwater's seaward revetment): the quad a0 b0 (foot, a on the left from outside) up to a1 b1,
 * in segments, ashlar. */
static void stone_slope(int cell, const float *a0, const float *b0, const float *a1, const float *b1, float seg)
{
    gbatch *bt = gb_get(cell, HB_M_ASHLAR, HB_LOD_ALL);
    float s[3], t[3], n[3], len, h;
    int ch, k, nseg;
    v3(s, b0[0] - a0[0], b0[1] - a0[1], b0[2] - a0[2]);
    len = norm3(s);
    v3(t, a1[0] - a0[0], a1[1] - a0[1], a1[2] - a0[2]);
    h = norm3(t);
    cross3(n, s, t);
    norm3(n);
    ch = chart_new(cell, a0, s, t, n, len, h);
    nseg = (int)ceilf(len / seg);
    occ_begin(OCC_SOLID, alb(HB_T_ASHLAR, 0xFFFFFFu));
    for (k = 0; k < nseg; k++) {
        float f0 = (float)k / nseg, f1 = (float)(k + 1) / nseg, p[4][3], uv[4][2];
        int j;
        for (j = 0; j < 3; j++) {
            p[0][j] = lerpf(a0[j], b0[j], f0);
            p[1][j] = lerpf(a0[j], b0[j], f1);
            p[2][j] = lerpf(a1[j], b1[j], f1);
            p[3][j] = lerpf(a1[j], b1[j], f0);
        }
        uv[0][0] = len * f0 / 4.0f, uv[0][1] = h / 4.0f;
        uv[1][0] = len * f1 / 4.0f, uv[1][1] = h / 4.0f;
        uv[2][0] = uv[1][0], uv[2][1] = 0;
        uv[3][0] = uv[0][0], uv[3][1] = 0;
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
    }
    occ_end();
}

/* ---- Props ------------------------------------------------------------------------------------------------ */
static gbatch *props(int cell) { return gb_get(cell, HB_M_PROPS, HB_LOD_ALL); }

static void bollard(int cell, float x, float z)
{
    float c[3], r[3];
    gbatch *b = props(cell);
    occ_begin(OCC_SOLID, 0x303236u);
    v3(c, x, 0, z);
    g_prism(b, c, 0.24f, HB_QUAY_Y, HB_QUAY_Y + 0.62f, 5, 0, 0x34383Cu, uvp[PR_METAL], 0);
    v3(c, x, HB_QUAY_Y + 0.66f, z);
    v3(r, 0.34f, 0.12f, 0.34f);
    g_blob(b, c, r, 5, 2, 0x34383Cu, uvp[PR_METAL], 1u, 0.0f);
    occ_end();
}

/* a ladder down the quay's face at (x, z), the wall's outward normal (nx, nz) */
static void ladder(int cell, float x, float z, float nx, float nz)
{
    gbatch *b = props(cell);
    float tx = -nz, tz = nx, a[3], c[3];
    int k, s;
    for (s = -1; s <= 1; s += 2) {
        v3(a, x + tx * 0.25f * s + nx * 0.12f, -1.5f, z + tz * 0.25f * s + nz * 0.12f);
        v3(c, a[0], HB_QUAY_Y + 0.9f, a[2]);
        g_member(b, a, c, 0.035f, 4, 0x6A7078u, uvp[PR_METAL]);
    }
    for (k = 0; k < 5; k++) {
        float y = -0.6f + 0.6f * k;
        v3(a, x - tx * 0.25f + nx * 0.12f, y, z - tz * 0.25f + nz * 0.12f);
        v3(c, x + tx * 0.25f + nx * 0.12f, y, z + tz * 0.25f + nz * 0.12f);
        g_member(b, a, c, 0.025f, 3, 0x6A7078u, uvp[PR_METAL]);
    }
}

/* a tyre hung on the quay's face as a fender (a ring: its face and its tread), and its rope */
static void fender(int cell, float x, float z, float nx, float nz)
{
    gbatch *b = props(cell);
    float c[3], a[3], e[3], tx = -nz, tz = nx, nrm[3];
    const int N = 8;
    int k, base;
    v3(c, x + nx * 0.22f, 1.1f, z + nz * 0.22f);
    v3(nrm, nx, 0, nz);
    base = b->nv;
    for (k = 0; k < N; k++) {           /* the face: inner and outer rings; then the tread's back edge */
        float ang = 2 * HB_PI * k / N, cs = cosf(ang), sn = sinf(ang), p[3], n[3];
        v3(p, c[0] + tx * 0.24f * cs, c[1] + 0.24f * sn, c[2] + tz * 0.24f * cs);
        gv(b, p, nrm, 0x1C1C1Eu, uvp[PR_RUBBER][0], uvp[PR_RUBBER][1]);
        v3(p, c[0] + tx * 0.52f * cs, c[1] + 0.52f * sn, c[2] + tz * 0.52f * cs);
        gv(b, p, nrm, 0x1C1C1Eu, uvp[PR_RUBBER][2], uvp[PR_RUBBER][1]);
        v3(n, tx * cs, sn, tz * cs);
        v3(p, c[0] + tx * 0.52f * cs - nx * 0.22f, c[1] + 0.52f * sn, c[2] + tz * 0.52f * cs - nz * 0.22f);
        gv(b, p, n, 0x1C1C1Eu, uvp[PR_RUBBER][2], uvp[PR_RUBBER][3]);
        v3(p, c[0] + tx * 0.52f * cs, c[1] + 0.52f * sn, c[2] + tz * 0.52f * cs);
        gv(b, p, n, 0x1C1C1Eu, uvp[PR_RUBBER][2], uvp[PR_RUBBER][1]);
    }
    for (k = 0; k < N; k++) {
        int i = base + 4 * k, j = base + 4 * ((k + 1) % N);
        gtri(b, i, i + 1, j + 1);       /* (facing out: the ring's face) */
        gtri(b, i, j + 1, j);
        gtri(b, i + 3, i + 2, j + 2);   /* the tread */
        gtri(b, i + 3, j + 2, j + 3);
    }
    {   /* which way round: face the normal */
        int t;
        for (t = b->ni - N * 12; t < b->ni; t += 3) {
            float *p0 = b->v[b->ix[t]].p, *p1 = b->v[b->ix[t + 1]].p, *p2 = b->v[b->ix[t + 2]].p, e1[3], e2[3], cr[3], m[3];
            v3(e1, p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]);
            v3(e2, p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]);
            cross3(cr, e1, e2);
            v3(m, (p0[0] + p1[0] + p2[0]) / 3 - c[0] + nx * 0.3f, (p0[1] + p1[1] + p2[1]) / 3 - c[1],
               (p0[2] + p1[2] + p2[2]) / 3 - c[2] + nz * 0.3f);
            if (dot3(cr, m) < 0) {
                uint16_t q = b->ix[t + 1];
                b->ix[t + 1] = b->ix[t + 2];
                b->ix[t + 2] = q;
            }
        }
    }
    v3(a, c[0], 1.62f, c[2]);
    v3(e, x - nx * 0.4f, HB_QUAY_Y + 0.05f, z - nz * 0.4f);
    g_member(b, a, e, 0.03f, 3, 0xB8A880u, uvp[PR_ROPE]);
}

static void rope(int cell, const float *a, const float *b)
{
    float m[3];
    v3(m, 0.5f * (a[0] + b[0]), 0.5f * (a[1] + b[1]) - 0.35f, 0.5f * (a[2] + b[2]));    /* a little sag */
    g_member(props(cell), a, m, 0.04f, 3, 0xD8C8A0u, uvp[PR_ROPE]);
    g_member(props(cell), m, b, 0.04f, 3, 0xD8C8A0u, uvp[PR_ROPE]);
}

/* the fishing boats' mooring lines: bow and stern to bollards on the quay (the boats ride a hand's breadth) */
static void mooring_lines(void)
{
    int k, e;
    for (k = 0; k < HB_FISH; k++)
        for (e = -1; e <= 1; e += 2) {
            float x = hb_fish_x[k], a[3], b[3];
            int cell = x < QUAY_SPLIT ? C_QUAY_W : C_QUAY_E;
            float bx = -198.0f + 16.0f * floorf((x + e * 6.0f + 198.0f) / 16.0f + 0.5f);     /* the nearest bollard */
            v3(a, bx, HB_QUAY_Y + 0.5f, HB_NQUAY_Z - 1.0f);
            v3(b, x + e * 5.6f, 2.0f, HB_FISH_Z - 1.4f);
            rope(cell, a, b);
        }
}

/* Trees: a near model (and its shadow) and a far one, by the cell's distance (t_harb.c). */
static void cypress(int cell, float x, float z, float hgt)
{
    float c[3], cc[3], r[3], y = ground_h(x, z);
    gbatch *b = gb_get(cell, HB_M_PROPS, HB_LOD_NEAR);
    occ_begin(OCC_SOFT, 0x2E4A2Au);
    v3(cc, x, y + 0.4f + hgt * 0.46f, z);
    v3(r, hgt * 0.15f, hgt * 0.50f, hgt * 0.15f);
    g_blob(b, cc, r, 5, 4, 0x6A9A5Au, uvp[PR_PINE], (uint32_t)(x * 13 + z), 0.12f);
    occ_end();
    v3(c, x, 0, z);
    g_cone(gb_get(cell, HB_M_PROPS, HB_LOD_FAR), c, hgt * 0.16f, y, y + hgt * 1.0f, 4, 0.4f, 0x6A9A5Au, uvp[PR_PINE], 0);
}

static void pine(int cell, float x, float z, float hgt)
{
    float c[3], r[3], y = ground_h(x, z), lean = 0.6f * (hashf((uint32_t)(x * 7 + z), 401) - 0.5f);
    gbatch *b = gb_get(cell, HB_M_PROPS, HB_LOD_NEAR);
    float a[3], e[3];
    occ_begin(OCC_SOFT, 0x40603Au);
    v3(a, x, y - 0.2f, z);
    v3(e, x + lean, y + hgt * 0.7f, z);
    g_member(b, a, e, 0.22f, 3, 0x8A6A4Eu, uvp[PR_BARK]);
    v3(c, x + lean, y + hgt * 0.80f, z);
    v3(r, hgt * 0.40f, hgt * 0.20f, hgt * 0.36f);
    g_blob(b, c, r, 7, 3, 0x7AAA62u, uvp[PR_PINE], (uint32_t)(x * 31 + z), 0.25f);
    occ_end();
    g_blob(gb_get(cell, HB_M_PROPS, HB_LOD_FAR), c, r, 4, 2, 0x7AAA62u, uvp[PR_PINE], 1u, 0.0f);
}

/* ---- The quays ---------------------------------------------------------------------------------------------- */
static void build_quays(void)
{
    float a[3], b[3];
    int k;
    /* the apron (setts) and the terminal's yard (asphalt) */
    flat_rect(C_QUAY_W, HB_M_PAVING, -205.0f, APRON_Z0, QUAY_SPLIT, HB_NQUAY_Z, HB_QUAY_Y, 4.0f, HB_T_PAVING);
    flat_rect(C_QUAY_E, HB_M_PAVING, QUAY_SPLIT, APRON_Z0, HB_EQUAY_X, HB_NQUAY_Z, HB_QUAY_Y, 4.0f, HB_T_PAVING);
    flat_rect(C_TERM_N, HB_M_ASPHALT, HB_EQUAY_X, APRON_Z0, TERM_X1, TERM_SPLIT, HB_QUAY_Y, 16.0f, HB_T_ASPHALT);
    flat_rect(C_TERM_S, HB_M_ASPHALT, HB_EQUAY_X, TERM_SPLIT, TERM_X1, HB_EQUAY_Z1, HB_QUAY_Y, 16.0f, HB_T_ASPHALT);
    /* the town quay's wall, facing the basin (south) */
    v3(a, -205.0f, 0, HB_NQUAY_Z);
    v3(b, QUAY_SPLIT, 0, HB_NQUAY_Z);
    stone_wall(C_QUAY_W, HB_M_ASHLAR, a, b, WALL_LOW, HB_QUAY_Y, 6.0f, 4.0f, 1.6f);
    v3(a, QUAY_SPLIT, 0, HB_NQUAY_Z);
    v3(b, HB_EQUAY_X, 0, HB_NQUAY_Z);
    stone_wall(C_QUAY_E, HB_M_ASHLAR, a, b, WALL_LOW, HB_QUAY_Y, 6.0f, 4.0f, 1.6f);
    /* the west quay, facing east, south to the coast */
    v3(a, -205.0f, 0, WQUAY_Z1 + 6.0f);
    v3(b, -205.0f, 0, HB_NQUAY_Z);
    stone_wall(C_QUAY_W, HB_M_ASHLAR, a, b, WALL_LOW, HB_QUAY_Y, 6.0f, 4.0f, 1.4f);
    /* the terminal's walls: its quay facing west, its south end facing the sea */
    v3(a, HB_EQUAY_X, 0, HB_NQUAY_Z);
    v3(b, HB_EQUAY_X, 0, TERM_SPLIT);
    stone_wall(C_TERM_N, HB_M_ASHLAR, a, b, WALL_LOW, HB_QUAY_Y, 6.0f, 4.0f, 1.4f);
    v3(a, HB_EQUAY_X, 0, TERM_SPLIT);
    v3(b, HB_EQUAY_X, 0, HB_EQUAY_Z1);
    stone_wall(C_TERM_S, HB_M_ASHLAR, a, b, WALL_LOW, HB_QUAY_Y, 6.0f, 4.0f, 1.4f);
    v3(a, HB_EQUAY_X, 0, HB_EQUAY_Z1);
    v3(b, TERM_X1 + 8.0f, 0, HB_EQUAY_Z1);
    stone_wall(C_TERM_S, HB_M_ASHLAR, a, b, WALL_LOW, HB_QUAY_Y, 8.0f, 4.0f, 1.0f);
    /* bollards, ladders and fenders along the town quay and the terminal */
    for (k = 0; k < 12; k++) {
        float x = -198.0f + 16.0f * k;
        int cell = x < QUAY_SPLIT ? C_QUAY_W : C_QUAY_E;
        bollard(cell, x, HB_NQUAY_Z - 1.0f);
        if (k % 3 == 1)
            ladder(cell, x + 7.0f, HB_NQUAY_Z, 0, 1);
        else
            fender(cell, x + 7.0f, HB_NQUAY_Z, 0, 1);
    }
    for (k = 0; k < 7; k++) {
        float z = -32.0f + 20.0f * k;
        int cell = z < TERM_SPLIT ? C_TERM_N : C_TERM_S;
        bollard(cell, HB_EQUAY_X + 1.0f, z);
        fender(cell, HB_EQUAY_X, z + 10.0f, -1, 0);
    }
    /* the crane rails along the terminal's quay */
    for (k = 0; k < 2; k++) {
        float x = k ? HB_CRANE_LAND_X : HB_CRANE_SEA_X, lo[3], hi[3];
        int half;
        for (half = 0; half < 2; half++) {
            v3(lo, x - 0.25f, HB_QUAY_Y, half ? TERM_SPLIT : -78.0f);
            v3(hi, x + 0.25f, HB_QUAY_Y + 0.06f, half ? 93.0f : TERM_SPLIT);
            g_box(props(half ? C_TERM_S : C_TERM_N), lo, hi, 1 | 2 | 8, 0x50545Au, uvp[PR_METAL]);
        }
    }
    /* the pontoon for the sailing boats: a deck on floats, piles */
    {
        float lo[3], hi[3];
        gbatch *b2 = props(C_QUAY_W);
        occ_begin(OCC_SOLID, 0x8A7050u);
        v3(lo, HB_PONTOON_X - 1.5f, 0.15f, HB_NQUAY_Z);
        v3(hi, HB_PONTOON_X + 1.5f, 0.65f, 14.0f);
        g_box(b2, lo, hi, 1 | 2 | 8 | 32, 0xD8C8A8u, uvp[PR_WOOD]);
        occ_end();
        for (k = 0; k < 4; k++) {
            float c[3];
            v3(c, HB_PONTOON_X + (k & 1 ? 1.9f : -1.9f), 0, -20.0f + 16.0f * (k >> 1));
            g_prism(b2, c, 0.22f, -1.0f, 3.0f, 5, 0, 0x6A5A48u, uvp[PR_WOOD], 1);
        }
    }
}

/* ---- The breakwater and the lighthouse ---------------------------------------------------------------------- */
static const float bw_pts[4][2] = { { -250.0f, 28.0f }, { -175.0f, 112.0f }, { -62.0f, 158.0f },
                                    { HB_LIGHT_X, HB_LIGHT_Z } };
#define BW_HALF 5.0f

static void build_breakwater(void)
{
    int k;
    /* each leg: the walk (setts), the inner face (ashlar), the parapet on the seaward side, the revetment below */
    for (k = 0; k < 3; k++) {
        const float *a = bw_pts[k], *b = bw_pts[k + 1];
        float d[3], n[3], up[3] = { 0, 1, 0 }, ia[3], ib[3], oa[3], ob[3], ext0 = k ? 0.0f : 0.0f, ext1 = k == 2 ? 0 : 2.6f;
        float len;
        v3(d, b[0] - a[0], 0, b[1] - a[1]);
        len = norm3(d);
        (void)len;
        cross3(n, d, up);               /* to the right walking from a to b: the harbour's side (north-east) */
        n[0] = -n[0], n[2] = -n[2];     /* (made to point into the basin) */
        if (n[2] > 0) {
            n[0] = -n[0];
            n[2] = -n[2];
        }
        /* inner (harbour) edge and outer (sea) edge, the leg run on a little past its end (no gap at the bend) */
        v3(ia, a[0] + n[0] * BW_HALF - d[0] * ext0, 0, a[1] + n[2] * BW_HALF - d[2] * ext0);
        v3(ib, b[0] + n[0] * BW_HALF + d[0] * ext1, 0, b[1] + n[2] * BW_HALF + d[2] * ext1);
        v3(oa, a[0] - n[0] * BW_HALF - d[0] * ext0, 0, a[1] - n[2] * BW_HALF - d[2] * ext0);
        v3(ob, b[0] - n[0] * BW_HALF + d[0] * ext1, 0, b[1] - n[2] * BW_HALF + d[2] * ext1);
        {   /* the walk */
            gbatch *bt = gb_get(C_BREAK, HB_M_PAVING, HB_LOD_ALL);
            float p[4][3], uv[4][2], s[3], t[3], nn[3] = { 0, 1, 0 }, o[3], ls, lt;
            int ch, j;
            v3(p[0], oa[0], HB_BW_Y, oa[2]);
            v3(p[1], ia[0], HB_BW_Y, ia[2]);
            v3(p[2], ib[0], HB_BW_Y, ib[2]);
            v3(p[3], ob[0], HB_BW_Y, ob[2]);
            /* (anticlockwise from above: outer a, inner a, inner b, outer b, if the inner side is on the left) */
            v3(s, ob[0] - oa[0], 0, ob[2] - oa[2]);
            ls = norm3(s);
            v3(t, ia[0] - oa[0], 0, ia[2] - oa[2]);
            lt = norm3(t);
            {
                float cr[3];
                cross3(cr, s, t);
                if (cr[1] > 0) {        /* (seen from above it turns the other way: swap) */
                    float q[3];
                    memcpy(q, p[1], 12);
                    memcpy(p[1], p[3], 12);
                    memcpy(p[3], q, 12);
                }
            }
            v3(o, oa[0], HB_BW_Y, oa[2]);
            ch = chart_new(C_BREAK, o, s, t, nn, ls, lt);
            charts[ch].want = 0.7f;
            for (j = 0; j < 4; j++) {
                uv[j][0] = p[j][0] / 4.0f;
                uv[j][1] = p[j][2] / 4.0f;
            }
            occ_begin(OCC_SOLID, alb(HB_T_PAVING, 0xFFFFFFu));
            gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
            occ_end();
        }
        /* the inner face, from the walk down into the water */
        stone_wall(C_BREAK, HB_M_ASHLAR, ib, ia, WALL_LOW, HB_BW_Y, 6.0f, 4.0f, 1.2f);
        /* the parapet: its inner face, its top, its outer face down the revetment */
        {
            float pa[3], pb[3], qa[3], qb[3], f0[3], f1[3];
            v3(pa, oa[0] + n[0] * 1.2f, 0, oa[2] + n[2] * 1.2f);
            v3(pb, ob[0] + n[0] * 1.2f, 0, ob[2] + n[2] * 1.2f);
            stone_wall(C_BREAK, HB_M_ASHLAR, pa, pb, HB_BW_Y, HB_BW_Y + 1.4f, 6.0f, 4.0f, 0.8f);
            v3(qa, oa[0], HB_BW_Y + 1.4f, oa[2]);
            v3(qb, ob[0], HB_BW_Y + 1.4f, ob[2]);
            v3(f0, pa[0], HB_BW_Y + 1.4f, pa[2]);
            v3(f1, pb[0], HB_BW_Y + 1.4f, pb[2]);
            stone_slope(C_BREAK, f0, f1, qa, qb, 8.0f);
            /* the revetment: from the parapet's outer foot down at 1:1.4 into the sea */
            v3(f0, oa[0] - n[0] * 9.0f, WALL_LOW, oa[2] - n[2] * 9.0f);
            v3(f1, ob[0] - n[0] * 9.0f, WALL_LOW, ob[2] - n[2] * 9.0f);
            v3(qa, oa[0], HB_BW_Y + 1.4f, oa[2]);
            v3(qb, ob[0], HB_BW_Y + 1.4f, ob[2]);
            stone_slope(C_BREAK, f1, f0, qb, qa, 7.0f);
        }
    }
    /* the head: a round platform of ashlar round the lighthouse */
    {
        const int N = 12;
        float c[3];
        v3(c, HB_LIGHT_X, 0, HB_LIGHT_Z);
        for (k = 0; k < N; k++) {
            float a0 = 2 * HB_PI * k / N, a1 = 2 * HB_PI * (k + 1) / N, p0[3], p1[3];
            v3(p0, c[0] + 9.0f * cosf(a1), 0, c[2] + 9.0f * sinf(a1));
            v3(p1, c[0] + 9.0f * cosf(a0), 0, c[2] + 9.0f * sinf(a0));
            stone_wall(C_BREAK, HB_M_ASHLAR, p1, p0, WALL_LOW, HB_BW_Y, 6.0f, 4.0f, 1.0f);
        }
        {
            gbatch *bt = gb_get(C_BREAK, HB_M_PAVING, HB_LOD_ALL);
            float s[3] = { 1, 0, 0 }, t[3] = { 0, 0, 1 }, nn[3] = { 0, 1, 0 }, o[3];
            int ch, f;
            v3(o, c[0] - 9, HB_BW_Y, c[2] - 9);
            ch = chart_new(C_BREAK, o, s, t, nn, 18, 18);
            occ_begin(OCC_SOLID, alb(HB_T_PAVING, 0xFFFFFFu));
            f = gv(bt, (float[3]){ c[0], HB_BW_Y, c[2] }, nn, 0xFFFFFFu, c[0] / 4, c[2] / 4);
            bt->v[f].chart = ch;
            for (k = 0; k < N; k++) {
                float a0 = 2 * HB_PI * k / N, p[3];
                int i;
                v3(p, c[0] + 9.0f * cosf(a0), HB_BW_Y, c[2] + 9.0f * sinf(a0));
                i = gv(bt, p, nn, 0xFFFFFFu, p[0] / 4, p[2] / 4);
                bt->v[i].chart = ch;
                v3(bt->v[i].tan, 1, 0, 0);
                v3(bt->v[i].bit, 0, 0, 1);
            }
            for (k = 0; k < N; k++)
                gtri(bt, f, f + 1 + (k + 1) % N, f + 1 + k);
            occ_end();
        }
    }
    /* the lighthouse: an octagonal stone base, a white tapering tower, the gallery, the lantern, its red cap */
    {
        const int N = 8;
        float y0 = HB_BW_Y, y1 = HB_BW_Y + 3.2f, c[3];
        gbatch *b = props(C_BREAK);
        for (k = 0; k < N; k++) {
            float a0 = 2 * HB_PI * (k + 0.5f) / N, a1 = 2 * HB_PI * (k + 1.5f) / N, p0[3], p1[3];
            v3(p0, HB_LIGHT_X + 4.2f * cosf(a1), 0, HB_LIGHT_Z + 4.2f * sinf(a1));
            v3(p1, HB_LIGHT_X + 4.2f * cosf(a0), 0, HB_LIGHT_Z + 4.2f * sinf(a0));
            stone_wall(C_BREAK, HB_M_ASHLAR, p1, p0, y0, y1, 4.0f, 2.5f, 1.4f);
        }
        occ_begin(OCC_SOLID, 0xF0F0EEu);
        {   /* the tower: rings tapering, white, a red band under the gallery */
            const int RN = 12, RR = 6;
            int i, j, base = b->nv;
            for (j = 0; j <= RR; j++) {
                float t = j >= RR - 1 ? (j == RR ? 1.0f : 0.86f) : (float)j / (RR - 2) * 0.86f;
                float y = y1 + t * (HB_LIGHT_H - 2.2f), r = lerpf(3.2f, 2.1f, t);
                for (i = 0; i <= RN; i++) {
                    float a = 2 * HB_PI * i / RN, p[3], nm[3];
                    uint32_t col = j >= RR - 1 ? 0xC8302Au : 0xF6F6F2u;
                    v3(p, HB_LIGHT_X + r * cosf(a), y, HB_LIGHT_Z + r * sinf(a));
                    v3(nm, cosf(a), 0.08f, sinf(a));
                    norm3(nm);
                    gv(b, p, nm, col, lerpf(uvp[PR_WHITE][0], uvp[PR_WHITE][2], (float)i / RN), uvp[PR_WHITE][1]);
                }
            }
            for (j = 0; j < RR; j++)
                for (i = 0; i < RN; i++) {
                    int a = base + j * (RN + 1) + i, bb = a + RN + 1;
                    gtri(b, a, bb, a + 1);
                    gtri(b, a + 1, bb, bb + 1);
                }
        }
        {
            float yl = y1 + HB_LIGHT_H - 2.2f;
            v3(c, HB_LIGHT_X, 0, HB_LIGHT_Z);
            g_prism(b, c, 3.0f, yl, yl + 0.35f, 12, 0, 0x2A2C30u, uvp[PR_METAL], 1);      /* the gallery */
            g_prism(b, c, 1.55f, yl + 0.35f, yl + 2.6f, 8, 0, 0xFFFFFFu, uvp[PR_GLASS], 0);   /* the lantern */
            g_cone(b, c, 1.9f, yl + 2.6f, yl + 4.0f, 10, 0, 0xC82A22u, uvp[PR_WHITE], 1);  /* its cap, red */
            g_prism(b, c, 0.08f, yl + 4.0f, yl + 5.0f, 4, 0, 0x2A2C30u, uvp[PR_METAL], 0);
            /* the gallery's rail */
            for (k = 0; k < 8; k++) {
                float a0 = 2 * HB_PI * k / 8, a1 = 2 * HB_PI * (k + 1) / 8, p0[3], p1[3];
                v3(p0, HB_LIGHT_X + 2.9f * cosf(a0), yl + 1.3f, HB_LIGHT_Z + 2.9f * sinf(a0));
                v3(p1, HB_LIGHT_X + 2.9f * cosf(a1), yl + 1.3f, HB_LIGHT_Z + 2.9f * sinf(a1));
                g_member(b, p0, p1, 0.04f, 3, 0x2A2C30u, uvp[PR_METAL]);
                v3(p1, p0[0], yl + 0.35f, p0[2]);
                g_member(b, p0, p1, 0.035f, 3, 0x2A2C30u, uvp[PR_METAL]);
            }
            /* the door at the foot, a window or two up the tower: dark patches painted in the colours */
        }
        occ_end();
    }
}

/* ---- Buildings ---------------------------------------------------------------------------------------------- */
/* A wall from a to b (seen from outside, a on the left), y0 up h, a facade strip wrapping along it from bay u0:
 * the first two storeys one quad (the strip's height), a third the strip's upper half, a parapet a sliver of its
 * top; its own chart. */
static int strip_wall(int cell, const float *a, const float *b, float y0, float h, int strip, float u0, uint32_t tint)
{
    gbatch *bt = gb_get(cell, HB_M_FACADE, HB_LOD_ALL);
    float s[3], t[3] = { 0, 1, 0 }, nn[3], o[3], len, cu[4], u1, y = y0;
    float vb = 0, vt = 0;
    int ch, part = 0;
    v3(s, b[0] - a[0], 0, b[2] - a[2]);
    len = norm3(s);
    cross3(nn, s, t);
    v3(o, a[0], y0, a[2]);
    ch = chart_new(cell, o, s, t, nn, len, h);
    facade_uv(strip, cu);
    u1 = u0 + len / 24.0f;
    occ_begin(OCC_SOLID, alb(HB_T_FACADE, tint));
    while (y < y0 + h - 0.01f) {
        float top, p[4][3], uv[4][2], vm = 0.5f * (cu[1] + cu[3]);
        if (part == 0)
            top = fminf(y0 + 6.3f, y0 + h), vb = cu[3], vt = cu[3] - (cu[3] - cu[1]) * (top - y) / 6.3f;
        else if (part == 1 && y0 + h - y > 1.5f)
            top = fminf(y + 3.0f, y0 + h), vb = vm, vt = vm - (vm - cu[1]) * (top - y) / 3.0f;
        else
            top = y0 + h, vb = cu[1] + 0.01f, vt = cu[1];
        v3(p[0], a[0], y, a[2]);
        v3(p[1], b[0], y, b[2]);
        v3(p[2], b[0], top, b[2]);
        v3(p[3], a[0], top, a[2]);
        uv[0][0] = u0, uv[0][1] = vb;
        uv[1][0] = u1, uv[1][1] = vb;
        uv[2][0] = u1, uv[2][1] = vt;
        uv[3][0] = u0, uv[3][1] = vt;
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, tint, ch);
        y = top;
        part++;
    }
    occ_end();
    return ch;
}

/* A shed's wall from a to b, y0 up h, of n panels of the shed atlas's cells (8 m each), its own chart. */
static int shed_wall(int cell, const float *a, const float *b, float y0, float h, int n, const int *cells)
{
    gbatch *bt = gb_get(cell, HB_M_SHED, HB_LOD_ALL);
    float s[3], t[3] = { 0, 1, 0 }, nn[3], o[3], len;
    int ch, k;
    v3(s, b[0] - a[0], 0, b[2] - a[2]);
    len = norm3(s);
    cross3(nn, s, t);
    v3(o, a[0], y0, a[2]);
    ch = chart_new(cell, o, s, t, nn, len, h);
    occ_begin(OCC_SOLID, alb(HB_T_SHED, 0xFFFFFFu));
    for (k = 0; k < n; k++) {
        float u0 = len * k / n, u1 = len * (k + 1) / n, cu[4], p[4][3], uv[4][2], vt;
        shed_uv(cells[k], cu);
        vt = cu[3] - (cu[3] - cu[1]) * fminf(h / 8.0f, 1.0f);
        v3(p[0], a[0] + s[0] * u0, y0, a[2] + s[2] * u0);
        v3(p[1], a[0] + s[0] * u1, y0, a[2] + s[2] * u1);
        v3(p[2], a[0] + s[0] * u1, y0 + h, a[2] + s[2] * u1);
        v3(p[3], a[0] + s[0] * u0, y0 + h, a[2] + s[2] * u0);
        uv[0][0] = cu[0], uv[0][1] = cu[3];
        uv[1][0] = cu[2], uv[1][1] = cu[3];
        uv[2][0] = cu[2], uv[2][1] = vt;
        uv[3][0] = cu[0], uv[3][1] = vt;
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
    }
    occ_end();
    return ch;
}

/* A plane face (a roof's), corners anticlockwise from outside (p0 p1 along the eave), its own chart, uv planar at
 * tile metres across the eave and up the slope; a triangle when p3 is NULL. */
static void roof_face(int cell, int mat, const float *p0, const float *p1, const float *p2, const float *p3,
                      uint32_t tint, float tile, int tex)
{
    gbatch *bt = gb_get(cell, mat, HB_LOD_ALL);
    float s[3], t[3], n[3], o[3], ls, lt, e[3];
    int ch, k;
    v3(s, p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]);
    ls = norm3(s);
    v3(e, (p3 ? p3 : p2)[0] - p0[0], (p3 ? p3 : p2)[1] - p0[1], (p3 ? p3 : p2)[2] - p0[2]);
    cross3(n, s, e);
    norm3(n);
    cross3(t, n, s);
    lt = 0;
    {
        const float *q[4] = { p0, p1, p2, p3 };
        for (k = 0; k < (p3 ? 4 : 3); k++) {
            float d[3], v;
            v3(d, q[k][0] - p0[0], q[k][1] - p0[1], q[k][2] - p0[2]);
            v = dot3(d, t);
            if (v > lt)
                lt = v;
        }
    }
    memcpy(o, p0, 12);
    /* (a hip's end leans in: its chart starts at the eave's left end, wide as the eave) */
    ch = chart_new(cell, o, s, t, n, ls, lt > 0.1f ? lt : 0.1f);
    occ_begin(OCC_SOLID, alb(tex, tint));
    {
        const float *q[4] = { p0, p1, p2, p3 };
        float uv[4][2];
        for (k = 0; k < (p3 ? 4 : 3); k++) {
            float d[3];
            v3(d, q[k][0] - p0[0], q[k][1] - p0[1], q[k][2] - p0[2]);
            uv[k][0] = dot3(d, s) / tile;
            uv[k][1] = -dot3(d, t) / tile;
        }
        if (p3)
            gquad(bt, p0, p1, p2, p3, (const float (*)[2])uv, tint, ch);
        else
            gtri3(bt, p0, p1, p2, (const float (*)[2])uv, tint, ch);
    }
    occ_end();
}

static const uint32_t wash[6] = { 0xFFFFFFu, 0xFFFFFFu, 0xFFF6E2u, 0xFFFFFFu, 0xF8E8C8u, 0xEEF2F8u };
static const uint32_t tiles[4] = { 0xFFFFFFu, 0xF4E4DCu, 0xFFF0E0u, 0xE8D8D0u };

/* A house: front (south) at z, x0 to x1, depth d, base y (the street's), storeys, a hip roof of terracotta or a flat
 * one behind a parapet; whitewash (tinted a little now and then) with blue or green shutters, or stone. Its back is
 * never seen from the harbour: none. */
static void house(int cell, float x0, float x1, float z, float d, float y, int storeys, int flat, int stone,
                  uint32_t seed)
{
    float h = 3.0f * storeys + (flat ? 0.7f : 0.3f), w = x1 - x0, a[3], b[3], u0 = (float)(hash32(seed) % 8u) / 8.0f;
    uint32_t tint = stone ? 0xFFFFFFu : wash[hash32(seed + 1) % 6];
    int strip = stone ? FS_STONE : (hash32(seed + 2) & 1 ? FS_BLUE : FS_GREEN);
    y -= 0.3f;
    h += 0.3f;
    v3(a, x0, 0, z), v3(b, x1, 0, z);
    strip_wall(cell, a, b, y, h, strip, u0, tint);
    v3(a, x1, 0, z), v3(b, x1, 0, z - d);
    strip_wall(cell, a, b, y, h, stone ? FS_STONE : FS_SIDE, u0 + 0.3f, tint);
    v3(a, x0, 0, z - d), v3(b, x0, 0, z);
    strip_wall(cell, a, b, y, h, stone ? FS_STONE : FS_SIDE, u0 + 0.6f, tint);
    if (flat) {
        float p[4][3], cu[4], uv[4][2];
        gbatch *bt = gb_get(cell, HB_M_FACADE, HB_LOD_ALL);
        float s2[3] = { 1, 0, 0 }, t2[3] = { 0, 0, -1 }, n[3] = { 0, 1, 0 }, o[3];
        int ch;
        facade_uv(FS_SIDE, cu);
        v3(p[0], x0, y + h - 0.6f, z);
        v3(p[1], x1, y + h - 0.6f, z);
        v3(p[2], x1, y + h - 0.6f, z - d);
        v3(p[3], x0, y + h - 0.6f, z - d);
        uv[0][0] = 0.02f, uv[0][1] = cu[1] + 0.004f;
        uv[1][0] = 0.10f, uv[1][1] = cu[1] + 0.004f;
        uv[2][0] = 0.10f, uv[2][1] = cu[1] + 0.012f;
        uv[3][0] = 0.02f, uv[3][1] = cu[1] + 0.012f;
        v3(o, x0, y + h - 0.6f, z);
        ch = chart_new(cell, o, s2, t2, n, w, d);
        occ_begin(OCC_SOLID, alb(HB_T_FACADE, tint));
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, rgb_scale(tint, 0.9f), ch);
        occ_end();
    } else {
        /* a hip roof: ridge along the longer side, 24 degrees, eaves out 0.4 m */
        float o = 0.4f, ex0 = x0 - o, ex1 = x1 + o, ez0 = z + o, ez1 = z - d - o, ye = y + h, rise;
        float p0[3], p1[3], p2[3], p3[3];
        uint32_t tt = tiles[hash32(seed + 5) & 3];
        if (w >= d) {
            float half = 0.5f * (ez0 - ez1), r0 = ex0 + half, r1 = ex1 - half, zm = 0.5f * (ez0 + ez1);
            rise = half * 0.45f;
            if (r1 < r0) r0 = r1 = 0.5f * (ex0 + ex1);
            v3(p0, ex0, ye, ez0), v3(p1, ex1, ye, ez0), v3(p2, r1, ye + rise, zm), v3(p3, r0, ye + rise, zm);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, p3, tt, 3.0f, HB_T_ROOF);            /* south */
            v3(p0, ex1, ye, ez1), v3(p1, ex0, ye, ez1), v3(p2, r0, ye + rise, zm), v3(p3, r1, ye + rise, zm);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, p3, tt, 3.0f, HB_T_ROOF);            /* north */
            v3(p0, ex1, ye, ez0), v3(p1, ex1, ye, ez1), v3(p2, r1, ye + rise, zm);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, tt, 3.0f, HB_T_ROOF);          /* east */
            v3(p0, ex0, ye, ez1), v3(p1, ex0, ye, ez0), v3(p2, r0, ye + rise, zm);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, tt, 3.0f, HB_T_ROOF);          /* west */
        } else {
            float half = 0.5f * (ex1 - ex0), r0 = ez0 - half, r1 = ez1 + half, xm = 0.5f * (ex0 + ex1);
            rise = half * 0.45f;
            if (r1 > r0) r0 = r1 = 0.5f * (ez0 + ez1);
            v3(p0, ex1, ye, ez0), v3(p1, ex1, ye, ez1), v3(p2, xm, ye + rise, r1), v3(p3, xm, ye + rise, r0);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, p3, tt, 3.0f, HB_T_ROOF);            /* east */
            v3(p0, ex0, ye, ez1), v3(p1, ex0, ye, ez0), v3(p2, xm, ye + rise, r0), v3(p3, xm, ye + rise, r1);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, p3, tt, 3.0f, HB_T_ROOF);            /* west */
            v3(p0, ex0, ye, ez0), v3(p1, ex1, ye, ez0), v3(p2, xm, ye + rise, r0);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, tt, 3.0f, HB_T_ROOF);          /* south */
            v3(p0, ex1, ye, ez1), v3(p1, ex0, ye, ez1), v3(p2, xm, ye + rise, r1);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, tt, 3.0f, HB_T_ROOF);          /* north */
        }
    }
}

/* a garden wall of rubble along a street's north edge, x0 to x1, from the street to over the ground behind */
static void garden_wall(int cell, float x0, float x1, float z, float y)
{
    float a[3], b[3], top = fmaxf(ground_h(0.5f * (x0 + x1), z - 2.0f), y) + 1.5f;
    v3(a, x0, 0, z);
    v3(b, x1, 0, z);
    stone_wall(cell, HB_M_RUBBLE, a, b, y - 0.3f, top, 5.0f, 3.0f, 1.0f);
    {
        float p[4][3], uv[4][2];
        gbatch *bt = gb_get(cell, HB_M_RUBBLE, HB_LOD_ALL);
        float s[3] = { 1, 0, 0 }, t[3] = { 0, 0, -1 }, n[3] = { 0, 1, 0 }, o[3];
        int ch;
        v3(p[0], x0, top, z);
        v3(p[1], x1, top, z);
        v3(p[2], x1, top, z - 0.5f);
        v3(p[3], x0, top, z - 0.5f);
        uv[0][0] = x0 / 3, uv[0][1] = 0, uv[1][0] = x1 / 3, uv[1][1] = 0;
        uv[2][0] = x1 / 3, uv[2][1] = 0.17f, uv[3][0] = x0 / 3, uv[3][1] = 0.17f;
        v3(o, x0, top, z);
        ch = chart_new(cell, o, s, t, n, x1 - x0, 0.5f);
        charts[ch].want = 0.5f;
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
    }
}

static void church(int cell, float cx, float z, float y)
{
    float a[3], b[3], x0 = cx - 7, x1 = cx + 7, d = 22, h = 10;
    v3(a, x0, 0, z), v3(b, x1, 0, z);
    strip_wall(cell, a, b, y - 0.3f, h, FS_SIDE, 0.1f, 0xFFFFFFu);
    v3(a, x1, 0, z), v3(b, x1, 0, z - d);
    strip_wall(cell, a, b, y - 0.3f, h, FS_SIDE, 0.4f, 0xFFFFFFu);
    v3(a, x0, 0, z - d), v3(b, x0, 0, z);
    strip_wall(cell, a, b, y - 0.3f, h, FS_SIDE, 0.7f, 0xFFFFFFu);
    {   /* a gable roof along the nave, and the gable over the front */
        float p0[3], p1[3], p2[3], p3[3], ye = y - 0.3f + h, rise = 4.2f;
        v3(p0, x1 + 0.4f, ye, z + 0.4f), v3(p1, x1 + 0.4f, ye, z - d - 0.4f), v3(p2, cx, ye + rise, z - d - 0.4f),
            v3(p3, cx, ye + rise, z + 0.4f);
        roof_face(cell, HB_M_ROOF, p0, p1, p2, p3, 0xFFFFFFu, 3.0f, HB_T_ROOF);
        v3(p0, x0 - 0.4f, ye, z - d - 0.4f), v3(p1, x0 - 0.4f, ye, z + 0.4f), v3(p2, cx, ye + rise, z + 0.4f),
            v3(p3, cx, ye + rise, z - d - 0.4f);
        roof_face(cell, HB_M_ROOF, p0, p1, p2, p3, 0xFFFFFFu, 3.0f, HB_T_ROOF);
        v3(p0, x0, ye, z), v3(p1, x1, ye, z), v3(p2, cx, ye + rise, z);
        {
            float cu[4], uv[3][2];
            gbatch *bt = gb_get(cell, HB_M_FACADE, HB_LOD_ALL);
            float s2[3] = { 1, 0, 0 }, t2[3] = { 0, 1, 0 }, n[3] = { 0, 0, 1 }, o[3];
            int ch;
            facade_uv(FS_SIDE, cu);
            uv[0][0] = 0.02f, uv[0][1] = cu[1] + 0.03f, uv[1][0] = 0.10f, uv[1][1] = cu[1] + 0.03f;
            uv[2][0] = 0.06f, uv[2][1] = cu[1] + 0.005f;
            v3(o, x0, ye, z);
            ch = chart_new(cell, o, s2, t2, n, 14, rise);
            occ_begin(OCC_SOLID, 0xF4F4F0u);
            gtri3(bt, p0, p1, p2, (const float (*)[2])uv, 0xFFFFFFu, ch);
            occ_end();
        }
    }
    {   /* the bell tower at the front's east corner: white, a tiled pyramid */
        float tx0 = x1 - 1.0f, tx1 = x1 + 4.5f, tz0 = z + 1.0f, tz1 = z - 4.5f, th = 21.0f;
        float p0[3], p1[3], p2[3];
        v3(a, tx0, 0, tz0), v3(b, tx1, 0, tz0);
        strip_wall(cell, a, b, y - 0.3f, th, FS_SIDE, 0.12f, 0xFFFFFFu);
        v3(a, tx1, 0, tz0), v3(b, tx1, 0, tz1);
        strip_wall(cell, a, b, y - 0.3f, th, FS_SIDE, 0.12f, 0xFFFFFFu);
        v3(a, tx0, 0, tz1), v3(b, tx0, 0, tz0);
        strip_wall(cell, a, b, y - 0.3f + 10.0f, th - 10.0f, FS_SIDE, 0.12f, 0xFFFFFFu);
        {
            float ye = y - 0.3f + th, cxm = 0.5f * (tx0 + tx1), czm = 0.5f * (tz0 + tz1), o = 0.4f;
            v3(p2, cxm, ye + 4.0f, czm);
            v3(p0, tx0 - o, ye, tz0 + o), v3(p1, tx1 + o, ye, tz0 + o);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, 0xFFFFFFu, 3.0f, HB_T_ROOF);
            v3(p0, tx1 + o, ye, tz0 + o), v3(p1, tx1 + o, ye, tz1 - o);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, 0xFFFFFFu, 3.0f, HB_T_ROOF);
            v3(p0, tx1 + o, ye, tz1 - o), v3(p1, tx0 - o, ye, tz1 - o);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, 0xFFFFFFu, 3.0f, HB_T_ROOF);
            v3(p0, tx0 - o, ye, tz1 - o), v3(p1, tx0 - o, ye, tz0 + o);
            roof_face(cell, HB_M_ROOF, p0, p1, p2, NULL, 0xFFFFFFu, 3.0f, HB_T_ROOF);
        }
    }
}

static void build_town(void)
{
    int k;
    for (k = 0; k < ROWS; k++) {
        float z = row_front(k), x, xend;
        row_reach(k, &x, &xend);
        if (k == 0) {
            x = -200.0f;                /* (row 0: behind the quay's buildings, in their gaps) */
            xend = HB_EQUAY_X - 6.0f;
        }
        while (x < xend) {
            uint32_t seed = (uint32_t)(k * 1000 + (int)(x + 400));
            float w = 8.0f + 5.5f * hashf(seed, 1), d = 8.0f + 3.0f * hashf(seed, 2);
            float gap = hashf(seed, 3) < 0.5f ? 0.0f : 2.0f + 5.0f * hashf(seed, 4), back = 2.5f * hashf(seed, 14);
            float y = street_y(k, x + 0.5f * w);
            int storeys = hashf(seed, 5) < 0.4f ? 3 : 2, flat = hashf(seed, 6) < 0.25f, stone = hashf(seed, 7) < 0.16f;
            int cell = x + 0.5f * w < TOWN_SPLIT ? C_TOWN_W : C_TOWN_E;
            if (k == 5 && x > -60 && x < -30) {         /* the church, up the hill near the middle */
                church(cell, x + 7.0f, z, y);
                x += 22.0f;
                continue;
            }
            if (k == 0 && ((x > -192 && x < -146) || (x > -146 && x < -104) || (x > -42 && x < 6) ||
                           (x > 14 && x < 56))) {
                x += 4.0f;              /* (the quay's buildings stand there) */
                continue;
            }
            if (k > 0 && hashf(seed, 8) < 0.13f) {      /* a garden: a wall, a cypress or two */
                cypress(cell, x + 2.5f, z - 4.0f, 9.0f + 4.0f * hashf(seed, 9));
                if (hashf(seed, 10) < 0.5f)
                    cypress(cell, x + 6.0f, z - 5.0f, 8.0f + 4.0f * hashf(seed, 10));
                garden_wall(cell, x, x + 9.0f, z, y);
                x += 9.0f;
                continue;
            }
            if (x + w > xend)
                break;
            house(cell, x, x + w, z - back, d, y, storeys, flat, stone, seed);
            x += w;
            if (gap > 0 && k > 0) {
                if (gap > 4.0f)
                    garden_wall(cell, x, x + gap, z, street_y(k, x + 0.5f * gap));
                if (hashf(seed, 11) < 0.22f)
                    pine(cell, x + 0.5f * gap, z - d * 0.8f, 8.0f + 4.0f * hashf(seed, 12));
                else if (hashf(seed, 11) < 0.55f)
                    cypress(cell, x + 0.5f * gap, z - 2.0f, 8.0f + 5.0f * hashf(seed, 13));
            }
            x += gap;
        }
    }
    /* pines and cypresses up the hill past the town */
    for (k = 0; k < 12; k++) {
        float x = TOWN_X0 + 20 + (TOWN_X1 - TOWN_X0 - 40) * hashf((uint32_t)k, 601), z = TOWN_Z1 + 6.0f + 12.0f * hashf((uint32_t)k, 602);
        int cell = x < TOWN_SPLIT ? C_TOWN_W : C_TOWN_E;
        if (k % 3)
            pine(cell, x, z, 8.0f + 5.0f * hashf((uint32_t)k, 603));
        else
            cypress(cell, x, z, 9.0f + 5.0f * hashf((uint32_t)k, 604));
    }
}

/* a shed: front (south) at z from x0 to x1, depth d, walls of shed cells, a pitched roof along x (or flat) */
static void shed(int cell, float x0, float x1, float z, float d, float h, const int *front, int nfront, int pitched)
{
    float a[3], b[3];
    int side[3] = { SH_PLAIN, SH_DOORS, SH_PLAIN }, k, ns = (int)(d / 8.0f + 0.5f);
    if (ns < 1) ns = 1;
    if (ns > 3) ns = 3;
    v3(a, x0, 0, z), v3(b, x1, 0, z);
    shed_wall(cell, a, b, HB_QUAY_Y - 0.1f, h, nfront, front);
    v3(a, x1, 0, z), v3(b, x1, 0, z - d);
    shed_wall(cell, a, b, HB_QUAY_Y - 0.1f, h, ns, side);
    v3(a, x0, 0, z - d), v3(b, x0, 0, z);
    shed_wall(cell, a, b, HB_QUAY_Y - 0.1f, h, ns, side);
    {
        float p0[3], p1[3], p2[3], p3[3], ye = HB_QUAY_Y - 0.1f + h, rise = pitched ? d * 0.22f : 0.0f, zm = z - 0.5f * d;
        float cu[4];
        shed_uv(SH_ROOF, cu);
        (void)k;
        if (pitched) {
            v3(p0, x0 - 0.5f, ye, z + 0.5f), v3(p1, x1 + 0.5f, ye, z + 0.5f), v3(p2, x1 + 0.5f, ye + rise, zm),
                v3(p3, x0 - 0.5f, ye + rise, zm);
            roof_face(cell, HB_M_SHED, p0, p1, p2, p3, 0xFFFFFFu, 8.0f, HB_T_SHED);
            v3(p0, x1 + 0.5f, ye, z - d - 0.5f), v3(p1, x0 - 0.5f, ye, z - d - 0.5f), v3(p2, x0 - 0.5f, ye + rise, zm),
                v3(p3, x1 + 0.5f, ye + rise, zm);
            roof_face(cell, HB_M_SHED, p0, p1, p2, p3, 0xFFFFFFu, 8.0f, HB_T_SHED);
            {   /* the gables: plain sheet triangles */
                float q0[3], q1[3], q2[3];
                v3(q0, x1, ye, z), v3(q1, x1, ye, z - d), v3(q2, x1, ye + rise, zm);
                roof_face(cell, HB_M_SHED, q0, q1, q2, NULL, 0xE8ECECu, 8.0f, HB_T_SHED);
                v3(q0, x0, ye, z - d), v3(q1, x0, ye, z), v3(q2, x0, ye + rise, zm);
                roof_face(cell, HB_M_SHED, q0, q1, q2, NULL, 0xE8ECECu, 8.0f, HB_T_SHED);
            }
        } else {
            v3(p0, x0, ye, z), v3(p1, x1, ye, z), v3(p2, x1, ye, z - d), v3(p3, x0, ye, z - d);
            roof_face(cell, HB_M_SHED, p0, p1, p2, p3, 0xC8CCCCu, 8.0f, HB_T_SHED);
        }
    }
    /* (the roofs' texture is the sheet: the cells' uv come from roof_face's tiling, wrapped in the atlas's first
       cell, a plain sheet) */
}

static void awning(int cell, float x0, float x1, float z, float y, int stripe)
{
    float lo[3], hi[3], p[4][3], uv[4][2], *u = uvp[PR_AWNING0 + stripe];
    gbatch *b = props(cell);
    int k, n = (int)((x1 - x0) / 4.0f + 0.5f);
    (void)lo;
    (void)hi;
    for (k = 0; k < n; k++) {
        float a = x0 + (x1 - x0) * k / n, c = x0 + (x1 - x0) * (k + 1) / n;
        v3(p[0], a, y - 0.9f, z + 2.4f);
        v3(p[1], c, y - 0.9f, z + 2.4f);
        v3(p[2], c, y, z);
        v3(p[3], a, y, z);
        uv[0][0] = u[0], uv[0][1] = u[3], uv[1][0] = u[2], uv[1][1] = u[3];
        uv[2][0] = u[2], uv[2][1] = u[1], uv[3][0] = u[0], uv[3][1] = u[1];
        occ_begin(OCC_SOFT, 0xC84A3Au);
        gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
        gquad(b, p[3], p[2], p[1], p[0], (const float (*)[2])(float[4][2]){ { uv[3][0], uv[3][1] }, { uv[2][0], uv[2][1] }, { uv[1][0], uv[1][1] }, { uv[0][0], uv[0][1] } }, 0xD8D8D8u, -1);
        occ_end();
    }
}

static void crates(int cell, float x, float z, int n)
{
    gbatch *b = props(cell);
    int k;
    for (k = 0; k < n; k++) {
        float lo[3], hi[3], cx = x + 0.9f * (k % 3), cz = z + 0.7f * (k / 3 % 2), cy = HB_QUAY_Y + 0.4f * (k / 6);
        v3(lo, cx, cy, cz);
        v3(hi, cx + 0.8f, cy + 0.38f, cz + 0.6f);
        g_box(b, lo, hi, 63 & ~4, k & 1 ? 0x2A6AB4u : 0xE8E4DCu, uvp[PR_WHITE]);
    }
}

static void build_quay_buildings(void)
{
    static const int fish_front[5] = { SH_PLAIN, SH_SIGN_FISH, SH_SIGN_FISH, SH_PLAIN, SH_PLAIN };
    static const int ferry_front[4] = { SH_SIGN_FERRY, SH_GLASS, SH_GLASS, SH_SIGN_FERRY };
    static const int stores_front[5] = { SH_DOORS, SH_SIGN_HARBOUR, SH_DOORS, SH_PLAIN, SH_DOORS };
    static const int ware_front[4] = { SH_PLAIN, SH_DOORS, SH_DOORS, SH_PLAIN };
    static const int cargo_front[5] = { SH_SIGN_CARGO, SH_GLASS, SH_GLASS, SH_PLAIN, SH_DOORS };
    shed(C_QUAY_W, -190.0f, -150.0f, -58.0f, 20.0f, 9.0f, stores_front, 5, 1);
    shed(C_QUAY_W, -144.0f, -110.0f, -56.0f, 18.0f, 8.0f, ferry_front, 4, 0);
    shed(C_QUAY_E, -40.0f, 4.0f, -54.0f, 16.0f, 7.0f, fish_front, 5, 1);
    shed(C_QUAY_E, 16.0f, 54.0f, -58.0f, 18.0f, 9.0f, ware_front, 4, 1);
    shed(C_TERM_N, 236.0f, 280.0f, -60.0f, 18.0f, 8.0f, cargo_front, 5, 0);
    /* the fish market's stalls: awnings out over the quay, fish boxes */
    awning(C_QUAY_E, -38.0f, -22.0f, -54.0f, HB_QUAY_Y + 3.2f, 0);
    awning(C_QUAY_E, -20.0f, -6.0f, -54.0f, HB_QUAY_Y + 3.2f, 1);
    awning(C_QUAY_E, -4.0f, 2.0f, -54.0f, HB_QUAY_Y + 3.2f, 2);
    crates(C_QUAY_E, -34.0f, -50.5f, 6);
    crates(C_QUAY_E, -16.0f, -50.5f, 9);
    awning(C_QUAY_W, -140.0f, -114.0f, -56.0f, HB_QUAY_Y + 3.0f, 1);
}

/* ---- The container yard -------------------------------------------------------------------------------------- */
#define BAYS 4
#define BROWS 5
static void stack_face(int cell, float x0, float z0, float x1, float z1, float y0, int t0, int t1, int livery_seed,
                       int end)
{
    /* the face from (x0, z0) to (x1, z1) (seen from outside, x0 z0 on the left), tiers t0 to t1 above y0 */
    gbatch *bt = gb_get(cell, HB_M_CONTAINER, HB_LOD_ALL);
    float s[3], t[3] = { 0, 1, 0 }, n[3], o[3], len;
    int ch, k;
    if (t1 <= t0)
        return;
    v3(s, x1 - x0, 0, z1 - z0);
    len = norm3(s);
    cross3(n, s, t);
    v3(o, x0, y0 + 2.6f * t0, z0);
    ch = chart_new(cell, o, s, t, n, len, 2.6f * (t1 - t0));
    charts[ch].want = 1.3f;
    for (k = t0; k < t1; k++) {
        float uv[4], p[4][3], q[4][2], u1;
        int liv = (int)(hash32((uint32_t)(livery_seed * 7 + k)) % CONTAINER_LIVERIES);
        container_uv(liv, uv);
        u1 = end ? lerpf(uv[0], uv[2], 0.2f) : uv[2];
        v3(p[0], x0, y0 + 2.6f * k, z0);
        v3(p[1], x1, y0 + 2.6f * k, z1);
        v3(p[2], x1, y0 + 2.6f * (k + 1), z1);
        v3(p[3], x0, y0 + 2.6f * (k + 1), z0);
        q[0][0] = uv[0], q[0][1] = uv[3], q[1][0] = u1, q[1][1] = uv[3];
        q[2][0] = u1, q[2][1] = uv[1], q[3][0] = uv[0], q[3][1] = uv[1];
        occ_begin(OCC_SOLID, alb(HB_T_CONTAINER, 0xFFFFFFu));
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])q, 0xFFFFFFu, ch);
        occ_end();
    }
}

static void build_yard(void)
{
    static const float bx[2] = { 132.0f, 186.0f }, bz[6] = { -70.0f, -42.0f, -14.0f, 16.0f, 44.0f, 72.0f };
    int i, j, a, r;
    for (i = 0; i < 2; i++)
        for (j = 0; j < 6; j++) {
            int hgt[BAYS][BROWS], cell = bz[j] + 7 < TERM_SPLIT ? C_TERM_N : C_TERM_S;
            float y0 = HB_QUAY_Y;
            for (a = 0; a < BAYS; a++)
                for (r = 0; r < BROWS; r++) {
                    uint32_t h = hash32((uint32_t)((i * 6 + j) * 64 + a * 8 + r) + 777u);
                    hgt[a][r] = 1 + (int)(h % 4);
                    if ((h >> 8) % 9 == 0)
                        hgt[a][r] = 0;
                }
            for (a = 0; a < BAYS; a++)
                for (r = 0; r < BROWS; r++) {
                    float x0 = bx[i] + 12.7f * a, x1 = x0 + 12.2f, z0 = bz[j] + 2.6f * r, z1 = z0 + 2.44f;
                    int hh = hgt[a][r], seed = (i * 6 + j) * 64 + a * 8 + r, nb;
                    if (!hh)
                        continue;
                    /* its top, then each side as far as it stands over its neighbour */
                    {
                        gbatch *bt = gb_get(cell, HB_M_CONTAINER, HB_LOD_ALL);
                        float p[4][3], q[4][2], uv[4], s[3] = { 1, 0, 0 }, t[3] = { 0, 0, 1 }, n[3] = { 0, 1, 0 }, o[3];
                        int ch, liv = (int)(hash32((uint32_t)(seed * 7 + hh - 1)) % CONTAINER_LIVERIES);
                        float y = y0 + 2.6f * hh;
                        container_uv(liv, uv);
                        v3(p[0], x0, y, z0), v3(p[1], x0, y, z1), v3(p[2], x1, y, z1), v3(p[3], x1, y, z0);
                        q[0][0] = uv[0], q[0][1] = uv[1], q[1][0] = uv[0], q[1][1] = uv[3];
                        q[2][0] = uv[2], q[2][1] = uv[3], q[3][0] = uv[2], q[3][1] = uv[1];
                        v3(o, x0, y, z0);
                        ch = chart_new(cell, o, s, t, n, 12.2f, 2.44f);
                        charts[ch].want = 0.8f;
                        occ_begin(OCC_SOLID, alb(HB_T_CONTAINER, 0xFFFFFFu));
                        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])q, 0xFFFFFFu, ch);
                        occ_end();
                    }
                    nb = r > 0 ? hgt[a][r - 1] : 0;                     /* north side (-z) */
                    stack_face(cell, x1, z0, x0, z0, y0, nb, hh, seed, 0);
                    nb = r < BROWS - 1 ? hgt[a][r + 1] : 0;             /* south side (+z) */
                    stack_face(cell, x0, z1, x1, z1, y0, nb, hh, seed + 3, 0);
                    nb = a > 0 ? hgt[a - 1][r] : 0;                     /* west end */
                    stack_face(cell, x0, z0, x0, z1, y0, nb, hh, seed + 5, 1);
                    nb = a < BAYS - 1 ? hgt[a + 1][r] : 0;              /* east end */
                    stack_face(cell, x1, z1, x1, z0, y0, nb, hh, seed + 9, 1);
                }
        }
}

/* ---- The cranes -------------------------------------------------------------------------------------------- */
static void crane(int idx)
{
    const float zc = hb_crane_z[idx];
    const uint32_t red = 0xE2582Cu, white = 0xF2F2EEu, dark = 0x3A3C40u;
    int cell = C_CRANE0 + idx, k, s;
    gbatch *b = props(cell), *web = gb_get(cell, HB_M_PROPS, HB_LOD_NEAR);
    float *pc = uvp[PR_CRANE], *pm = uvp[PR_METAL];
    float yb = HB_CRANE_BOOM_Y, yt = HB_CRANE_BOOM_Y + 6.0f, gz = 9.0f, bz = 4.2f, apex_x = HB_CRANE_SEA_X + 8.0f;
    float apex_y = yt + 22.0f;
    occ_begin(OCC_SOLID, red);
#define M(ax, ay, az, bx_, by_, bz_, r, n, col, uv) \
    do { float A_[3] = { ax, ay, az }, B_[3] = { bx_, by_, bz_ }; g_member(b, A_, B_, r, n, col, uv); } while (0)
#define W(ax, ay, az, bx_, by_, bz_, r, n, col, uv) /* the truss's web: seen near (180 m) only */ \
    do { float A_[3] = { ax, ay, az }, B_[3] = { bx_, by_, bz_ }; g_member(web, A_, B_, r, n, col, uv); } while (0)
    /* the portal: four legs, the sill beams and bogies, the portal beams at the boom's foot, braces */
    for (s = -1; s <= 1; s += 2) {
        float z = zc + s * gz;
        M(HB_CRANE_SEA_X, HB_QUAY_Y + 1.6f, z, HB_CRANE_SEA_X, yb - 2.0f, z, 0.75f, 4, red, pc);
        M(HB_CRANE_LAND_X, HB_QUAY_Y + 1.6f, z, HB_CRANE_LAND_X, yb - 2.0f, z, 0.75f, 4, red, pc);
        M(HB_CRANE_SEA_X, yb - 2.0f, z, HB_CRANE_LAND_X, yb - 2.0f, z, 0.85f, 4, red, pc);     /* portal beam */
        M(HB_CRANE_SEA_X, 22.0f, z, HB_CRANE_LAND_X, 22.0f, z, 0.55f, 4, red, pc);             /* the lower one */
        M(HB_CRANE_SEA_X, 22.0f, z, HB_CRANE_LAND_X, yb - 2.0f, z, 0.30f, 4, red, pc);         /* a brace */
        M(HB_CRANE_SEA_X, yb - 2.0f, z, HB_CRANE_SEA_X + 7.5f, 22.0f, z, 0.30f, 4, red, pc);
        for (k = 0; k < 2; k++) {       /* the bogies on the rails */
            float x = k ? HB_CRANE_LAND_X : HB_CRANE_SEA_X, lo[3], hi[3];
            v3(lo, x - 1.0f, HB_QUAY_Y + 0.3f, z - 3.2f);
            v3(hi, x + 1.0f, HB_QUAY_Y + 1.6f, z + 3.2f);
            g_box(b, lo, hi, 63 & ~4, dark, pm);
        }
    }
    for (k = 0; k < 2; k++) {           /* the sill and cross beams along z at each rail */
        float x = k ? HB_CRANE_LAND_X : HB_CRANE_SEA_X;
        M(x, 22.0f, zc - gz, x, 22.0f, zc + gz, 0.5f, 4, red, pc);
        M(x, yb - 2.0f, zc - gz, x, yb - 2.0f, zc + gz, 0.7f, 4, red, pc);
    }
    /* the boom: two trusses (chords, verticals, Warren diagonals) from the tip over the water to the back-reach */
    {
        const int P = 20;
        float x0 = HB_CRANE_TIP_X, x1 = HB_CRANE_BACK_X;
        for (s = -1; s <= 1; s += 2) {
            float z = zc + s * bz;
            M(x0, yb, z, x1, yb, z, 0.45f, 4, red, pc);                     /* bottom chord */
            M(x0 + 2.0f, yt, z, x1, yt, z, 0.38f, 4, red, pc);              /* top chord */
            for (k = 0; k <= P; k++) {
                float x = lerpf(x0 + 2.0f, x1, (float)k / P), xn = lerpf(x0 + 2.0f, x1, (float)(k + 1) / P);
                if (k % 4 == 0)
                    M(x, yb, z, x, yt, z, 0.16f, 3, red, pc);               /* vertical (every fourth seen far) */
                else
                    W(x, yb, z, x, yt, z, 0.16f, 3, red, pc);
                if (k < P)
                    W(x, k & 1 ? yb : yt, z, xn, k & 1 ? yt : yb, z, 0.14f, 3, red, pc);   /* diagonal */
            }
            M(x0, yb, z, x0 + 2.0f, yt, z, 0.2f, 3, red, pc);               /* the tip's raked end */
        }
        for (k = 0; k <= P; k += 2) {      /* cross members over the top, the trolley's girders below */
            float x = lerpf(x0 + 2.0f, x1, (float)k / P), xn = lerpf(x0 + 2.0f, x1, (float)(k + 2 > P ? P : k + 2) / P);
            W(x, yt, zc - bz, x, yt, zc + bz, 0.14f, 3, red, pc);
            if (k + 2 <= P && (k & 2))
                W(x, yt, zc - bz, xn, yt, zc + bz, 0.12f, 3, red, pc);
            M(x, yb, zc - bz, x, yb, zc + bz, 0.22f, 4, red, pc);
        }

    }
    /* the apex: an A-frame a side over the sea legs, its stays to the boom's tip and to the back */
    for (s = -1; s <= 1; s += 2) {
        float z = zc + s * (bz + 0.6f), zt = zc + s * 2.2f;
        M(apex_x - 7.0f, yt, z, apex_x, apex_y, zt, 0.55f, 4, red, pc);
        M(apex_x + 7.0f, yt, z, apex_x, apex_y, zt, 0.55f, 4, red, pc);
        M(apex_x - 4.6f, yt + 7.4f, lerpf(z, zt, 0.33f), apex_x + 4.6f, yt + 7.4f, lerpf(z, zt, 0.33f), 0.22f, 3, red, pc);
        W(apex_x - 2.3f, yt + 14.6f, lerpf(z, zt, 0.66f), apex_x + 2.3f, yt + 14.6f, lerpf(z, zt, 0.66f), 0.18f, 3, red, pc);
        W(apex_x - 4.6f, yt + 7.4f, lerpf(z, zt, 0.33f), apex_x + 2.3f, yt + 14.6f, lerpf(z, zt, 0.66f), 0.14f, 3, red, pc);
        W(apex_x + 4.6f, yt + 7.4f, lerpf(z, zt, 0.33f), apex_x - 2.3f, yt + 14.6f, lerpf(z, zt, 0.66f), 0.14f, 3, red, pc);
        M(apex_x, apex_y, zt, HB_CRANE_TIP_X + 10.0f, yt, zc + s * bz, 0.12f, 4, dark, pm);    /* forestays */
        M(apex_x, apex_y, zt, HB_CRANE_TIP_X + 34.0f, yt, zc + s * bz, 0.12f, 4, dark, pm);
        M(apex_x, apex_y, zt, HB_CRANE_BACK_X - 4.0f, yt, zc + s * bz, 0.14f, 4, dark, pm);    /* backstay */
    }
    M(apex_x, apex_y, zc - 2.2f, apex_x, apex_y, zc + 2.2f, 0.4f, 4, red, pc);
    /* the machinery house on the back-reach, white, and the counterweight */
    {
        float lo[3], hi[3];
        v3(lo, HB_CRANE_BACK_X - 20.0f, yt, zc - 4.8f);
        v3(hi, HB_CRANE_BACK_X - 2.0f, yt + 4.6f, zc + 4.8f);
        g_box(b, lo, hi, 63 & ~4, white, uvp[PR_WHITE]);
        v3(lo, HB_CRANE_BACK_X - 6.0f, yb - 3.5f, zc - 3.0f);
        v3(hi, HB_CRANE_BACK_X - 1.0f, yb, zc + 3.0f);
        g_box(b, lo, hi, 63, dark, pm);
        /* a sign across the house's sea end: hazard stripes */
        v3(lo, HB_CRANE_BACK_X - 20.05f, yt + 3.6f, zc - 4.8f);
        v3(hi, HB_CRANE_BACK_X - 20.0f, yt + 4.6f, zc + 4.8f);
        g_box(b, lo, hi, 1, 0xFFFFFFu, uvp[PR_HAZARD]);
    }
#undef M
#undef W
    occ_end();
}

/* ---- The sky --------------------------------------------------------------------------------------------------- */
static void build_sky(void)
{
    gbatch *b = gb_get(C_SKY, HB_M_SKY, HB_LOD_ALL);
    const int AZ = 24, EL = 8;
    int i, j, k;
    /* the dome: rings from below the horizon to the zenith, coloured by sky_colour (no clouds: they are quads) */
    for (j = 0; j <= EL; j++) {
        float el = j == 0 ? -0.25f : 0.5f * HB_PI * powf((float)(j - 1) / (EL - 1), 1.6f);
        for (i = 0; i <= AZ; i++) {
            float az = 2 * HB_PI * i / AZ, d[3], c[3], p[3], n[3] = { 0, -1, 0 };
            v3(d, cosf(el) * sinf(az), sinf(el), -cosf(el) * cosf(az));
            sky_colour(d, c, 0);
            v3(p, d[0] * 1000.0f, d[1] * 1000.0f, d[2] * 1000.0f);
            gv(b, p, n, (uint32_t)clampf(c[0] * 255, 0, 255) << 16 | (uint32_t)clampf(c[1] * 255, 0, 255) << 8 |
                        (uint32_t)clampf(c[2] * 255, 0, 255), 0, 0);
        }
    }
    for (j = 0; j < EL; j++)
        for (i = 0; i < AZ; i++) {
            int a = j * (AZ + 1) + i, c = a + AZ + 1;
            gtri(b, a, a + 1, c);      /* (seen from inside) */
            gtri(b, a + 1, c + 1, c);
        }
    /* the clouds: a few fair-weather cumulus, quads facing the eye round the sky */
    {
        gbatch *cb = gb_get(C_SKY, HB_M_CLOUDS, HB_LOD_ALL);
        for (k = 0; k < nclouds; k++) {
            const cloud *c = &clouds[k];
            int v = (int)(c->seed & 3);
            float u0 = (v & 1) * 0.5f, v0 = (v >> 1) * 0.5f, cen[3], right[3], up[3], p[4][3], n[3] = { 0, -1, 0 }, R0 = 900.0f;
            int base = cb->nv, q;
            v3(cen, cosf(c->el) * sinf(c->az), sinf(c->el), -cosf(c->el) * cosf(c->az));
            v3(right, cosf(c->az), 0, sinf(c->az));
            v3(up, -sinf(c->el) * sinf(c->az), cosf(c->el), sinf(c->el) * cosf(c->az));
            for (q = 0; q < 4; q++) {
                float sx = (q == 1 || q == 2) ? 0.5f : -0.5f, sy = q >= 2 ? 0.5f : -0.5f;
                int j2;
                for (j2 = 0; j2 < 3; j2++)
                    p[q][j2] = R0 * (cen[j2] + right[j2] * sx * c->w + up[j2] * sy * c->h);
                gv(cb, p[q], n, 0xFFFFFFu, u0 + 0.006f + (sx + 0.5f) * 0.488f, v0 + 0.012f + (0.5f - sy) * 0.476f);
            }
            gtri(cb, base, base + 2, base + 1);
            gtri(cb, base, base + 3, base + 2);
        }
    }
}

static void make_clouds(void)
{
    static const float az_deg[9] = { -40, 15, 70, 130, 200, 250, 300, 345, 100 };
    int k;
    nclouds = 9;
    for (k = 0; k < nclouds; k++) {
        cloud *c = &clouds[k];
        c->az = az_deg[k] * HB_PI / 180.0f;
        c->el = (5.0f + 12.0f * hashf((uint32_t)k, 701)) * HB_PI / 180.0f;
        c->w = (18.0f + 14.0f * hashf((uint32_t)k, 702)) * HB_PI / 180.0f;
        c->h = c->w * 0.42f;
        c->seed = (uint32_t)k * 3u + 1u;
    }
}

/* ---- Where the water meets the walls and the coast --------------------------------------------------------- */
/* Along a wall's foot from a to b at the water (out: the way into the water): foam for foam metres (HB_M_FOAM,
 * HB_T_FOAM at 5 m a tile, its alpha from foam_a at the wall to none), in runs of at most 40 m; and, for a wall
 * (top over the water, its face's albedo), its record for the test, which darkens the water where the wall's
 * reflection lies (gharb.h's hb_shore). */
static hb_shore walls[128];
static int nwalls;

static void shore_vtx(gbatch *b, const float *p, uint32_t rgb, uint8_t alpha, float u, float v)
{
    float up[3] = { 0, 1, 0 }, q[3];
    int i;
    v3(q, p[0], 0.02f, p[2]);
    i = gv(b, q, up, rgb, u, v);
    b->v[i].alpha = alpha;
}

static void shore(const float *a, const float *b, const float *out, float top, float foam, float foam_a, int tex)
{
    gbatch *bf = gb_get(C_SHORE, HB_M_FOAM, HB_LOD_ALL);
    float d[3], len, u0 = (a[0] * 0.37f + a[2] * 0.61f) / 5.0f;
    int n, k;
    v3(d, b[0] - a[0], 0, b[2] - a[2]);
    len = norm3(d);
    n = (int)ceilf(len / 40.0f);
    for (k = 0; k < n; k++) {
        float f0 = len * k / n, f1 = len * (k + 1) / n, p0[3], p1[3], i0[3], i1[3], o0[3], o1[3];
        int j, base;
        for (j = 0; j < 3; j += 2) {
            p0[j] = a[j] + d[j] * f0, p1[j] = a[j] + d[j] * f1;
            i0[j] = p0[j] - out[j] * 0.06f, i1[j] = p1[j] - out[j] * 0.06f;
            o0[j] = p0[j] + out[j] * foam, o1[j] = p1[j] + out[j] * foam;
        }
        p0[1] = p1[1] = i0[1] = i1[1] = o0[1] = o1[1] = 0;
        base = bf->nv;
        shore_vtx(bf, i0, 0xFFFFFFu, (uint8_t)(foam_a * 255.0f), u0 + f0 / 5.0f, 0);
        shore_vtx(bf, i1, 0xFFFFFFu, (uint8_t)(foam_a * 255.0f), u0 + f1 / 5.0f, 0);
        shore_vtx(bf, o1, 0xFFFFFFu, 0, u0 + f1 / 5.0f, foam / 5.0f);
        shore_vtx(bf, o0, 0xFFFFFFu, 0, u0 + f0 / 5.0f, foam / 5.0f);
        gtri(bf, base, base + 1, base + 2);
        gtri(bf, base, base + 2, base + 3);
    }
    if (top > 0 && nwalls < (int)(sizeof walls / sizeof walls[0])) {
        static const float sun[3] = { HB_SUN_X, HB_SUN_Y, HB_SUN_Z };
        hb_shore *w = &walls[nwalls++];
        float f = fmaxf(0.0f, dot3(out, sun)), amb[3] = { HB_AMB_R, HB_AMB_G, HB_AMB_B }, sl[3] = { HB_SUN_R, HB_SUN_G, HB_SUN_B };
        uint32_t c = 0;
        int ch;
        w->a[0] = a[0], w->a[1] = a[2], w->b[0] = b[0], w->b[1] = b[2];
        w->out[0] = out[0], w->out[1] = out[2];
        w->top = top;
        for (ch = 0; ch < 3; ch++)     /* (its foot in the shade of the water's edge: a little darker) */
            c |= (uint32_t)clampf(albedo[tex][ch] * (amb[ch] * 0.85f + sl[ch] * f) * 0.85f * 255.0f + 0.5f, 0, 255)
                 << (16 - 8 * ch);
        w->rgb = c;
    }
}

/* the natural coast past the harbour's walls: where the ground meets the sea at x (searching south from the land) */
static float coast_at(float x)
{
    float z = coast_z(x) - 12.0f;
    while (z < coast_z(x) + 40.0f && ground_h(x, z) > 0)
        z += 0.5f;
    return z;
}

static void build_shore(void)
{
    static const float S[3] = { 0, 0, 1 }, N[3] = { 0, 0, -1 }, E[3] = { 1, 0, 0 }, W[3] = { -1, 0, 0 };
    float a[3], b[3], o[3];
    int k;
    /* the town quay, the west quay, the terminal's quay and its south end */
    v3(a, -205.0f, 0, HB_NQUAY_Z), v3(b, HB_EQUAY_X, 0, HB_NQUAY_Z);
    shore(a, b, S, HB_QUAY_Y, 1.0f, 0.85f, HB_T_ASHLAR);
    v3(a, -205.0f, 0, WQUAY_Z1 + 6.0f), v3(b, -205.0f, 0, HB_NQUAY_Z);
    shore(a, b, E, HB_QUAY_Y, 1.0f, 0.85f, HB_T_ASHLAR);
    v3(a, HB_EQUAY_X, 0, HB_NQUAY_Z), v3(b, HB_EQUAY_X, 0, HB_EQUAY_Z1);
    shore(a, b, W, HB_QUAY_Y, 1.0f, 0.85f, HB_T_ASHLAR);
    v3(a, HB_EQUAY_X, 0, HB_EQUAY_Z1), v3(b, TERM_X1 + 8.0f, 0, HB_EQUAY_Z1);
    shore(a, b, S, HB_QUAY_Y, 1.3f, 0.9f, HB_T_ASHLAR);
    /* the breakwater: its inner faces (the basin's side), the revetment's line in the sea (the swell breaking) */
    for (k = 0; k < 3; k++) {
        const float *pa = bw_pts[k], *pb = bw_pts[k + 1];
        float d[3], up[3] = { 0, 1, 0 }, n[3], ext1 = k == 2 ? 0 : 2.6f;
        v3(d, pb[0] - pa[0], 0, pb[1] - pa[1]);
        norm3(d);
        cross3(n, d, up);
        n[0] = -n[0], n[2] = -n[2];
        if (n[2] > 0)
            n[0] = -n[0], n[2] = -n[2];
        v3(a, pa[0] + n[0] * BW_HALF, 0, pa[1] + n[2] * BW_HALF);
        v3(b, pb[0] + n[0] * BW_HALF + d[0] * ext1, 0, pb[1] + n[2] * BW_HALF + d[2] * ext1);
        shore(a, b, n, HB_BW_Y, 1.0f, 0.85f, HB_T_ASHLAR);
        v3(o, -n[0], 0, -n[2]);
        v3(a, pa[0] - n[0] * (BW_HALF + 5.25f), 0, pa[1] - n[2] * (BW_HALF + 5.25f));
        v3(b, pb[0] - n[0] * (BW_HALF + 5.25f) + d[0] * ext1, 0, pb[1] - n[2] * (BW_HALF + 5.25f) + d[2] * ext1);
        shore(a, b, o, HB_BW_Y, 2.8f, 1.0f, HB_T_ASHLAR);
    }
    for (k = 0; k < 12; k++) {          /* round the head */
        float a0 = 2 * HB_PI * k / 12, a1 = 2 * HB_PI * (k + 1) / 12, am = 0.5f * (a0 + a1);
        v3(a, HB_LIGHT_X + 9.0f * cosf(a0), 0, HB_LIGHT_Z + 9.0f * sinf(a0));
        v3(b, HB_LIGHT_X + 9.0f * cosf(a1), 0, HB_LIGHT_Z + 9.0f * sinf(a1));
        v3(o, cosf(am), 0, sinf(am));
        shore(a, b, o, HB_BW_Y, 1.5f, 0.95f, HB_T_ASHLAR);
    }
    /* the pontoon's sides and end: a narrow line */
    v3(a, HB_PONTOON_X + 1.5f, 0, HB_NQUAY_Z), v3(b, HB_PONTOON_X + 1.5f, 0, 14.0f);
    shore(a, b, E, 0.65f, 0.5f, 0.6f, HB_T_ASPHALT);
    v3(a, HB_PONTOON_X - 1.5f, 0, HB_NQUAY_Z), v3(b, HB_PONTOON_X - 1.5f, 0, 14.0f);
    shore(a, b, W, 0.65f, 0.5f, 0.6f, HB_T_ASPHALT);
    v3(a, HB_PONTOON_X - 1.5f, 0, 14.0f), v3(b, HB_PONTOON_X + 1.5f, 0, 14.0f);
    shore(a, b, S, 0.65f, 0.5f, 0.6f, HB_T_ASPHALT);
    /* the coast west and east: surf on the rocks */
    for (k = 0; k < 16; k++) {
        float x0 = -205.0f - 30.0f * k, x1 = x0 - 30.0f;
        v3(a, x1, 0, coast_at(x1)), v3(b, x0, 0, coast_at(x0));
        shore(a, b, S, 0, 3.2f, 1.0f, HB_T_GRASS);
        x0 = TERM_X1 + 8.0f + 30.0f * k, x1 = x0 + 30.0f;
        v3(a, x0, 0, coast_at(x0)), v3(b, x1, 0, coast_at(x1));
        shore(a, b, S, 0, 3.2f, 1.0f, HB_T_GRASS);
    }
    (void)N;
}

/* ---- The static models' shadows: the moored ship ---------------------------------------------------------- */
static void model_occluders(int id, float x, float z, float yaw_fwd_x, float yaw_fwd_z, float y0)
{
    int bi, t;
    for (bi = 0; bi < nbatches; bi++) {
        gbatch *b = &batches[bi];
        if (b->cell != MODEL0 + id)
            continue;
        occ_begin(OCC_SOLID, 0);
        for (t = 0; t < b->ni; t += 3) {
            float q[3][3];
            int k;
            for (k = 0; k < 3; k++) {
                const float *p = b->v[b->ix[t + k]].p;
                /* model x forward, z right: world = at + fwd x + up y + right z (right = fwd x up) */
                q[k][0] = x + yaw_fwd_x * p[0] - yaw_fwd_z * p[2];
                q[k][1] = y0 + p[1];
                q[k][2] = z + yaw_fwd_z * p[0] + yaw_fwd_x * p[2];
            }
            occ_add(q[0], q[1], q[2], id == HB_MOD_CARGO ? 0x8A5A4Au : b->v[b->ix[t]].rgb);
        }
        occ_end();
    }
}

/* ---- The pack ---------------------------------------------------------------------------------------------- */
static hb_model models[HB_MODELS];

static int cmp_batch(const void *a, const void *b)
{
    const gbatch *x = (const gbatch *)a, *y = (const gbatch *)b;
    if (x->cell != y->cell)
        return x->cell - y->cell;
    if (x->mat != y->mat)
        return x->mat - y->mat;
    return x->lod - y->lod;
}

static void put_vtx(hb_vtx *o, const gvert *v)
{
    memcpy(o->pos, v->p, 12);
    memcpy(o->nrm, v->n, 12);
    o->rgba[0] = (uint8_t)(v->rgb >> 16);
    o->rgba[1] = (uint8_t)(v->rgb >> 8);
    o->rgba[2] = (uint8_t)v->rgb;
    o->rgba[3] = v->alpha;
    memcpy(o->uv0, v->uv, 8);
    memcpy(o->uv1, v->uv1, 8);
}

/* the sea's colour at the cube map's eye (the test lerps toward its reflection) */
static int write_pack(const char *path, const uint8_t *cube)
{
    pakw *w = pakw_new(1, HB_VERSION);
    hb_head h;
    hb_cell cells[ALLCELLS];
    hb_batch *bt;
    hb_vtx *vx;
    uint16_t *ix;
    size_t nv = 0, ni = 0, i, k;
    int c, nb = 0;
    qsort(batches, (size_t)nbatches, sizeof *batches, cmp_batch);
    for (i = 0; i < (size_t)nbatches; i++) {
        nv += (size_t)batches[i].nv;
        ni += (size_t)batches[i].ni;
    }
    bt = (hb_batch *)calloc((size_t)nbatches, sizeof *bt);
    vx = (hb_vtx *)calloc(nv, sizeof *vx);
    ix = (uint16_t *)calloc(ni, sizeof *ix);
    nv = ni = 0;
    memset(cells, 0, sizeof cells);
    for (c = 0; c < ALLCELLS; c++) {
        cells[c].page = (int16_t)(c < PAGED ? c : -1);
        cells[c].first_batch = (uint32_t)nb;
        v3(cells[c].min, 1e9f, 1e9f, 1e9f);
        v3(cells[c].max, -1e9f, -1e9f, -1e9f);
        for (i = 0; i < (size_t)nbatches; i++) {
            gbatch *b = &batches[i];
            if (b->cell != c || !b->ni)
                continue;
            bt[nb].material = (uint8_t)b->mat;
            bt[nb].lod = (uint8_t)b->lod;
            bt[nb].first_vertex = (uint32_t)nv;
            bt[nb].nverts = (uint32_t)b->nv;
            bt[nb].first_index = (uint32_t)ni;
            bt[nb].nindices = (uint32_t)b->ni;
            for (k = 0; k < (size_t)b->nv; k++) {
                int j;
                put_vtx(&vx[nv + k], &b->v[k]);
                if (c != C_SKY)
                    for (j = 0; j < 3; j++) {
                        if (b->v[k].p[j] < cells[c].min[j]) cells[c].min[j] = b->v[k].p[j];
                        if (b->v[k].p[j] > cells[c].max[j]) cells[c].max[j] = b->v[k].p[j];
                    }
            }
            memcpy(ix + ni, b->ix, (size_t)b->ni * 2);
            nv += (size_t)b->nv;
            ni += (size_t)b->ni;
            nb++;
            cells[c].nbatch++;
        }
    }
    for (c = 0; c < HB_MODELS; c++) {
        int first = 1;
        /* (a model may have more than one batch: its materials; they are one range, the first's material) */
        for (i = 0; i < (size_t)nbatches; i++) {
            gbatch *b = &batches[i];
            if (b->cell != MODEL0 + c)
                continue;
            if (!first) {
                fprintf(stderr, "harbgen: model %d has more than one batch\n", c);
                return 1;
            }
            first = 0;
            models[c].first_vertex = (uint32_t)nv;
            models[c].nverts = (uint32_t)b->nv;
            models[c].first_index = (uint32_t)ni;
            models[c].nindices = (uint32_t)b->ni;
            for (k = 0; k < (size_t)b->nv; k++)
                put_vtx(&vx[nv + k], &b->v[k]);
            memcpy(ix + ni, b->ix, (size_t)b->ni * 2);
            nv += (size_t)b->nv;
            ni += (size_t)b->ni;
        }
    }
    memset(&h, 0, sizeof h);
    h.version = HB_VERSION;
    h.ncells = ALLCELLS;
    h.nbatches = (uint32_t)nb;
    h.nverts = (uint32_t)nv;
    h.nindices = (uint32_t)ni;
    h.ntex = (uint32_t)nimages;
    h.first_page = HB_T_COUNT;
    h.sky_cell = C_SKY;
    h.fog_rgb[0] = 0.74f, h.fog_rgb[1] = 0.85f, h.fog_rgb[2] = 0.96f;
    h.fog_start = 380.0f;
    h.fog_end = 3200.0f;
    h.sea_rgb[0] = 0.055f, h.sea_rgb[1] = 0.205f, h.sea_rgb[2] = 0.225f;    /* deep blue-green, straight down */
    h.sea_far_rgb[0] = 0.07f, h.sea_far_rgb[1] = 0.28f, h.sea_far_rgb[2] = 0.46f;
    pakw_section(w, HB_SEC_HEAD, &h, sizeof h);
    pakw_section(w, HB_SEC_CELLS, cells, (uint32_t)sizeof cells);
    pakw_section(w, HB_SEC_BATCHES, bt, (uint32_t)(nb * sizeof *bt));
    pakw_section(w, HB_SEC_VERTS, vx, (uint32_t)(nv * sizeof *vx));
    pakw_section(w, HB_SEC_INDICES, ix, (uint32_t)(ni * sizeof *ix));
    {
        size_t total = (size_t)nimages * sizeof(hb_tex), off, dxt = 0, raw = 0;
        uint8_t *blob, *lv[64];
        uint32_t sz[64];
        int nl[64];
        for (c = 0; c < nimages; c++) {
            int mip = (images[c].flags & HB_IMG_MIPMAP) != 0;
            lv[c] = encode_levels(&images[c], images[c].fmt, mip, &sz[c], &nl[c]);
            total += sz[c];
            if (images[c].fmt == HB_FMT_RGB)
                raw += sz[c];
            else
                dxt += sz[c];
        }
        blob = (uint8_t *)calloc(total, 1);
        off = (size_t)nimages * sizeof(hb_tex);
        for (c = 0; c < nimages; c++) {
            hb_tex ti;
            memset(&ti, 0, sizeof ti);
            ti.w = (uint16_t)images[c].w;
            ti.h = (uint16_t)images[c].h;
            ti.format = (uint8_t)images[c].fmt;
            ti.levels = (uint8_t)nl[c];
            ti.flags = (uint8_t)(images[c].flags & 7);
            ti.offset = (uint32_t)off;
            ti.size = sz[c];
            memcpy(blob + (size_t)c * sizeof ti, &ti, sizeof ti);
            memcpy(blob + off, lv[c], sz[c]);
            off += sz[c];
            free(lv[c]);
        }
        pakw_section(w, HB_SEC_TEXTURES, blob, (uint32_t)total);
        printf("harbgen: %d textures: %lu KB in S3TC blocks, %lu KB raw (normal maps, lightmaps)\n", nimages,
               (unsigned long)(dxt / 1024), (unsigned long)(raw / 1024));
        free(blob);
    }
    pakw_section(w, HB_SEC_CUBE, cube, 6 * HB_CUBE * HB_CUBE * 3);
    pakw_section(w, HB_SEC_MODELS, models, (uint32_t)sizeof models);
    pakw_section(w, HB_SEC_SHORE, walls, (uint32_t)(nwalls * sizeof walls[0]));
    printf("harbgen: %d walls along the water\n", nwalls);
    printf("harbgen: %d cells, %d batches, %lu vertices, %lu triangles\n", ALLCELLS, nb, (unsigned long)nv,
           (unsigned long)(ni / 3));
    for (i = 0; i < (size_t)nb; i++)
        if (getenv("HARBGEN_STATS"))
            printf("harbgen:   batch %lu: material %d, %u vertices, %u triangles\n", (unsigned long)i, bt[i].material,
                   bt[i].nverts, bt[i].nindices / 3);
    for (c = 0; c < HB_MODELS; c++)
        printf("harbgen:   model %d: %u vertices, %u triangles, radius %.1f, waterline %.1f x %.1f at %.1f (transom %.2f)\n",
               c, models[c].nverts, models[c].nindices / 3, models[c].radius, models[c].wl_half_len,
               models[c].wl_half_beam, models[c].wl_mid, models[c].wl_transom);
    free(bt);
    free(vx);
    free(ix);
    return pakw_write(w, path);
}

int main(int argc, char **argv)
{
    static uint8_t cube[6 * HB_CUBE * HB_CUBE * 3];
    float eye[3];
    int c, k;
    if (argc != 2) {
        fprintf(stderr, "usage: harbgen OUT.PAK\n");
        return 2;
    }
    R.s = 20261210u;
    bake_ground_h = mesh_h;
    bake_ground_n = ground_normal;
    paint_textures();
    for (k = 0; k < HB_T_COUNT; k++)
        if (images[k].px)
            tex_albedo(k, albedo[k]);
    for (k = 0; k < PR_COUNT; k++)
        props_uv(k, uvp[k]);
    make_clouds();
    /* the ground charts: each lit cell's ground on one, its share of the page */
    {
        static const float gr[PAGED][4] = {
            { TOWN_X0, TOWN_Z1, TOWN_SPLIT - TOWN_X0, APRON_Z0 - TOWN_Z1 },
            { TOWN_SPLIT, TOWN_Z1, TOWN_X1 - TOWN_SPLIT, APRON_Z0 - TOWN_Z1 },
            { -205.0f, APRON_Z0, QUAY_SPLIT + 205.0f, HB_NQUAY_Z - APRON_Z0 },
            { QUAY_SPLIT, APRON_Z0, HB_EQUAY_X - QUAY_SPLIT, HB_NQUAY_Z - APRON_Z0 },
            { HB_EQUAY_X, APRON_Z0, TERM_X1 - HB_EQUAY_X, TERM_SPLIT - APRON_Z0 },
            { HB_EQUAY_X, TERM_SPLIT, TERM_X1 - HB_EQUAY_X, HB_EQUAY_Z1 - TERM_SPLIT },
            { 0, 0, 0, 0 },
        };
        static const int pw[PAGED] = { 512, 512, 512, 512, 512, 512, 512 }, ph[PAGED] = { 512, 512, 256, 256, 512, 512, 256 };
        static const float share[PAGED] = { 0.42f, 0.42f, 0.70f, 0.70f, 0.55f, 0.55f, 0.5f };
        for (c = 0; c < PAGED; c++) {
            float o[3], s[3] = { 1, 0, 0 }, t[3] = { 0, 0, 1 }, n[3] = { 0, 1, 0 };
            page_w[c] = pw[c];
            page_h[c] = ph[c];
            page_ground_share[c] = share[c];
            ground_chart[c] = -1;
            if (gr[c][2] <= 0)
                continue;
            v3(o, gr[c][0], 0, gr[c][1]);
            ground_chart[c] = chart_new(c, o, s, t, n, gr[c][2], gr[c][3]);
            charts[ground_chart[c]].ground = 1;
        }
    }
    build_ground();
    build_quays();
    build_breakwater();
    build_quay_buildings();
    mooring_lines();
    build_town();
    build_yard();
    for (k = 0; k < HB_CRANES; k++)
        crane(k);
    build_sky();
    build_shore();
    build_models(models);
    model_occluders(HB_MOD_SHIP, HB_SHIP_X, HB_SHIP_Z, 0, -1, -models[HB_MOD_SHIP].draft);
    model_occluders(HB_MOD_CARGO, HB_SHIP_X, HB_SHIP_Z, 0, -1, -models[HB_MOD_SHIP].draft);
    charts_pack(PAGED);
    bake_init();
    if (getenv("HARBGEN_PROBE")) {
        extern void bake_probe(float x, float z);
        float px, pz;
        if (sscanf(getenv("HARBGEN_PROBE"), "%f,%f", &px, &pz) == 2)
            bake_probe(px, pz);
        return 0;
    }
    bake_pages(PAGED);
    bake_vertices();
    bake_bump_vectors();
    v3(eye, 0.0f, 2.0f, 40.0f);
    bake_cube(cube, HB_CUBE, eye);
    bake_hemi(&images[HB_T_HEMI], HB_HEMI, eye);
    bake_sphere(&images[HB_T_SPHERE], 256, eye);
    if (getenv("HARBGEN_DUMP")) {       /* (every image as a PPM there: for looking at them) */
        for (k = 0; k < nimages; k++) {
            char name[512];
            FILE *f;
            int i;
            snprintf(name, sizeof name, "%s/img%02d.ppm", getenv("HARBGEN_DUMP"), k);
            if (!(f = fopen(name, "wb")))
                continue;
            fprintf(f, "P6\n%d %d\n255\n", images[k].w, images[k].h);
            for (i = 0; i < images[k].w * images[k].h; i++)
                fwrite(images[k].px + (size_t)i * images[k].bpp, 1, 3, f);
            fclose(f);
        }
    }
    if (write_pack(argv[1], cube) != 0)
        return 1;
    {
        FILE *f = fopen(argv[1], "rb");
        static uint8_t buf[1 << 16];
        uint32_t crc = 0;
        size_t n;
        long total = 0;
        while (f && (n = fread(buf, 1, sizeof buf, f)) > 0) {
            crc = dgk_crc32(crc, buf, n);
            total += (long)n;
        }
        if (f)
            fclose(f);
        printf("harbgen: %s %ld bytes, hash %08lx\n", argv[1], total, (unsigned long)crc);
    }
    (void)R;
    return 0;
}
