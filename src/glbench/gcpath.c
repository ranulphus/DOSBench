/* gcpath.c - GCANY's river and flight (gcany.h): the river's middle line, which the generator carves the canyon
 * along and places the arch, the hoodoos, the trestle and the ranch by, and the craft's flight over the desert,
 * down into the canyon, along it and out, which the test films. Built into the generator (on the host) and into
 * GLBENCH alike, so both see the same line. Tables are made on first use. */
#include "gcany.h"
#include <math.h>
#include <string.h>

/* ---- Catmull-Rom over keys, sampled into a table by arc length -------------------------------------------- */
static void cr(float *o, const float *p0, const float *p1, const float *p2, const float *p3, float t, int dim)
{
    float t2 = t * t, t3 = t2 * t;
    int k;
    for (k = 0; k < dim; k++)
        o[k] = 0.5f * (2 * p1[k] + (-p0[k] + p2[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t2 +
                       (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t3);
}

/* Sample keys (dim floats each, n of them) every `sub` steps per segment into pts, with each sample's arc length
 * in len: the number of samples. */
static int sample(const float *keys, int n, int dim, int sub, float *pts, float *len, int max)
{
    int i, j, m = 0, k;
    for (i = 0; i + 1 < n && m < max; i++)
        for (j = 0; j < sub && m < max; j++) {
            const float *p0 = keys + dim * (i > 0 ? i - 1 : 0), *p1 = keys + dim * i, *p2 = keys + dim * (i + 1);
            const float *p3 = keys + dim * (i + 2 < n ? i + 2 : n - 1);
            cr(pts + m * dim, p0, p1, p2, p3, (float)j / sub, dim);
            m++;
        }
    if (m < max) {
        memcpy(pts + m * dim, keys + dim * (n - 1), sizeof(float) * dim);
        m++;
    }
    len[0] = 0;
    for (i = 1; i < m; i++) {
        float d = 0;
        for (k = 0; k < dim; k++)
            d += (pts[i * dim + k] - pts[(i - 1) * dim + k]) * (pts[i * dim + k] - pts[(i - 1) * dim + k]);
        len[i] = len[i - 1] + sqrtf(d);
    }
    return m;
}

/* the sample before arc length s (binary search) and how far on to the next */
static int locate(const float *len, int m, float s, float *f)
{
    int lo = 0, hi = m - 1;
    if (s <= 0) {
        *f = 0;
        return 0;
    }
    if (s >= len[m - 1]) {
        *f = 1;
        return m - 2;
    }
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (len[mid] <= s)
            lo = mid;
        else
            hi = mid;
    }
    *f = (s - len[lo]) / (len[lo + 1] - len[lo] > 1e-6f ? len[lo + 1] - len[lo] : 1e-6f);
    return lo;
}

/* ---- The river: west to east, its meanders incised into the plateau; arc lengths from RIVER_REF's key (the
 * core's west), so the far ring's reaches of it are at negative arc lengths ---------------------------------- */
static const float river_keys[][2] = {
    { -7600, 640 }, { -6500, 820 }, { -5500, 520 }, { -4700, 720 }, { -3900, 420 }, { -3200, 560 }, { -2500, 300 },
    { -1980, 420 },
    { -1760, 330 }, { -1540, 240 }, { -1320, 300 }, { -1100, 190 }, { -880, 250 }, { -660, 150 }, { -440, 210 },
    { -230, 100 }, { -20, 170 }, { 190, 60 }, { 400, 130 }, { 610, 10 }, { 820, 80 }, { 1030, -40 }, { 1250, 20 },
    { 1470, -90 }, { 1700, -40 },
    { 1950, 30 }, { 2500, -160 }, { 3200, 40 }, { 3900, -220 }, { 4700, -60 }, { 5500, -320 }, { 6400, -150 },
    { 7600, -360 },
};
#define RIVER_KEYS ((int)(sizeof river_keys / sizeof river_keys[0]))
#define RIVER_REF 8
#define RIVER_SUB 64
#define RIVER_MAX (RIVER_KEYS * RIVER_SUB + 1)
static float river_pts[RIVER_MAX][2], river_len_[RIVER_MAX];
static int river_m;
static float river_s0;                  /* the arc length at RIVER_REF's key */

static void river_init(void)
{
    if (!river_m) {
        river_m = sample(&river_keys[0][0], RIVER_KEYS, 2, RIVER_SUB, &river_pts[0][0], river_len_, RIVER_MAX);
        river_s0 = river_len_[RIVER_REF * RIVER_SUB];
    }
}

float gc_river_len(void)
{
    river_init();
    return river_len_[river_m - 1] - river_s0;
}

void gc_river_at(float s, float *x, float *z, float *dx, float *dz)
{
    float f, ex, ez, l;
    int i;
    river_init();
    i = locate(river_len_, river_m, s + river_s0, &f);
    *x = river_pts[i][0] + (river_pts[i + 1][0] - river_pts[i][0]) * f;
    *z = river_pts[i][1] + (river_pts[i + 1][1] - river_pts[i][1]) * f;
    /* the direction over a few metres either side: smooth through the samples' corners */
    {
        int a = i > 2 ? i - 2 : 0, b = i + 3 < river_m ? i + 3 : river_m - 1;
        ex = river_pts[b][0] - river_pts[a][0];
        ez = river_pts[b][1] - river_pts[a][1];
    }
    l = sqrtf(ex * ex + ez * ez);
    *dx = l > 0 ? ex / l : 1;
    *dz = l > 0 ? ez / l : 0;
}

float gc_river_nearest(float x, float z, float *signed_d)
{
    float best = 1e30f, bs = 0, sd = 0;
    int i;
    river_init();
    for (i = 0; i + 1 < river_m; i++) {
        float ax = river_pts[i][0], az = river_pts[i][1], ux = river_pts[i + 1][0] - ax, uz = river_pts[i + 1][1] - az;
        float uu = ux * ux + uz * uz, t = uu > 0 ? ((x - ax) * ux + (z - az) * uz) / uu : 0, px, pz, d;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        px = ax + ux * t, pz = az + uz * t;
        d = (x - px) * (x - px) + (z - pz) * (z - pz);
        if (d < best) {
            float l = sqrtf(uu);
            best = d;
            bs = river_len_[i] + (river_len_[i + 1] - river_len_[i]) * t;
            /* left of the way downstream: (uz, -ux) */
            sd = l > 0 ? ((x - px) * uz - (z - pz) * ux) / l : 0;
        }
    }
    *signed_d = sd >= 0 ? sqrtf(best) : -sqrtf(best);
    return bs - river_s0;
}

/* ---- The flight ---------------------------------------------------------------------------------------- */
/* Over the canyon the flight is given as stations along the river: (river arc length, distance left of its middle
 * line, height), their arc lengths increasing (a station behind the one before it would turn the craft round and
 * back in a second). Before them the approach over the desert from the south-south-west, after them the climb out
 * to the north over the mesas. */
static const float stations[][3] = {
    { GC_S_DIVE - 20, -150, 14 },       /* the south rim (the canyon's walls are about 120 m from its middle) */
    { GC_S_DIVE + 40, -112, 13 },       /* over the edge */
    { GC_S_DIVE + 100, -74, -24 },      /* diving over the bench */
    { GC_S_DIVE + 160, -24, -63 },
    { GC_S_DIVE + 208, -6, -78 },       /* into the gorge (half way between the last and the arch) */
    { GC_S_ARCH, 0, -82 },              /* under the natural bridge */
    { GC_S_ARCH + 60, 2, -81 },
    { GC_S_HOODOO - 50, -4, -80 },
    { GC_S_HOODOO, 2, -80 },            /* between the hoodoos */
    { GC_S_HOODOO + 60, 4, -81 },
    { GC_S_TRESTLE - 60, 0, -83 },
    { GC_S_TRESTLE, 0, -84 },           /* under the trestle */
    { GC_S_TRESTLE + 60, -4, -82 },
    { GC_S_RANCH - 60, -8, -80 },
    { GC_S_RANCH, -6, -79 },            /* past the ranch (on the floodplain, north) */
    { GC_S_RANCH + 50, -4, -76 },
    { GC_S_CLIMB - 20, 8, -70 },        /* climbing out to the north */
    { GC_S_CLIMB + 25, 40, -44 },
    { GC_S_CLIMB + 60, 84, -5 },
    { GC_S_CLIMB + 95, 134, 24 },       /* over the north rim */
};
#define NSTATIONS ((int)(sizeof stations / sizeof stations[0]))
#define PLANE_V 46.0f                   /* m/s */
#define PLANE_KEYS (NSTATIONS + 9)
#define PLANE_SUB 32
#define PLANE_MAX (PLANE_KEYS * PLANE_SUB + 1)
static float plane_pts[PLANE_MAX][3], plane_len_[PLANE_MAX];
static int plane_m;
static float plane_s0;                  /* the story starts this far along the path */

static void plane_init(void)
{
    float keys[PLANE_KEYS][3], x, z, dx, dz, hx, hz, l;
    int n = 0, i;
    if (plane_m)
        return;
    /* the approach: from 334 m before the rim, low over the sand, weaving a little (its first leg long enough that the
     * craft is under the arch at 13 s and under the trestle as the train crosses it, at GC_T_TRAIN) */
    gc_river_at(stations[0][0], &x, &z, &dx, &dz);
    x += dz * stations[0][1], z += -dx * stations[0][1];
    hx = 0.45f * dx + 0.89f * dz, hz = 0.45f * dz - 0.89f * dx;    /* mostly north (left of the river's way), a little east */
    l = sqrtf(hx * hx + hz * hz);
    hx /= l, hz /= l;
    {
        static const float ap[][3] = { { 334, 0, 12 }, { 220, 4, 11 }, { 140, -3, 12 }, { 70, 2, 12 } };
        for (i = 0; i < 4; i++) {
            float back = ap[i][0], side = ap[i][1];
            keys[n][0] = x - hx * back + hz * side;
            keys[n][1] = ap[i][2];
            keys[n][2] = z - hz * back - hx * side;
            n++;
        }
    }
    for (i = 0; i < NSTATIONS; i++) {
        gc_river_at(stations[i][0], &x, &z, &dx, &dz);
        keys[n][0] = x + dz * stations[i][1];
        keys[n][1] = stations[i][2];
        keys[n][2] = z - dx * stations[i][1];
        n++;
    }
    /* the climb on: over the plateau, levelling, banking round to the right along the canyon's north side */
    {
        float *p = keys[n - 1], *q = keys[n - 2], a = atan2f(p[2] - q[2], p[0] - q[0]), x = p[0], z = p[2], y = p[1];
        static const float turn[5][2] = { { 0.50f, 42 }, { 0.58f, 52 }, { 0.42f, 58 }, { 0.12f, 62 }, { 0.04f, 64 } };
        int k;
        for (k = 0; k < 5; k++) {
            a += turn[k][0];
            x += cosf(a) * 46.0f, z += sinf(a) * 46.0f;
            y = turn[k][1];
            keys[n][0] = x, keys[n][1] = y, keys[n][2] = z;
            n++;
        }
    }
    plane_m = sample(&keys[0][0], n, 3, PLANE_SUB, &plane_pts[0][0], plane_len_, PLANE_MAX);
    plane_s0 = 20.0f;                   /* (past the first key: the spline's ends are slack) */
}

float gc_plane_len(void)
{
    plane_init();
    return plane_len_[plane_m - 1];
}

float gc_plane_s(float t)
{
    plane_init();
    return plane_s0 + PLANE_V * t;
}

static void plane_pos(float s, float *p)
{
    float f;
    int i = locate(plane_len_, plane_m, s, &f), k;
    for (k = 0; k < 3; k++)
        p[k] = plane_pts[i][k] + (plane_pts[i + 1][k] - plane_pts[i][k]) * f;
}

/* the bank the turn at arc length s asks for (radians, > 0 to the right) */
static float plane_bank(float s)
{
    float p[3], c[3], d[3], turn, acc, bank;
    plane_pos(s, p);
    /* the turn from the heading's change over 30 m either side */
    plane_pos(s - 30, c);
    plane_pos(s + 30, d);
    {
        float h0x = p[0] - c[0], h0z = p[2] - c[2], h1x = d[0] - p[0], h1z = d[2] - p[2];
        float l0 = sqrtf(h0x * h0x + h0z * h0z), l1 = sqrtf(h1x * h1x + h1z * h1z);
        float cross = (h0x * h1z - h0z * h1x) / (l0 * l1 + 1e-6f);   /* > 0: turning right (z south, x east) */
        turn = asinf(cross < -1 ? -1 : cross > 1 ? 1 : cross) / ((l0 + l1) * 0.5f + 1e-6f);   /* radians a metre */
    }
    acc = PLANE_V * PLANE_V * turn;     /* the centripetal acceleration: bank so the lift turns it */
    bank = 0.6f * atanf(acc / 9.81f);  /* (a pilot's, not the physics': a turn's bank held under 40 degrees) */
    return bank > 0.7f ? 0.7f : bank < -0.7f ? -0.7f : bank;
}

void gc_plane_at(float t, float *pos, float *fwd, float *up, float *speed)
{
    float s = gc_plane_s(t), a[3], b[3], l, side[3], bank = 0;
    int k;
    plane_init();
    plane_pos(s, pos);
    /* forward: over 6 m either side */
    plane_pos(s - 6, a);
    plane_pos(s + 6, b);
    for (k = 0; k < 3; k++)
        fwd[k] = b[k] - a[k];
    l = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
    for (k = 0; k < 3; k++)
        fwd[k] /= l;
    /* the bank: what the turns ask for over 24 m (half a second) either side, so the craft rolls from one turn
     * into the next at about 115 degrees a second at most instead of flicking over where they meet */
    for (k = -4; k <= 4; k++)
        bank += (float)(5 - (k < 0 ? -k : k)) * plane_bank(s + 6.0f * k);
    bank /= 25.0f;
    /* up: the world's up made square to forward, then rolled by the bank about forward */
    side[0] = -fwd[2], side[1] = 0, side[2] = fwd[0];   /* to the right of forward, level */
    l = sqrtf(side[0] * side[0] + side[2] * side[2]);
    side[0] /= l, side[2] /= l;
    {
        float u0[3], cb = cosf(bank), sb = sinf(bank);
        u0[0] = side[1] * fwd[2] - side[2] * fwd[1];
        u0[1] = side[2] * fwd[0] - side[0] * fwd[2];
        u0[2] = side[0] * fwd[1] - side[1] * fwd[0];
        if (u0[1] < 0)
            u0[0] = -u0[0], u0[1] = -u0[1], u0[2] = -u0[2];
        for (k = 0; k < 3; k++)
            up[k] = u0[k] * cb + side[k] * sb;
    }
    *speed = PLANE_V;
}
