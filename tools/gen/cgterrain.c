/* cgterrain.c - GCANY's land (cg.h): the plateau with its mesas and buttes, the canyon carved along the river
 * (an inner gorge to the water, a bench, outer walls up to the rim, each wall's line wandering in alcoves and
 * spurs), a dirt road; meshed as right-triangle networks driven by the height's error and the light's (so
 * shadows' edges get vertices too), cut into chunks with a near and a far level of detail (the far one with
 * skirts), and a far ring of the same land, coarser, to the horizon. */
#include "cg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

float *hgt;
uint8_t *gkind;
static float *hflat;                    /* the core's heights without the mesas (the land's mesh: the mesas have theirs) */
static float *rd;                       /* the signed distance from the river's line at each core sample */
static float *cd;                       /* and from the canyon's (the river's, smoothed: the outer walls follow it) */

#define G GC_GRID
#define IDX(i, j) ((size_t)(j) * G + (i))
static float maxf_(float a, float b) { return a > b ? a : b; }
static float gx(int i) { return -GC_HALF + i * GC_STEP; }

/* ---- Lines and their distance fields ----------------------------------------------------------------------- */
typedef struct line { float (*p)[2]; int n; } line;
static line river_l, canyon_l;
static float *cl_len;                   /* the canyon line's arc length at each of its samples (strip_span) */
static float strip_s0, strip_s1;        /* the strip's span along the canyon's line (inside the core) */

static void lines_build(void)
{
    float len = gc_river_len(), s;
    int n = 0, k, j;
    river_l.p = (float (*)[2])malloc(12000 * sizeof *river_l.p);
    for (s = -9000; s < len && n < 12000; s += 2.0f) {
        float x, z, dx, dz;
        gc_river_at(s, &x, &z, &dx, &dz);
        river_l.p[n][0] = x, river_l.p[n][1] = z;
        n++;
    }
    river_l.n = n;
    /* the canyon's line: the river's averaged over 240 m either side (a tent's weights) */
    canyon_l.p = (float (*)[2])malloc((size_t)n * sizeof *canyon_l.p);
    canyon_l.n = n;
    for (k = 0; k < n; k++) {
        float sx = 0, sz = 0, sw = 0;
        for (j = -120; j <= 120; j++) {
            int q = k + j;
            float w = 121.0f - (float)abs(j);
            q = q < 0 ? 0 : q >= n ? n - 1 : q;
            sx += river_l.p[q][0] * w, sz += river_l.p[q][1] * w, sw += w;
        }
        canyon_l.p[k][0] = sx / sw, canyon_l.p[k][1] = sz / sw;
    }
}

/* the signed distance (left of the line's way, i.e. north, positive) to a line over an n x n grid */
static void line_field(const line *L, float *outd, int n, float x0, float step, float radius)
{
    int k;
    size_t q;
    for (q = 0; q < (size_t)n * n; q++)
        outd[q] = 1e9f;
    for (k = 0; k + 1 < L->n; k++) {
        float ax = L->p[k][0], az = L->p[k][1], ux = L->p[k + 1][0] - ax, uz = L->p[k + 1][1] - az;
        float uu = ux * ux + uz * uz, ul = sqrtf(uu);
        int i0, i1, j0, j1, i, j;
        if (uu <= 0)
            continue;
        if (ax < x0 - radius || ax > x0 + (n - 1) * step + radius || az < x0 - radius || az > x0 + (n - 1) * step + radius)
            continue;
        i0 = (int)floorf((ax - radius - x0) / step), i1 = (int)ceilf((ax + radius - x0) / step);
        j0 = (int)floorf((az - radius - x0) / step), j1 = (int)ceilf((az + radius - x0) / step);
        i0 = i0 < 0 ? 0 : i0, j0 = j0 < 0 ? 0 : j0, i1 = i1 > n - 1 ? n - 1 : i1, j1 = j1 > n - 1 ? n - 1 : j1;
        for (j = j0; j <= j1; j++)
            for (i = i0; i <= i1; i++) {
                float px = x0 + i * step - ax, pz = x0 + j * step - az, t = (px * ux + pz * uz) / uu, dx, dz, d;
                size_t o = (size_t)j * n + i;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                dx = px - ux * t, dz = pz - uz * t;
                d = dx * dx + dz * dz;
                if (d < outd[o] * outd[o]) {
                    float sd = sqrtf(d);
                    outd[o] = (dx * uz - dz * ux) / ul >= 0 ? sd : -sd;
                }
            }
    }
}

static void strip_span(void);

/* ---- The canyon's profile across it -------------------------------------------------------------------------- */
/* Its widths vary over the land by smooth 2-D noise (no seam where the nearest point of a bending line jumps),
 * and swell or narrow about the places the story visits. */
static float n2(float x, float z, float scale, uint32_t seed) { return (fbm(x / scale, z / scale, 2, seed) - 0.5f) * 3.2f; }
static float bump2(float x, float z, float s_place, float w)
{
    float px, pz, dx, dz, t;
    gc_river_at(s_place, &px, &pz, &dx, &dz);
    t = ((x - px) * (x - px) + (z - pz) * (z - pz)) / (w * w);
    t = 1 - t;
    return t > 0 ? t * t : 0;
}

typedef struct place_bumps { float hoodoo, ranch, arch, trestle; } place_bumps;
static place_bumps bumps_at(float x, float z)
{
    place_bumps b;
    b.hoodoo = bump2(x, z, GC_S_HOODOO, 110);
    b.ranch = bump2(x, z, GC_S_RANCH, 200);
    b.arch = bump2(x, z, GC_S_ARCH, 90);
    b.trestle = bump2(x, z, GC_S_TRESTLE, 100);
    return b;
}

/* the gorge's half width to its wall's top, the outer walls' foot from the canyon's line: at (x, z) on a side */
static float gorge_half(float x, float z, int side, const place_bumps *b)
{
    float g = 34.0f + 6.0f * n2(x, z, 190, 11u + side);
    g += 16.0f * b->hoodoo + (side ? 76.0f : 6.0f) * b->ranch - 9.0f * b->arch - 5.0f * b->trestle;
    return g;
}

static float bench_out(float x, float z, int side, const place_bumps *b)
{
    return 96.0f + 10.0f * n2(x, z, 260, 31u + side) + 12.0f * b->hoodoo + (side ? 62.0f : 0.0f) * b->ranch;
}

static float ease(int kd, float a, float b, float t)
{
    switch (kd) {
    case GK_ROCK:   /* a cliff: nearly straight, rounded at its top */
        return lerpf(a, b, t + 0.12f * sinf(t * CG_PI));
    case GK_SCREE:  /* a slope: concave */
        return lerpf(a, b, t * t * (1.4f - 0.4f * t));
    default:
        return lerpf(a, b, smooth01(t));
    }
}

static int seg_last;                    /* the profile's interval the last knots() call fell in */

static float knots(const float *kx, const float *ky, const int *kk, int n, float ad, int *kind)
{
    int k;
    for (k = 0; k + 1 < n; k++)
        if (ad < kx[k + 1]) {
            *kind = kk[k];
            seg_last = k;
            return ease(kk[k], ky[k], ky[k + 1], (ad - kx[k]) / (kx[k + 1] - kx[k]));
        }
    *kind = kk[n - 1];
    seg_last = n - 1;
    return ky[n - 1];
}

/* the gorge: the river's bed and banks, its floor, the talus and the inner wall up to the bench; past its lip no
 * bound (the outer profile decides) */
static float gorge_h(float x, float z, float d, const place_bumps *b, int *kind)
{
    int side = d > 0, kk[8];
    float ad = fabsf(d), g = gorge_half(x, z, side, b), w = 6.5f + 1.5f * n2(x, z, 70, 71u);
    float wob = 3.0f * n2(x, z, 64, 101u + side), kx[8], ky[8];
    int n = 0;
#define KNOT(xx, yy, kd) (kx[n] = (xx), ky[n] = (yy), kk[n] = (kd), n++)
    KNOT(0, -98.5f, GK_BED);
    KNOT(w, -96.2f, GK_BANK);
    KNOT(w + 3.5f, -93.9f, GK_FLOOD);
    KNOT(g - 10.0f + wob, -92.8f, GK_SCREE);
    KNOT(g - 5.5f + wob, -88.0f, GK_ROCK);
    KNOT(g + 0.6f + wob * 0.7f, -61.6f, GK_BENCH);
#undef KNOT
    if (ad >= kx[n - 1]) {
        *kind = GK_BENCH;
        seg_last = n;
        return -61.6f + (ad - kx[n - 1]) * 40.0f;
    }
    return knots(kx, ky, kk, n, ad, kind);
}

/* the outer canyon: the bench out to the walls' foot, the talus, the cliff, the rim; past it no bound */
static float outer_h(float x, float z, float d, const place_bumps *b, int *kind)
{
    int side = d > 0, kk[6];
    float ad = fabsf(d), B = bench_out(x, z, side, b), alc = 11.0f * n2(x, z, 90, 81u + side) + 3.0f * n2(x, z, 55, 91u + side);
    float wob = 1.5f * n2(x, z, 60, 111u + side), kx[6], ky[6];
    int n = 0;
#define KNOT(xx, yy, kd) (kx[n] = (xx), ky[n] = (yy), kk[n] = (kd), n++)
    KNOT(B + alc * 0.4f, -57.0f, GK_SCREE);
    KNOT(B + 15.0f + alc * 0.8f, -35.0f, GK_ROCK);
    KNOT(B + 22.0f + alc + wob * 0.5f, 0.0f, GK_SAND);
#undef KNOT
    if (ad < kx[0]) {                   /* the bench: rising gently to the walls' foot */
        *kind = GK_BENCH;
        seg_last = -1;
        return -61.0f + 4.0f * smooth01(ad / kx[0]) + 1.2f * (fbm(x / 31, z / 31, 2, 121u) - 0.5f);
    }
    if (ad >= kx[n - 1]) {
        *kind = GK_SAND;
        seg_last = n;
        return (ad - kx[n - 1]) * 40.0f;
    }
    return knots(kx, ky, kk, n, ad, kind);
}

/* ---- Mesas and buttes: lobed outlines (a noisy field's level line), a caprock wall, a talus apron ---------- */
typedef struct mesa {
    float x, z, r, h, cap, run, stretch, ang, lobes;
    uint32_t seed;
    int outcrop;                        /* a low rock ledge on the plateau (meshed into its chunk) */
} mesa;
#define MAXMESA 96
static mesa mesas[MAXMESA];
static int nmesas;

static float mesa_reach(const mesa *m) { return (m->r * 1.5f + 6.0f + m->run) * (m->stretch > 1 ? m->stretch : 1); }

static float mesa_h(const mesa *m, float x, float z, int *kind)
{
    float dx = x - m->x, dz = z - m->z, ca = cosf(m->ang), sa = sinf(m->ang), lx = dx * ca + dz * sa, lz = -dx * sa + dz * ca;
    float dist, f, q, rest;
    lx /= m->stretch;
    dist = sqrtf(lx * lx + lz * lz);
    if (dist > m->r * 1.5f + 6.0f + m->run)
        return 0;
    /* the outline: where 1 - dist/r plus lobes crosses 0; q about metres outside it */
    f = 1.0f - dist / m->r + m->lobes * (fbm(lx / (m->r * 0.55f), lz / (m->r * 0.55f), 3, m->seed) - 0.5f);
    q = -f * m->r * 0.8f;
    if (q < 0) {
        *kind = GK_BENCH;
        return m->h + 1.0f * (fbm(x / 23, z / 23, 2, m->seed) - 0.5f) - 1.2f * smooth01(1 + q / 6.0f);
    }
    if (q < 5.0f) {                     /* the caprock: a sheer wall */
        float t = q / 5.0f;
        *kind = GK_ROCK;
        return m->h - 1.2f - m->cap * m->h * (t + 0.10f * sinf(t * CG_PI));
    }
    rest = m->h * (1 - m->cap) - 1.2f;
    q -= 5.0f;
    if (q < m->run) {                   /* the slope under it, concave, a ledge near its top */
        float t = q / m->run, y = rest * (1 - t) * (1 - t) * (1 - 0.35f * t);
        if (t < 0.16f)
            y = lerpf(rest, rest * 0.80f, t / 0.16f), *kind = GK_ROCK;
        else
            *kind = t < 0.6f ? GK_SCREE : GK_SAND;
        return y;
    }
    *kind = GK_SAND;
    return 0;
}

static float plateau_base(float x, float z)
{
    return 3.0f * (fbm(x / 260, z / 260, 3, 7u) - 0.5f);
}

/* the land anywhere (core or ring) from the two lines' distances there */
static float land_m(float x, float z, float rdist, float cdist, int *kind, int with_mesas)
{
    float y = plateau_base(x, z), c;
    int k, kc = GK_SAND, km;
    *kind = GK_SAND;
    for (k = 0; k < (with_mesas ? nmesas : 0); k++) {
        const mesa *m = &mesas[k];
        float dx = x - m->x, dz = z - m->z, rr = mesa_reach(m), my;
        if (dx * dx + dz * dz > rr * rr)
            continue;
        my = mesa_h(m, x, z, &km);
        if (my > 0 && my + 0.5f * plateau_base(x, z) > y) {
            y = my + 0.5f * plateau_base(x, z);
            *kind = km;
        }
    }
    if (fabsf(cdist) < 420) {
        place_bumps b = bumps_at(x, z);
        c = outer_h(x, z, cdist, &b, &kc);
        if (c < y) {
            y = c;
            *kind = kc;
        }
        if (fabsf(rdist) < 260) {
            c = gorge_h(x, z, rdist, &b, &kc);
            if (c < y) {
                y = c;
                *kind = kc;
            }
        }
    }
    return y;
}

static float land(float x, float z, float rdist, float cdist, int *kind) { return land_m(x, z, rdist, cdist, kind, 1); }

/* which piece of the canyon's profile wins at a point: the plateau 0, the outer profile's intervals 10.., the
 * gorge's 30.. (north side + 100): the columns' knots go where it changes */
static int profile_id(float x, float z, float rdist, float cdist)
{
    float y = plateau_base(x, z), c;
    int id = 0, kc;
    if (fabsf(cdist) < 420) {
        place_bumps b = bumps_at(x, z);
        c = outer_h(x, z, cdist, &b, &kc);
        if (c < y)
            y = c, id = 10 + seg_last + 1 + (cdist > 0 ? 100 : 0);
        if (fabsf(rdist) < 260) {
            c = gorge_h(x, z, rdist, &b, &kc);
            if (c < y)
                y = c, id = 30 + seg_last + (rdist > 0 ? 100 : 0);
        }
    }
    return id;
}

/* ---- The road ------------------------------------------------------------------------------------------------ */
#define ROAD_N 400
static float road[ROAD_N][3];
static int nroad;

static void road_build(void)
{
    float p[3], f[3], u[3], spd, keys[5][2], rx, rz;
    int i, k;
    gc_plane_at(2.6f, p, f, u, &spd);
    /* across the flight at about 60 degrees, from the south-east to the north-west, bending */
    rx = f[0] * 0.5f - f[2] * 0.866f, rz = f[2] * 0.5f + f[0] * 0.866f;
    {
        float l = sqrtf(rx * rx + rz * rz);
        rx /= l, rz /= l;
    }
    for (k = 0; k < 5; k++) {
        float t = (k - 2) * 420.0f, bend = (k - 2) * (k - 2) * 38.0f;
        keys[k][0] = p[0] + rx * t - rz * bend;
        keys[k][1] = p[2] + rz * t + rx * bend;
    }
    nroad = 0;
    for (k = 0; k + 1 < 5 && nroad < ROAD_N; k++)
        for (i = 0; i < 80 && nroad < ROAD_N; i++) {
            float t = i / 80.0f, t2 = t * t, t3 = t2 * t;
            const float *p0 = keys[k > 0 ? k - 1 : 0], *p1 = keys[k], *p2 = keys[k + 1], *p3 = keys[k + 2 < 5 ? k + 2 : 4];
            int j;
            for (j = 0; j < 2; j++)
                road[nroad][j * 2] = 0.5f * (2 * p1[j] + (-p0[j] + p2[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t2 +
                                             (-p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j]) * t3);
            road[nroad][1] = 0;
            nroad++;
        }
}

static float road_dist(float x, float z)
{
    float best = 1e9f;
    int k;
    for (k = 0; k + 1 < nroad; k++) {
        float ax = road[k][0], az = road[k][2], ux = road[k + 1][0] - ax, uz = road[k + 1][2] - az;
        float uu = ux * ux + uz * uz, t = uu > 0 ? ((x - ax) * ux + (z - az) * uz) / uu : 0, d;
        t = clampf(t, 0, 1);
        d = (x - ax - ux * t) * (x - ax - ux * t) + (z - az - uz * t) * (z - az - uz * t);
        if (d < best)
            best = d;
    }
    return sqrtf(best);
}

/* ---- The railway's line: along the north bench near the walls' foot, over the gorge at GC_S_TRESTLE, on along
 * the south bench ------------------------------------------------------------------------------------------ */
float (*track)[3];
int ntrack;

static void track_line(void)
{
    static float raw[6000][3];
    float acc = 0, want = 0;
    int m = 0, k, n = 0, i0;
    float sw0 = 0, sw1 = 0;
    /* the canyon line's sample nearest the trestle's place: the side changes over 190 m round it */
    {
        float px, pz, dx, dz, best = 1e30f;
        gc_river_at(GC_S_TRESTLE, &px, &pz, &dx, &dz);
        i0 = 0;
        for (k = 0; k < canyon_l.n; k++) {
            float d = (canyon_l.p[k][0] - px) * (canyon_l.p[k][0] - px) + (canyon_l.p[k][1] - pz) * (canyon_l.p[k][1] - pz);
            if (d < best)
                best = d, i0 = k;
        }
        sw0 = (float)(i0 - 24), sw1 = (float)(i0 + 24);
    }
    track = (float (*)[3])malloc(3000 * sizeof *track);
    for (k = 1; k + 1 < canyon_l.n && m < 6000; k++) {
        float x = canyon_l.p[k][0], z = canyon_l.p[k][1], ux = canyon_l.p[k + 1][0] - canyon_l.p[k - 1][0];
        float uz = canyon_l.p[k + 1][1] - canyon_l.p[k - 1][1], l = sqrtf(ux * ux + uz * uz), lx, lz, t, dn, ds, d;
        place_bumps b;
        if (l <= 0)
            continue;
        lx = uz / l, lz = -ux / l;      /* left (north) */
        b = bumps_at(x, z);
        dn = bench_out(x + lx * 80, z + lz * 80, 1, &b) - 13.0f;
        ds = bench_out(x - lx * 80, z - lz * 80, 0, &b) - 13.0f;
        t = smooth01(((float)k - sw0) / (sw1 - sw0));
        d = lerpf(dn, -ds, t);
        raw[m][0] = x + lx * d, raw[m][1] = GC_BENCH_Y + 0.6f, raw[m][2] = z + lz * d;
        if (fabsf(raw[m][0]) > GC_HALF - 4 || fabsf(raw[m][2]) > GC_HALF - 4) {
            if (m)
                break;
            continue;
        }
        m++;
    }
    for (k = 0; k + 1 < m && n < 3000; k++) {
        float seg = sqrtf((raw[k + 1][0] - raw[k][0]) * (raw[k + 1][0] - raw[k][0]) + (raw[k + 1][2] - raw[k][2]) * (raw[k + 1][2] - raw[k][2]));
        while (want <= acc + seg && n < 3000) {
            float tt = (want - acc) / seg;
            track[n][0] = lerpf(raw[k][0], raw[k + 1][0], tt);
            track[n][1] = raw[k][1];
            track[n][2] = lerpf(raw[k][2], raw[k + 1][2], tt);
            n++;
            want += GC_TRACK_STEP;
        }
        acc += seg;
    }
    ntrack = n;
}

static float track_dist(float x, float z)
{
    float best = 1e9f;
    int k;
    for (k = 0; k + 1 < ntrack; k++) {
        float ax = track[k][0], az = track[k][2], ux = track[k + 1][0] - ax, uz = track[k + 1][2] - az;
        float uu = ux * ux + uz * uz, t, d;
        if (fabsf(x - ax) > 30 || fabsf(z - az) > 30)
            continue;
        t = uu > 0 ? ((x - ax) * ux + (z - az) * uz) / uu : 0;
        t = clampf(t, 0, 1);
        d = (x - ax - ux * t) * (x - ax - ux * t) + (z - az - uz * t) * (z - az - uz * t);
        if (d < best)
            best = d;
    }
    return sqrtf(best);
}

/* ---- Placing the mesas: clear of the canyon and the flight ------------------------------------------------- */
#define NPATH 141
static float path[NPATH][3];

static int clear_of_flight(float x, float z, float reach, float top)
{
    int k;
    for (k = 0; k < NPATH; k++) {
        float dx = path[k][0] - x, dz = path[k][2] - z;
        if (dx * dx + dz * dz < (reach + 40) * (reach + 40) && path[k][1] < top + 30)
            return 0;
    }
    return 1;
}

static void mesa_try(rng *r, float x, float z, float rad, float h, float stretch, float lobes)
{
    mesa *m;
    float d, best = 1e30f;
    int k;
    if (nmesas >= MAXMESA)
        return;
    m = &mesas[nmesas];
    m->x = x, m->z = z, m->r = rad, m->h = h;
    m->cap = rng_range(r, 0.32f, 0.48f);
    m->run = h * rng_range(r, 0.55f, 0.8f);
    m->stretch = stretch;
    m->ang = rng_range(r, 0, CG_PI);
    m->lobes = lobes;
    m->seed = rng_u32(r);
    for (k = 0; k < canyon_l.n; k += 4) {
        float dd = (canyon_l.p[k][0] - x) * (canyon_l.p[k][0] - x) + (canyon_l.p[k][1] - z) * (canyon_l.p[k][1] - z);
        if (dd < best)
            best = dd;
    }
    d = sqrtf(best);
    if (d < 200 + mesa_reach(m) || !clear_of_flight(x, z, mesa_reach(m), h))
        return;
    for (k = 0; k < nmesas; k++) {      /* (apart from each other: separate forms read better) */
        float dx = mesas[k].x - x, dz = mesas[k].z - z, sep = mesa_reach(&mesas[k]) * 0.75f + mesa_reach(m) * 0.75f;
        if (dx * dx + dz * dz < sep * sep)
            return;
    }
    nmesas++;
}

static void mesas_place(void)
{
    rng r = { 4401u };
    int k, tries;
    float sp;
    for (k = 0; k < NPATH; k++) {
        float f[3], u[3];
        gc_plane_at(k * 0.25f, path[k], f, u, &sp);
    }
    /* framing the flight: buttes beside the approach, a long mesa beyond the canyon ahead, the mesa the climb
     * passes over at its end (well under the flight), tall buttes about the panorama */
    {
        float p[3], f[3], u[3];
        gc_plane_at(1.0f, p, f, u, &sp);
        mesa_try(&r, p[0] - f[2] * 170 + f[0] * 140, p[2] + f[0] * 170 + f[2] * 140, 30, 82, 1.0f, 0.35f);
        mesa_try(&r, p[0] + f[2] * 230 + f[0] * 300, p[2] - f[0] * 230 + f[2] * 300, 46, 104, 1.3f, 0.45f);
        mesa_try(&r, p[0] - f[2] * 420 + f[0] * 380, p[2] + f[0] * 420 + f[2] * 380, 120, 60, 1.8f, 0.6f);
        gc_plane_at(33.0f, p, f, u, &sp);
        mesa_try(&r, p[0] + f[0] * 70, p[2] + f[2] * 70, 120, 36, 1.6f, 0.7f);
        mesa_try(&r, p[0] + f[0] * 460 + f[2] * 200, p[2] + f[2] * 460 - f[0] * 200, 100, 74, 1.4f, 0.6f);
        mesa_try(&r, p[0] + f[0] * 340 - f[2] * 300, p[2] + f[2] * 340 + f[0] * 300, 36, 120, 1.0f, 0.3f);
        mesa_try(&r, p[0] + f[0] * 620 - f[2] * 60, p[2] + f[2] * 620 + f[0] * 60, 28, 96, 1.2f, 0.3f);
    }
    /* a few more over the core's plateau: big lobed mesas, tall buttes */
    for (tries = 0; tries < 300 && nmesas < 18; tries++) {
        float x = rng_range(&r, -GC_HALF - 100, GC_HALF + 100), z = rng_range(&r, -GC_HALF - 100, GC_HALF + 100);
        int butte = rng_f(&r) < 0.45f;
        float rad = butte ? rng_range(&r, 22, 44) : rng_range(&r, 90, 200), h = butte ? rng_range(&r, 60, 120) : rng_range(&r, 30, 75);
        mesa_try(&r, x, z, rad, h, butte ? rng_range(&r, 1, 1.4f) : rng_range(&r, 1.2f, 2.2f), butte ? 0.3f : 0.7f);
    }
    /* the far ring's: great mesas and tall buttes to the horizon */
    for (tries = 0; tries < 900 && nmesas < 30; tries++) {
        float a = rng_range(&r, 0, 2 * CG_PI), dist = rng_range(&r, 1700, 6400);
        float x = cosf(a) * dist, z = sinf(a) * dist;
        int butte = rng_f(&r) < 0.45f;
        float rad = butte ? rng_range(&r, 60, 130) : rng_range(&r, 260, 640);
        float h = butte ? rng_range(&r, 140, 280) : rng_range(&r, 70, 180);
        mesa_try(&r, x, z, rad, h, rng_range(&r, 1, 1.9f), butte ? 0.3f : 0.7f);
    }
    printf("canyongen: %d mesas and buttes\n", nmesas);
}

/* ---- The plateau's own forms: dry washes running to the rim, slickrock swells, low rock ledges ---------------- */
typedef struct swell { float x, z, r, h; uint32_t seed; } swell;
#define MAXSWELL 64
static swell swells[MAXSWELL];
static int nswells;
static float *wash_d;                   /* the washes' carve at each core sample (metres down) */
static float *swell_v;                  /* the swells' rise at each core sample (metres up) */

static float swell_h(const swell *w, float x, float z)
{
    float dx = x - w->x, dz = z - w->z, d = sqrtf(dx * dx + dz * dz), a = atan2f(dz, dx);
    float re = w->r * (1 + 0.25f * (vnoise1(a * 1.6f + 10, w->seed) - 0.5f) * 2);
    if (d >= re)
        return 0;
    d /= re;
    return w->h * (1 - d * d) * (1 - d * d);
}

static int on_flight(float x, float z, float clear)
{
    int k;
    for (k = 0; k < NPATH; k++)
        if ((path[k][0] - x) * (path[k][0] - x) + (path[k][2] - z) * (path[k][2] - z) < clear * clear && path[k][1] < 60)
            return 1;
    return 0;
}

static void plateau_forms(void)
{
    rng r = { 5501u };
    int k, tries;
    /* low rock ledges: little mesas a few metres high, in loose groups about the approach and the climb's end */
    for (tries = 0; tries < 400 && nmesas < MAXMESA - 2; tries++) {
        float t = rng_f(&r) < 0.5f ? rng_range(&r, 0, 6) : rng_range(&r, 29, 35), p[3], f[3], u[3], sp, side, x, z;
        mesa *m;
        int j, ok = 1;
        gc_plane_at(t, p, f, u, &sp);
        side = rng_range(&r, 60, 380) * (rng_f(&r) < 0.5f ? -1 : 1);
        x = p[0] - f[2] * side + rng_range(&r, -60, 60), z = p[2] + f[0] * side + rng_range(&r, -60, 60);
        if (fabsf(x) > GC_HALF - 60 || fabsf(z) > GC_HALF - 60 || on_flight(x, z, 40))
            continue;
        for (j = 0; j < canyon_l.n; j += 6)
            if ((canyon_l.p[j][0] - x) * (canyon_l.p[j][0] - x) + (canyon_l.p[j][1] - z) * (canyon_l.p[j][1] - z) < 300.0f * 300.0f)
                ok = 0;
        for (j = 0; j < nmesas && ok; j++) {
            float dx = mesas[j].x - x, dz = mesas[j].z - z, sep = mesa_reach(&mesas[j]) + 40;
            if (dx * dx + dz * dz < sep * sep)
                ok = 0;
        }
        if (!ok || road_dist(x, z) < 30)
            continue;
        m = &mesas[nmesas++];
        m->x = x, m->z = z, m->r = rng_range(&r, 9, 22), m->h = rng_range(&r, 2.2f, 4.5f);
        m->cap = rng_range(&r, 0.55f, 0.75f), m->run = m->h * rng_range(&r, 1.5f, 2.5f);
        m->stretch = rng_range(&r, 1.0f, 2.2f), m->ang = rng_range(&r, 0, CG_PI), m->lobes = 0.6f, m->seed = rng_u32(&r);
        m->outcrop = 1;
        if (nmesas >= MAXMESA - 2 || nmesas >= 30 + 10)
            break;
    }
    /* slickrock: low swells of bare rock */
    for (tries = 0; tries < 600 && nswells < MAXSWELL; tries++) {
        float x = rng_range(&r, -GC_HALF + 40, GC_HALF - 40), z = rng_range(&r, -GC_HALF + 40, GC_HALF - 40);
        swell *w = &swells[nswells];
        int j, ok = 1;
        for (j = 0; j < canyon_l.n && ok; j += 6)
            if ((canyon_l.p[j][0] - x) * (canyon_l.p[j][0] - x) + (canyon_l.p[j][1] - z) * (canyon_l.p[j][1] - z) < 175.0f * 175.0f)
                ok = 0;
        if (!ok || on_flight(x, z, 45) || road_dist(x, z) < 40)
            continue;
        w->x = x, w->z = z, w->r = rng_range(&r, 14, 38), w->h = rng_range(&r, 1.2f, 3.2f), w->seed = rng_u32(&r);
        {   /* (wholly on the plateau: no part of it over the canyon's walls) */
            int a2, bad = 0;
            for (a2 = 0; a2 < 8 && !bad; a2++) {
                float px = x + cosf(a2 * CG_PI / 4) * w->r * 1.4f, pz = z + sinf(a2 * CG_PI / 4) * w->r * 1.4f, rd2 = 1e9f;
                for (j = 0; j < canyon_l.n; j += 4) {
                    float dd = (canyon_l.p[j][0] - px) * (canyon_l.p[j][0] - px) + (canyon_l.p[j][1] - pz) * (canyon_l.p[j][1] - pz);
                    if (dd < rd2)
                        rd2 = dd;
                }
                if (rd2 < 165.0f * 165.0f || bump2(px, pz, GC_S_RANCH, 300) > 0)
                    bad = 1;
            }
            if (bad)
                continue;
        }
        nswells++;
    }
    /* washes: shallow sandy channels from the rim out, oblique to the canyon, meandering, a branch each (the last
     * two across the closing shot's foreground, north of the canyon past the climb) */
    wash_d = (float *)calloc((size_t)G * G, sizeof *wash_d);
    for (k = 0; k < 20; k++) {
        float sline = k < 18 ? strip_s0 + 90.0f + k * (strip_s1 - strip_s0 - 180.0f) / 17.0f + rng_range(&r, -30, 30) : 0;
        float side = (k & 1) ? 1.0f : -1.0f, x, z, ux, uz, len, a;
        if (k >= 18) {                  /* (the canyon line's arc length nearest the flight at 33 s and 34.5 s) */
            float p[3], f[3], u[3], sp, best = 1e30f;
            int q;
            gc_plane_at(k == 18 ? 33.0f : 34.6f, p, f, u, &sp);
            for (q = 0; q < canyon_l.n; q++) {
                float dd = (canyon_l.p[q][0] - p[0]) * (canyon_l.p[q][0] - p[0]) + (canyon_l.p[q][1] - p[2]) * (canyon_l.p[q][1] - p[2]);
                if (dd < best)
                    best = dd, sline = cl_len[q] + (k == 18 ? 40.0f : -30.0f);
            }
            side = 1.0f;
        }
        int ci = 0, b, steps;
        /* the canyon line's sample at that arc length (cl_len) */
        while (ci + 1 < canyon_l.n && cl_len[ci] < sline)
            ci++;
        if (ci <= 0 || ci + 1 >= canyon_l.n)
            continue;
        ux = canyon_l.p[ci + 1][0] - canyon_l.p[ci - 1][0], uz = canyon_l.p[ci + 1][1] - canyon_l.p[ci - 1][1];
        len = sqrtf(ux * ux + uz * uz), ux /= len, uz /= len;
        x = canyon_l.p[ci][0] + uz * side * 110, z = canyon_l.p[ci][1] - ux * side * 110;
        a = atan2f(-ux * side, uz * side) + (rng_f(&r) < 0.5f ? 0.65f : -0.65f);   /* out from the canyon, oblique */
        len = rng_range(&r, 260, 560);
        for (b = 0; b < 2; b++) {
            float bx = x, bz = z, ba = a, blen = b ? len * 0.4f : len, s0 = b ? len * 0.35f : 0;
            if (b) {                    /* the branch: from a third of the way along, swinging off */
                int q;
                for (q = 0; q < (int)(s0 / 2); q++)
                    ba = a + 0.25f * sinf(q * 0.02f + k), bx += cosf(ba) * 2, bz += sinf(ba) * 2;
                ba += (rng_f(&r) < 0.5f ? 0.7f : -0.7f);
            }
            steps = (int)(blen / 2);
            {
                int q;
                for (q = 0; q < steps; q++) {
                    float t = (float)q / steps, along = s0 + q * 2, depth = (b ? 1.6f : 3.4f) * (1 - 0.7f * t), hw = (b ? 4.0f : 9.0f) * (1 - 0.5f * t);
                    int i0, i1, j0, j1, i, j;
                    ba += 0.05f * (vnoise1(along / 40.0f, 5600u + (uint32_t)(k * 2 + b)) - 0.5f);
                    bx += cosf(ba) * 2, bz += sinf(ba) * 2;
                    i0 = (int)((bx - hw - 2 + GC_HALF) / GC_STEP), i1 = (int)((bx + hw + 2 + GC_HALF) / GC_STEP) + 1;
                    j0 = (int)((bz - hw - 2 + GC_HALF) / GC_STEP), j1 = (int)((bz + hw + 2 + GC_HALF) / GC_STEP) + 1;
                    for (j = j0; j <= j1; j++)
                        for (i = i0; i <= i1; i++) {
                            float dx, dz, dd, c;
                            if (i < 0 || j < 0 || i >= G || j >= G)
                                continue;
                            dx = gx(i) - bx, dz = gx(j) - bz, dd = sqrtf(dx * dx + dz * dz) / hw;
                            if (dd >= 1)
                                continue;
                            c = depth * (1 - dd * dd) * (1 - dd * dd);
                            if (c > wash_d[IDX(i, j)])
                                wash_d[IDX(i, j)] = c;
                        }
                }
            }
        }
    }
}

/* ---- The core heightfield -------------------------------------------------------------------------------- */
void terrain_build(void)
{
    int i, j;
    hgt = (float *)malloc((size_t)G * G * sizeof *hgt);
    gkind = (uint8_t *)malloc((size_t)G * G);
    rd = (float *)malloc((size_t)G * G * sizeof *rd);
    cd = (float *)malloc((size_t)G * G * sizeof *cd);
    lines_build();
    strip_span();
    line_field(&river_l, rd, G, -GC_HALF, GC_STEP, 280);
    line_field(&canyon_l, cd, G, -GC_HALF, GC_STEP, 440);
    mesas_place();
    road_build();
    plateau_forms();
    hflat = (float *)malloc((size_t)G * G * sizeof *hflat);
    swell_v = (float *)calloc((size_t)G * G, sizeof *swell_v);
    for (j = 0; j < G; j++)
        for (i = 0; i < G; i++) {
            int k, k2;
            size_t q = IDX(i, j);
            hgt[q] = land(gx(i), gx(j), rd[q], cd[q], &k);
            hflat[q] = land_m(gx(i), gx(j), rd[q], cd[q], &k2, 0);
            gkind[q] = (uint8_t)k;
            if (k == GK_SAND && k2 == GK_SAND) {    /* the plateau's own forms */
                float sw = 0;
                int w;
                for (w = 0; w < nswells; w++) {
                    float dx = gx(i) - swells[w].x, dz = gx(j) - swells[w].z;
                    if (dx * dx + dz * dz < 2500.0f)
                        sw = fmaxf(sw, swell_h(&swells[w], gx(i), gx(j)));
                }
                swell_v[q] = sw;
                if (sw > 0.35f)
                    gkind[q] = GK_SLICK;
                hgt[q] += sw - wash_d[q];
                hflat[q] += sw - wash_d[q];
                if (wash_d[q] > 0.5f)
                    gkind[q] = GK_WASH;
            }
        }
    /* the road: a shallow cut along its line, its own kind */
    for (j = 0; j < G; j++)
        for (i = 0; i < G; i++) {
            size_t q = IDX(i, j);
            float d;
            if (gkind[q] != GK_SAND || fabsf(cd[q]) < 200)
                continue;
            d = road_dist(gx(i), gx(j));
            if (d < 7.0f) {
                hgt[q] -= 0.25f * smooth01((7.0f - d) / 3.0f);
                hflat[q] -= 0.25f * smooth01((7.0f - d) / 3.0f);
                if (d < 3.2f)
                    gkind[q] = GK_ROAD;
            }
        }
    /* the railway's bed on the benches: cut or filled to its level */
    track_line();
    for (j = 0; j < G; j++)
        for (i = 0; i < G; i++) {
            size_t q = IDX(i, j);
            float d, k;
            if (hgt[q] < GC_BENCH_Y - 10 || hgt[q] > GC_BENCH_Y + 12)
                continue;
            d = track_dist(gx(i), gx(j));
            if (d > 9.0f)
                continue;
            k = smooth01((9.0f - d) / 5.0f);
            if (gkind[q] == GK_BENCH || gkind[q] == GK_SCREE || d < 4.0f)
                hflat[q] = hgt[q] = lerpf(hgt[q], GC_BENCH_Y + 0.4f, k);
        }
    printf("canyongen: heightfield %dx%d, %d track points\n", G, G, ntrack);
}

float height_at(float x, float z)
{
    float fx = (x + GC_HALF) / GC_STEP, fz = (z + GC_HALF) / GC_STEP, tx, tz;
    int i, j;
    if (fx < 0 || fz < 0 || fx >= G - 1 || fz >= G - 1)
        return ring_height(x, z);
    i = (int)fx, j = (int)fz;
    tx = fx - i, tz = fz - j;
    return lerpf(lerpf(hgt[IDX(i, j)], hgt[IDX(i + 1, j)], tx), lerpf(hgt[IDX(i, j + 1)], hgt[IDX(i + 1, j + 1)], tx), tz);
}

void normal_at(float x, float z, float *n)
{
    float e = GC_STEP;
    v3(n, height_at(x - e, z) - height_at(x + e, z), 2 * e, height_at(x, z - e) - height_at(x, z + e));
    norm3(n);
}

/* ---- Albedos ------------------------------------------------------------------------------------------------ */
void rock_albedo(float y, float x, float z, float *alb)
{
    /* the formations' hues by height: deep red low in the gorge, orange-red through the walls, buff and cream
     * towards the caprock; a little wander so layers are not uniform */
    float t = y + 6.0f * (fbm(x / 90, z / 90, 2, 21u) - 0.5f), c[3];
    static const float LOW[3] = { 0.86f, 0.46f, 0.36f }, MID[3] = { 0.98f, 0.62f, 0.40f }, HIGH[3] = { 1.00f, 0.80f, 0.58f };
    static const float CAP[3] = { 1.00f, 0.90f, 0.74f };
    int k;
    for (k = 0; k < 3; k++) {
        if (t < -70)
            c[k] = LOW[k];
        else if (t < -40)
            c[k] = lerpf(LOW[k], MID[k], smooth01((t + 70) / 30));
        else if (t < 20)
            c[k] = lerpf(MID[k], HIGH[k], smooth01((t + 40) / 60));
        else
            c[k] = lerpf(HIGH[k], CAP[k], smooth01((t - 20) / 80));
    }
    memcpy(alb, c, sizeof c);
}

void ground_albedo(int i, int j, float *alb)
{
    size_t q = IDX(i, j);
    float x = gx(i), z = gx(j), n1 = fbm(x / 60, z / 60, 3, 31u), y = hgt[q];
    static const float SAND[3] = { 1.00f, 0.80f, 0.58f }, SAND2[3] = { 0.99f, 0.75f, 0.53f };
    static const float BENCH[3] = { 0.96f, 0.62f, 0.44f }, FLOOD[3] = { 0.52f, 0.66f, 0.38f };
    static const float BANK[3] = { 0.40f, 0.58f, 0.33f }, BED[3] = { 0.42f, 0.50f, 0.40f }, ROAD[3] = { 1.00f, 0.88f, 0.70f };
    static const float SCREE[3] = { 0.94f, 0.60f, 0.42f }, WASH[3] = { 1.00f, 0.90f, 0.74f }, SLICK[3] = { 1.00f, 0.70f, 0.56f };
    const float *a = SAND;
    float m[3];
    int k;
    switch (gkind[q]) {
    case GK_BENCH: a = BENCH; break;
    case GK_FLOOD: a = FLOOD; break;
    case GK_BANK: a = BANK; break;
    case GK_BED: a = BED; break;
    case GK_ROAD: a = ROAD; break;
    case GK_SCREE: case GK_ROCK: a = SCREE; break;
    case GK_WASH: a = WASH; break;
    case GK_SLICK: a = SLICK; break;
    default:
        {   /* and patches of darker desert pavement, varnished red-brown; the washes' margins grown with brush;
             * the slickrock swells ringed with varnish where they rise from the sand */
            static const float PAV[3] = { 0.80f, 0.52f, 0.38f }, BRUSH[3] = { 0.66f, 0.60f, 0.40f };
            float pav = 0.62f * smooth01((fbm(x / 150, z / 150, 3, 33u) - 0.54f) / 0.06f) +
                        0.30f * smooth01((fbm(x / 34, z / 34, 2, 35u) - 0.62f) / 0.05f);
            float wd = wash_d ? wash_d[q] : 0, sv = swell_v ? swell_v[q] : 0;
            float brush = wd > 0.04f ? 0.75f * (1.0f - smooth01((wd - 0.25f) / 0.25f)) : 0;
            float rim = sv > 0.08f ? 0.55f * (1.0f - smooth01((sv - 0.2f) / 0.15f)) : 0;
            for (k = 0; k < 3; k++) {
                m[k] = lerpf(SAND[k], SAND2[k], smooth01((n1 - 0.35f) / 0.3f));
                m[k] = lerpf(m[k], PAV[k], fminf(pav, 0.7f));
                m[k] = lerpf(m[k], PAV[k] * 0.92f, rim);
                m[k] = lerpf(m[k], BRUSH[k], brush);
            }
        }
        a = m;
    }
    for (k = 0; k < 3; k++)
        alb[k] = a[k];
    if (gkind[q] == GK_FLOOD) {        /* the floodplain's grass thins away from the water, to sand */
        float d = fabsf(rd[q]) - 14.0f, t = smooth01(d / 40.0f) * (0.5f + 0.5f * n1);
        for (k = 0; k < 3; k++)
            alb[k] = lerpf(alb[k], SAND2[k], t * 0.8f);
    }
    if (gkind[q] == GK_SCREE || gkind[q] == GK_BENCH) {    /* the rock's hue by height shows through */
        float r[3];
        rock_albedo(y, x, z, r);
        for (k = 0; k < 3; k++)
            alb[k] = alb[k] * 0.55f + r[k] * 0.45f;
    }
}

/* ---- The meshes: a right-triangle network (after Martini's), errors from the height and the light --------- */
#define TS (G - 1)
static float *err;

static void rtin_coords(uint32_t i, int ts, int *ax, int *ay, int *bx, int *by)
{
    uint32_t id = i + 2;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, cx = 0, cy = 0;
    if (id & 1)
        x1 = y1 = cx = ts;
    else
        x0 = y0 = cy = ts;
    while ((id >>= 1) > 1) {
        int mx = (x0 + x1) >> 1, my = (y0 + y1) >> 1;
        if (id & 1)
            x1 = x0, y1 = y0, x0 = cx, y0 = cy;
        else
            x0 = x1, y0 = y1, x1 = cx, y1 = cy;
        cx = mx, cy = my;
    }
    *ax = x0, *ay = y0, *bx = x1, *by = y1;
}

/* errors over a grid of n = ts + 1 samples: height h, a colour value c (weighted wc), splits forced for
 * triangles spanning more than `force` samples */
static const uint8_t *rtin_mask;        /* 1 inside the canyon's strip (dropped), 2 near its edge (kept small) */
static int band_leg = 16;               /* the largest leg (samples) near the strip's edge */
static const uint8_t *rtin_force;       /* vertices the mesh must have (the near level's on the chunks' borders) */

static void rtin_errors(float *e, const float *h, const float *c, float wc, int ts, int force)
{
    int n = ts + 1;
    uint32_t ntri = (uint32_t)ts * ts * 2 - 2, nparent = ntri - (uint32_t)ts * ts, i;
    memset(e, 0, (size_t)n * n * sizeof *e);
    for (i = ntri; i-- > 0;) {
        int ax, ay, bx, by, mx, my, cx, cy;
        size_t mid, a, b;
        float eh, ec, ee;
        rtin_coords(i, ts, &ax, &ay, &bx, &by);
        mx = (ax + bx) >> 1, my = (ay + by) >> 1;
        cx = mx + my - ay, cy = my + ax - mx;
        mid = (size_t)my * n + mx, a = (size_t)ay * n + ax, b = (size_t)by * n + bx;
        eh = fabsf(0.5f * (h[a] + h[b]) - h[mid]);
        ec = c ? fabsf(0.5f * (c[a] + c[b]) - c[mid]) * wc : 0;
        ee = eh > ec ? eh : ec;
        if (abs(bx - ax) > force || abs(by - ay) > force)
            ee = 1e30f;
        if (rtin_mask) {
            uint8_t m = rtin_mask[mid] | rtin_mask[a] | rtin_mask[b];
            if ((rtin_mask[mid] & rtin_mask[a] & rtin_mask[b] & 1) && !(m & 2))
                ee = 0;
            else if ((m & 2) && (abs(bx - ax) > band_leg || abs(by - ay) > band_leg))
                ee = 1e30f;
        }
        if (rtin_force && rtin_force[mid])
            ee = 1e30f;
        if (ee > e[mid])
            e[mid] = ee;
        if (i < nparent) {
            size_t l = (size_t)((ay + cy) >> 1) * n + ((ax + cx) >> 1), r = (size_t)((by + cy) >> 1) * n + ((bx + cx) >> 1);
            if (e[l] > e[mid]) e[mid] = e[l];
            if (e[r] > e[mid]) e[mid] = e[r];
        }
    }
}

typedef struct tri3 { int a, b, c; } tri3;
static tri3 *tris;
static int ntris, captris;

static void rtin_walk(const float *e, int n, float maxe, int ax, int ay, int bx, int by, int cx, int cy)
{
    int mx = (ax + bx) >> 1, my = (ay + by) >> 1;
    if (abs(ax - cx) + abs(ay - cy) > 1 && e[(size_t)my * n + mx] > maxe) {
        rtin_walk(e, n, maxe, cx, cy, ax, ay, mx, my);
        rtin_walk(e, n, maxe, bx, by, cx, cy, mx, my);
        return;
    }
    if (ntris == captris) {
        captris = captris ? captris * 2 : 65536;
        tris = (tri3 *)realloc(tris, (size_t)captris * sizeof *tris);
    }
    tris[ntris].a = ay * n + ax;
    tris[ntris].b = by * n + bx;
    tris[ntris].c = cy * n + cx;
    ntris++;
}

static void rtin_extract(const float *e, int ts, float maxe)
{
    ntris = 0;
    rtin_walk(e, ts + 1, maxe, 0, 0, ts, ts, ts, 0);
    rtin_walk(e, ts + 1, maxe, ts, ts, 0, 0, 0, ts);
}

/* A chunk's batches from the triangles in it: rock (strata up the walls) where steep, ground elsewhere. Vertices
 * shared within a batch; a rock vertex's u runs along x or z by which way its triangle faces. Skirts (the far
 * level) hang from the chunk's edges. */
static int *vmap;                       /* per (local sample, class) */
#define ROCK_P 48.0f                    /* the strata texture's period (m) */
#define GROUND_P 24.0f

static int tri_material(const float *p0, const float *p1, const float *p2, float *nrm)
{
    float e1[3], e2[3];
    int k;
    for (k = 0; k < 3; k++)
        e1[k] = p1[k] - p0[k], e2[k] = p2[k] - p0[k];
    cross3(nrm, e1, e2);
    if (nrm[1] < 0)
        nrm[0] = -nrm[0], nrm[1] = -nrm[1], nrm[2] = -nrm[2];
    norm3(nrm);
    return nrm[1] < 0.70f ? GC_M_ROCK : GC_M_GROUND;
}

static void sample_pos(int q, int n, float x0, float step, const float *h, float *p)
{
    v3(p, x0 + (q % n) * step, h[q], x0 + (q / n) * step);
}

static const float *mesh_h;             /* the heights the land's mesh is made from */

static int chunk_vertex(cbatch *b, int q, int cls, int lx, int lz, int csz, int mat)
{
    int key = ((lz * (csz + 1) + lx) * 3 + cls), v;
    float p[3], n[3], alb[3];
    if (vmap[key] >= 0)
        return vmap[key];
    sample_pos(q, G, -GC_HALF, GC_STEP, mesh_h, p);
    normal_at(p[0], p[2], n);
    if (mat == GC_M_ROCK)
        rock_albedo(p[1], p[0], p[2], alb);
    else
        ground_albedo(q % G, q / G, alb);
    if (mat == GC_M_ROCK)
        v = cv(b, p, n, alb, (cls == 1 ? p[2] : p[0]) / ROCK_P, -p[1] / ROCK_P);
    else
        v = cv(b, p, n, alb, p[0] / GROUND_P, p[2] / GROUND_P);
    b->v[v].gi = q;
    if (rtin_mask && (rtin_mask[q] & 1))    /* (under the strip's edge where they overlap) */
        b->v[v].p[1] -= 0.4f;
    vmap[key] = v;
    return v;
}

static void chunks_from(int lod)
{
    int csz = TS / GC_CHUNKS, c, t;
    int *order = (int *)malloc((size_t)ntris * sizeof *order), *first = (int *)calloc(NCORE + 1, sizeof *first);
    vmap = (int *)malloc((size_t)(csz + 1) * (csz + 1) * 3 * sizeof *vmap);
    /* (the triangles inside the canyon's strip are dropped: it has its own mesh) */
    if (rtin_mask) {
        int kept = 0;
        for (t = 0; t < ntris; t++) {
            int a = tris[t].a, b = tris[t].b, cc = tris[t].c;
            if (rtin_mask[a] & rtin_mask[b] & rtin_mask[cc] & 1)     /* (all of it under the strip) */
                continue;
            tris[kept++] = tris[t];
        }
        ntris = kept;
    }
    /* bucket the triangles by chunk */
    for (t = 0; t < ntris; t++) {
        int a = tris[t].a, b = tris[t].b, cc = tris[t].c;
        int cx = ((a % G) + (b % G) + (cc % G)) / 3 / csz, cz = ((a / G) + (b / G) + (cc / G)) / 3 / csz;
        first[cz * GC_CHUNKS + cx + 1]++;
    }
    for (c = 0; c < NCORE; c++)
        first[c + 1] += first[c];
    {
        int *fill = (int *)malloc(NCORE * sizeof *fill);
        memcpy(fill, first, NCORE * sizeof *fill);
        for (t = 0; t < ntris; t++) {
            int a = tris[t].a, b = tris[t].b, cc = tris[t].c;
            int cx = ((a % G) + (b % G) + (cc % G)) / 3 / csz, cz = ((a / G) + (b / G) + (cc / G)) / 3 / csz;
            order[fill[cz * GC_CHUNKS + cx]++] = t;
        }
        free(fill);
    }
    for (c = 0; c < NCORE; c++) {
        int i0 = (c % GC_CHUNKS) * csz, j0 = (c / GC_CHUNKS) * csz, k;
        for (k = 0; k < (csz + 1) * (csz + 1) * 3; k++)
            vmap[k] = -1;
        for (t = first[c]; t < first[c + 1]; t++) {
            const tri3 *tr = &tris[order[t]];
            float p0[3], p1[3], p2[3], nrm[3];
            int mat, cls, ia, ib, ic, q[3] = { tr->a, tr->b, tr->c }, v[3], j;
            cbatch *b;
            sample_pos(tr->a, G, -GC_HALF, GC_STEP, mesh_h, p0);
            sample_pos(tr->b, G, -GC_HALF, GC_STEP, mesh_h, p1);
            sample_pos(tr->c, G, -GC_HALF, GC_STEP, mesh_h, p2);
            mat = tri_material(p0, p1, p2, nrm);
            {   /* the river's bed and banks stay ground whatever their slope */
                int kd = gkind[tr->a];
                if (kd == GK_BED || kd == GK_BANK)
                    mat = GC_M_GROUND;
            }
            cls = mat == GC_M_ROCK ? (fabsf(nrm[0]) > fabsf(nrm[2]) ? 1 : 0) : 2;
            b = cb_get(c, mat, lod);
            for (j = 0; j < 3; j++)
                v[j] = chunk_vertex(b, q[j], cls, q[j] % G - i0, q[j] / G - j0, csz, mat);
            ia = v[0], ib = v[1], ic = v[2];
            {   /* up-facing: anticlockwise seen from above */
                float e1[3], e2[3], n2[3];
                int m;
                for (m = 0; m < 3; m++)
                    e1[m] = b->v[ib].p[m] - b->v[ia].p[m], e2[m] = b->v[ic].p[m] - b->v[ia].p[m];
                cross3(n2, e1, e2);
                if (n2[1] < 0)
                    k = ib, ib = ic, ic = k;
            }
            ctri(b, ia, ib, ic);
            /* the far level's skirts: an edge on the chunk's border hangs a strip down */
            if (lod == GC_LOD_FAR && 0) {     /* (no skirts: the far level has the near's border vertices) */
                int e2;
                for (e2 = 0; e2 < 3; e2++) {
                    int qa = q[e2], qb = q[(e2 + 1) % 3], xa = qa % G - i0, za = qa / G - j0, xb = qb % G - i0, zb = qb / G - j0;
                    if (!((xa == xb && (xa == 0 || xa == csz)) || (za == zb && (za == 0 || za == csz))))
                        continue;
                    {
                        int va = v[e2], vb = v[(e2 + 1) % 3], la, lb;
                        float pa[3], pb[3], out[3], e1[3], e3[3], n3[3], mid[3];
                        int m;
                        memcpy(pa, b->v[va].p, sizeof pa);
                        memcpy(pb, b->v[vb].p, sizeof pb);
                        pa[1] -= 8.0f, pb[1] -= 8.0f;
                        la = cv(b, pa, b->v[va].n, b->v[va].alb, b->v[va].uv[0], b->v[va].uv[1]);
                        b->v[la].gi = b->v[va].gi;
                        lb = cv(b, pb, b->v[vb].n, b->v[vb].alb, b->v[vb].uv[0], b->v[vb].uv[1]);
                        b->v[lb].gi = b->v[vb].gi;
                        for (m = 0; m < 3; m++) {
                            mid[m] = 0.5f * (b->v[va].p[m] + b->v[vb].p[m]);
                            e1[m] = b->v[vb].p[m] - b->v[va].p[m];
                            e3[m] = pa[m] - b->v[va].p[m];
                        }
                        v3(out, mid[0] - (gx(i0) + 0.5f * GC_CHUNK), 0, mid[2] - (gx(j0) + 0.5f * GC_CHUNK));
                        cross3(n3, e1, e3);
                        if (dot3(n3, out) > 0) {
                            ctri(b, va, vb, lb);
                            ctri(b, va, lb, la);
                        } else {
                            ctri(b, vb, va, la);
                            ctri(b, vb, la, lb);
                        }
                    }
                }
            }
        }
    }
    free(vmap);
    free(order);
    free(first);
}

/* ---- The canyon's strip: cross-sections along the canyon's line, each simplified by its height and light ---- */
#define SEG_LEN 96.0f
#define NEAR_COL 24.0f
#define FAR_COL 96.0f
#define STRIP_D 260                     /* samples either side of the line (1 m each) */
#define STRIP_W 256                     /* the strip's half width */
#define MAXK 96
#define PLATEAU_TOL 3.0f                /* the plateau past the rims: its height to 3 m, at both levels */
#define PLATEAU_KL 1.0f
typedef struct knot { float d, p[3], n[3], key; int id; } knot;
typedef struct column { float c[2], n[2]; int nk, nseg; int segid[MAXK]; knot k[MAXK]; } column;
static uint8_t *smask;

static float lum_at(float x, float z)
{
    float fx = (x + GC_HALF) / GC_STEP, fz = (z + GC_HALF) / GC_STEP, tx, tz, v[4];
    int i, j, k;
    fx = clampf(fx, 0, G - 1.001f), fz = clampf(fz, 0, G - 1.001f);
    i = (int)fx, j = (int)fz, tx = fx - i, tz = fz - j;
    for (k = 0; k < 4; k++) {
        const float *l = &grid_light[IDX(i + (k & 1), j + (k >> 1)) * 3];
        v[k] = l[0] * 0.3f + l[1] * 0.5f + l[2] * 0.2f;
    }
    return lerpf(lerpf(v[0], v[1], tx), lerpf(v[2], v[3], tx), tz);
}

static void light_bilinear(float x, float z, float *out)
{
    float fx = (x + GC_HALF) / GC_STEP, fz = (z + GC_HALF) / GC_STEP, tx, tz;
    int i, j, k, m;
    fx = clampf(fx, 0, G - 1.001f), fz = clampf(fz, 0, G - 1.001f);
    i = (int)fx, j = (int)fz, tx = fx - i, tz = fz - j;
    for (m = 0; m < 3; m++) {
        float v[4];
        for (k = 0; k < 4; k++)
            v[k] = grid_light[IDX(i + (k & 1), j + (k >> 1)) * 3 + m];
        out[m] = lerpf(lerpf(v[0], v[1], tx), lerpf(v[2], v[3], tx), tz);
    }
}

/* Douglas-Peucker over (d, h, lum): keep a sample where either strays from the chord by more than tol */
static void dp(const float *d, const float *h, const float *l, int a, int b, float tol, float kl, uint8_t *keep)
{
    int k, worst = -1;
    float we = tol;
    for (k = a + 1; k < b; k++) {
        float t = (d[k] - d[a]) / (d[b] - d[a]), eh = fabsf(h[k] - lerpf(h[a], h[b], t)), el = kl * fabsf(l[k] - lerpf(l[a], l[b], t));
        float e = eh > el ? eh : el;
        if (e > we)
            we = e, worst = k;
    }
    if (worst < 0)
        return;
    keep[worst] = 1;
    dp(d, h, l, a, worst, tol, kl, keep);
    dp(d, h, l, worst, b, tol, kl, keep);
}

/* the canyon's line by its own arc length: point and left normal */
static float *cl_len;
static void canyon_at(float s, float *c, float *n)
{
    int lo = 0, hi = canyon_l.n - 1, k;
    float f, dx, dz, l;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (cl_len[mid] <= s)
            lo = mid;
        else
            hi = mid;
    }
    f = (s - cl_len[lo]) / maxf_(cl_len[lo + 1] - cl_len[lo], 1e-6f);
    c[0] = lerpf(canyon_l.p[lo][0], canyon_l.p[lo + 1][0], f);
    c[1] = lerpf(canyon_l.p[lo][1], canyon_l.p[lo + 1][1], f);
    k = lo;
    {
        int a = k > 4 ? k - 4 : 0, b = k + 5 < canyon_l.n ? k + 5 : canyon_l.n - 1;
        dx = canyon_l.p[b][0] - canyon_l.p[a][0], dz = canyon_l.p[b][1] - canyon_l.p[a][1];
    }
    l = sqrtf(dx * dx + dz * dz);
    n[0] = dz / l, n[1] = -dx / l;
}

static float field_at(const float *f, float x, float z)
{
    int i = (int)((x + GC_HALF) / GC_STEP + 0.5f), j = (int)((z + GC_HALF) / GC_STEP + 0.5f);
    i = i < 0 ? 0 : i >= G ? G - 1 : i;
    j = j < 0 ? 0 : j >= G ? G - 1 : j;
    return f[IDX(i, j)];
}

/* A cross-section: knots where the profile's pieces meet (the same in every column, so neighbours pair up), more
 * inside each piece where its height or light bends (Douglas-Peucker); each knot's key orders it within its piece
 * (the piece's ordinal plus how far across it). */
static void column_make(column *col, float s, float tol, float kl)
{
    static float d[2 * STRIP_D + 1], h[2 * STRIP_D + 1], l[2 * STRIP_D + 1];
    static int id[2 * STRIP_D + 1];
    static uint8_t keep[2 * STRIP_D + 1];
    int k, lo = 0, hi = 2 * STRIP_D, side, a;
    canyon_at(s, col->c, col->n);
    for (k = 0; k <= 2 * STRIP_D; k++) {
        float x = col->c[0] + col->n[0] * (k - STRIP_D), z = col->c[1] + col->n[1] * (k - STRIP_D);
        d[k] = (float)(k - STRIP_D);
        h[k] = height_at(x, z);
        l[k] = lum_at(x, z);
        id[k] = profile_id(x, z, field_at(rd, x, z), field_at(cd, x, z));
        keep[k] = 0;
    }
    /* the same width everywhere (past the widest rim): the strip's edge is the canyon line's offset, and the land's
     * mesh is cut by the line's distance */
    (void)side;
    lo = STRIP_D - STRIP_W, hi = STRIP_D + STRIP_W;
    for (k = lo; k <= hi; k++)          /* (the plateau past either rim is one piece) */
        if (id[k] == 0)
            id[k] = k < STRIP_D ? 1 : 2;
    /* (a piece narrower than 3 m is its neighbour's: the fields' nearest samples flicker at a boundary) */
    for (k = lo + 1; k <= hi; k++)
        if (id[k] != id[k - 1]) {
            int e = k;
            while (e <= hi && id[e] == id[k])
                e++;
            if (e - k < 3 && e <= hi) {
                int j;
                for (j = k; j < e; j++)
                    id[j] = id[k - 1];
            }
        }
    keep[lo] = keep[hi] = 1;
    for (k = lo + 1; k <= hi; k++)
        if (id[k] != id[k - 1] && k - 1 > lo)
            keep[k] = 1;
    /* the railway's bed where the track crosses the column: a knot each side of its flat where the simplified profile
     * would leave it (the bed's few metres of cut or fill are under the simplifier's tolerance: the ties were buried in
     * the bench or stood off it), so the strip keeps it level under the track */
    {
        static uint8_t keep2[2 * STRIP_D + 1];
        int bed[8][2], nbed = 0, i;
        for (k = 0; k + 1 < ntrack && nbed < 8; k++) {
            float ex = track[k + 1][0] - track[k][0], ez = track[k + 1][2] - track[k][2], px = track[k][0] - col->c[0];
            float pz = track[k][2] - col->c[1], det = ex * col->n[1] - ez * col->n[0], dt, u, el, sn, half;
            int q0, q1;
            if (fabsf(det) < 1e-6f)
                continue;
            dt = (ex * pz - ez * px) / det;
            u = (col->n[0] * pz - col->n[1] * px) / det;
            if (u < 0 || u >= 1 || fabsf(dt) > STRIP_W - 4)
                continue;
            el = sqrtf(ex * ex + ez * ez);
            sn = fabsf(col->n[0] * ez - col->n[1] * ex) / el;     /* the sine of the track's angle to the column */
            half = 3.0f / maxf_(sn, 0.15f);
            q0 = (int)floorf(dt - half + 0.5f) + STRIP_D, q1 = (int)floorf(dt + half + 0.5f) + STRIP_D;
            if (q0 > lo && q1 < hi && fabsf(h[q0] - (GC_BENCH_Y + 0.4f)) < 0.3f && fabsf(h[q1] - (GC_BENCH_Y + 0.4f)) < 0.3f)
                bed[nbed][0] = q0, bed[nbed][1] = q1, nbed++;
        }
        if (nbed) {     /* the profile simplified without them: does it keep the bed within 0.3 m? */
            memcpy(keep2, keep, sizeof keep2);
            for (a = lo; a < hi;) {
                int b = a + 1;
                while (b < hi && !keep2[b])
                    b++;
                dp(d, h, l, a, b, id[a] == 1 || id[a] == 2 ? PLATEAU_TOL : tol, id[a] == 1 || id[a] == 2 ? PLATEAU_KL : kl,
                   keep2);
                a = b;
            }
            for (i = 0; i < nbed; i++) {
                float worst = 0;
                int q;
                for (q = bed[i][0]; q <= bed[i][1]; q++) {
                    int qa = q, qb = q;
                    while (qa > lo && !keep2[qa])
                        qa--;
                    while (qb < hi && !keep2[qb])
                        qb++;
                    worst = fmaxf(worst, fabsf((qb > qa ? lerpf(h[qa], h[qb], (float)(q - qa) / (qb - qa)) : h[qa]) - h[q]));
                }
                if (worst > 0.3f)
                    keep[bed[i][0]] = keep[bed[i][1]] = 1;
            }
        }
    }
    /* inside each piece (the plateau's past the rims finer, the same at both levels: its washes) */
    for (a = lo; a < hi;) {
        int b = a + 1;
        while (b < hi && !keep[b])
            b++;
        dp(d, h, l, a, b, id[a] == 1 || id[a] == 2 ? PLATEAU_TOL : tol, id[a] == 1 || id[a] == 2 ? PLATEAU_KL : kl, keep);
        a = b;
    }
    col->nk = 0;
    col->nseg = 0;
    for (k = lo; k <= hi && col->nk < MAXK; k++)
        if (keep[k]) {
            knot *q = &col->k[col->nk++];
            q->d = d[k];
            q->id = id[k];
            v3(q->p, col->c[0] + col->n[0] * d[k], h[k], col->c[1] + col->n[1] * d[k]);
            if (!col->nseg || col->segid[col->nseg - 1] != id[k] || k == hi) {
                if (col->nseg < MAXK && k < hi)
                    col->segid[col->nseg++] = id[k];
            }
        }
    /* the keys: a piece's rank across the canyon (the same in every column, whichever pieces a column lacks) plus
     * the fraction across it */
    {
        int i0;
        for (k = 0; k < col->nk; k = i0) {
            int e = k + 1, id0 = col->k[k].id, rank, j;
            float d0, d1;
            while (e < col->nk && col->k[e].id == id0)
                e++;
            rank = id0 == 1 ? 0 : id0 == 2 ? 29 : id0 >= 130 ? 15 + (id0 - 130) : id0 >= 110 ? 23 + (id0 - 110)
                 : id0 >= 30 ? 7 + (37 - id0) : 1 + (15 - id0);
            d0 = col->k[k].d, d1 = e < col->nk ? col->k[e].d : col->k[col->nk - 1].d;
            for (j = k; j < e; j++)
                col->k[j].key = rank + (d1 > d0 ? (col->k[j].d - d0) / (d1 - d0) : 0) * 0.999f;
            i0 = e;
        }
    }
}

static int vmode;                       /* 0: the vertices' light from the grid; 1: the far ring's mesas (lit simply) */
float seg_rims[NSTRIP_MAX][2][4];

static int strip_vertex(cbatch *b, int *map, int key, const knot *q, int mat, int cls)
{
    float n[3], alb[3], lt[3];
    int v, i = (int)((q->p[0] + GC_HALF) / GC_STEP + 0.5f), j = (int)((q->p[2] + GC_HALF) / GC_STEP + 0.5f), m;
    if (map[key] >= 0)
        return map[key];
    i = i < 0 ? 0 : i >= G ? G - 1 : i;
    j = j < 0 ? 0 : j >= G ? G - 1 : j;
    if (vmode == 0) {
        normal_at(q->p[0], q->p[2], n);
        if (mat == GC_M_ROCK)
            rock_albedo(q->p[1], q->p[0], q->p[2], alb);
        else
            ground_albedo(i, j, alb);
        light_bilinear(q->p[0], q->p[2], lt);
    } else {                            /* the far ring's: facing the sun or not, the sky */
        float f;
        memcpy(n, q->n, sizeof n);
        if (mat == GC_M_ROCK)
            rock_albedo(q->p[1], q->p[0], q->p[2], alb);
        else
            v3(alb, 1.0f, 0.78f, 0.56f);
        f = clampf(n[0] * GC_SUN_X + n[1] * GC_SUN_Y + n[2] * GC_SUN_Z, 0, 1);
        f = f > 0 ? 0.18f + 0.82f * f : 0;
        lt[0] = GC_SUN_R * f + GC_AMB_R * ((0.62f + 0.38f * n[1]) * 0.85f + GC_FILL) + GC_BOUNCE_R * 0.25f;
        lt[1] = GC_SUN_G * f + GC_AMB_G * ((0.62f + 0.38f * n[1]) * 0.85f + GC_FILL) + GC_BOUNCE_G * 0.25f;
        lt[2] = GC_SUN_B * f + GC_AMB_B * ((0.62f + 0.38f * n[1]) * 0.85f + GC_FILL) + GC_BOUNCE_B * 0.25f;
    }
    for (m = 0; m < 3; m++)
        alb[m] *= lt[m];
    gc_fit(alb);
    if (mat == GC_M_ROCK)
        v = cv(b, q->p, n, alb, (cls == 1 ? q->p[2] : q->p[0]) / ROCK_P, -q->p[1] / ROCK_P);
    else
        v = cv(b, q->p, n, alb, q->p[0] / GROUND_P, q->p[2] / GROUND_P);
    b->v[v].lit = 1;
    map[key] = v;
    return v;
}

/* one triangle of the strip into its segment's batch (material by its slope; the river's bed and banks ground) */
static void strip_tri(int cell, int lod, const knot *ka, int ia, int ca, const knot *kb, int ib, int cb_, const knot *kc,
                      int ic, int cc, int *map)
{
    float e1[3], e2[3], n[3];
    int mat, cls, kd, k, i, j, part;
    const knot *q[3] = { ka, kb, kc };
    int col_[3] = { ca, cb_, cc }, kn[3] = { ia, ib, ic }, v[3];
    cbatch *b;
    for (k = 0; k < 3; k++)
        e1[k] = kb->p[k] - ka->p[k], e2[k] = kc->p[k] - ka->p[k];
    cross3(n, e1, e2);
    if (dot3(n, n) < 1e-6f)             /* (a sliver at a fan's middle) */
        return;
    if (n[1] < 0)
        n[0] = -n[0], n[1] = -n[1], n[2] = -n[2];
    norm3(n);
    mat = n[1] < 0.70f ? GC_M_ROCK : GC_M_GROUND;
    i = (int)(((ka->p[0] + kb->p[0] + kc->p[0]) / 3 + GC_HALF) / GC_STEP + 0.5f);
    j = (int)(((ka->p[2] + kb->p[2] + kc->p[2]) / 3 + GC_HALF) / GC_STEP + 0.5f);
    i = i < 0 ? 0 : i >= G ? G - 1 : i;
    j = j < 0 ? 0 : j >= G ? G - 1 : j;
    kd = gkind[IDX(i, j)];
    if (kd == GK_BED || kd == GK_BANK)
        mat = GC_M_GROUND;
    cls = mat == GC_M_ROCK ? (fabsf(n[0]) > fabsf(n[2]) ? 1 : 0) : 2;
    part = 0;
    {   /* the interior below the rims by side (the plateau past them, and the mesas' rays, part 0); a triangle from the
         * plateau's last knot to the rim is the plateau's too (hidden with the interior, the ground by the rim would
         * be missing seen from outside the canyon, its plants standing on nothing) */
#define PLATEAU_ID(k) ((k)->id == 1 || (k)->id == 2)
        if (cell >= STRIP0 && cell < STRIP0 + NSTRIP && lod == GC_LOD_FAR && !PLATEAU_ID(ka) && !PLATEAU_ID(kb) && !PLATEAU_ID(kc))
            part = ka->d + kb->d + kc->d > 0 ? GC_BF_NORTH : GC_BF_SOUTH;
#undef PLATEAU_ID
        b = cb_get_part(cell, mat, lod, part);
    }
    for (k = 0; k < 3; k++)
        v[k] = strip_vertex(b, map, (((col_[k] * MAXK + kn[k]) * 3 + cls) * 3 + (part == GC_BF_SOUTH ? 1 : part ? 2 : 0)), q[k],
                            mat, cls);
    {   /* up-facing */
        float f1[3], f2[3], n2[3];
        for (k = 0; k < 3; k++)
            f1[k] = b->v[v[1]].p[k] - b->v[v[0]].p[k], f2[k] = b->v[v[2]].p[k] - b->v[v[0]].p[k];
        cross3(n2, f1, f2);
        if (n2[1] < 0)
            k = v[1], v[1] = v[2], v[2] = k;
    }
    ctri(b, v[0], v[1], v[2]);
}

/* stitch two columns (knots sorted by d) into triangles: A's knots a0..a1 with B's b0..b1 (their own indices kept) */
static void stitch_range(int cell, int lod, const column *A, int a0, int a1, int ca, const column *B, int b0, int b1, int cb_,
                         int *map)
{
    int i = a0, j = b0, same = A->nseg > 0 && B->nseg > 0;     /* (the strip's columns: by rank; the mesas' rays: by d) */
    while (i < a1 || j < b1) {
        int adv_a;
        if (i >= a1)
            adv_a = 0;
        else if (j >= b1)
            adv_a = 1;
        else if (same && (int)A->k[i + 1].key == (int)B->k[j + 1].key) {
            /* (within a piece: the shorter diagonal; where one column has a knot its neighbour lacks, the key's
             * order alone ran a slope from one column's foot of a cliff to the other's top, a fin out of the wall) */
            const float *a1 = A->k[i + 1].p, *b0 = B->k[j].p, *a0 = A->k[i].p, *b1 = B->k[j + 1].p;
            float da = (a1[0] - b0[0]) * (a1[0] - b0[0]) + (a1[1] - b0[1]) * (a1[1] - b0[1]) + (a1[2] - b0[2]) * (a1[2] - b0[2]);
            float db = (a0[0] - b1[0]) * (a0[0] - b1[0]) + (a0[1] - b1[1]) * (a0[1] - b1[1]) + (a0[2] - b1[2]) * (a0[2] - b1[2]);
            adv_a = da <= db;
        } else if (same)
            adv_a = A->k[i + 1].key <= B->k[j + 1].key;
        else
            adv_a = A->k[i + 1].d <= B->k[j + 1].d;
        if (adv_a) {
            strip_tri(cell, lod, &A->k[i], i, ca, &B->k[j], j, cb_, &A->k[i + 1], i + 1, ca, map);
            i++;
        } else {
            strip_tri(cell, lod, &A->k[i], i, ca, &B->k[j], j, cb_, &B->k[j + 1], j + 1, cb_, map);
            j++;
        }
    }
}

static void stitch(int cell, int lod, const column *A, int ca, const column *B, int cb_, int *map)
{
    stitch_range(cell, lod, A, 0, A->nk - 1, ca, B, 0, B->nk - 1, cb_, map);
}

static void strip_span(void)
{
    int k;
    cl_len = (float *)malloc((size_t)canyon_l.n * sizeof *cl_len);
    cl_len[0] = 0;
    for (k = 1; k < canyon_l.n; k++)
        cl_len[k] = cl_len[k - 1] + sqrtf((canyon_l.p[k][0] - canyon_l.p[k - 1][0]) * (canyon_l.p[k][0] - canyon_l.p[k - 1][0]) +
                                          (canyon_l.p[k][1] - canyon_l.p[k - 1][1]) * (canyon_l.p[k][1] - canyon_l.p[k - 1][1]));
    /* the span inside the core: where the line's x is within it (the canyon runs west to east) */
    strip_s0 = -1, strip_s1 = -1;
    for (k = 0; k < canyon_l.n; k++) {
        if (canyon_l.p[k][0] > -GC_HALF + 10 && strip_s0 < 0)
            strip_s0 = cl_len[k];
        if (canyon_l.p[k][0] < GC_HALF - 10)
            strip_s1 = cl_len[k];
    }
}

/* the canyon's strip segment a point belongs to (by the nearest point of the canyon's line) */
int canyon_cell(float x, float z)
{
    float best = 1e30f, sbest = 0;
    int k, seg;
    for (k = 0; k < canyon_l.n; k++) {
        float d = (canyon_l.p[k][0] - x) * (canyon_l.p[k][0] - x) + (canyon_l.p[k][1] - z) * (canyon_l.p[k][1] - z);
        if (d < best)
            best = d, sbest = cl_len[k];
    }
    seg = (int)floorf((sbest - strip_s0) / SEG_LEN);
    seg = seg < 0 ? 0 : seg >= NSTRIP ? NSTRIP - 1 : seg;
    return STRIP0 + seg;
}

/* A column's plateau past each rim, to the canyon's first knot (the rim, where its profile starts down): the south
 * one knots 0..*ps, the north one *pn..nk-1, those rims the edges the plateau and the canyon share */
static void plateau_runs(const column *c, int *ps, int *pn)
{
    int i = 0, j = c->nk - 1;
    while (i + 1 < c->nk - 1 && (c->k[i].id == 1 || c->k[i].id == 2))
        i++;
    while (j - 1 > i && (c->k[j].id == 1 || c->k[j].id == 2))
        j--;
    *ps = i, *pn = j;
}

/* A skirt of rock hanging from the plateau's edge by the canyon (knots e0, e1 of two of the near level's columns),
 * facing the canyon (in: the way, level), in the far level: where the far level's canyon ends short of the plateau's
 * edge (its rim a chord of the near level's) it fills what would show the sky through the rim */
static void plateau_skirt(int cell, const float *e0, const float *e1, const float *in)
{
    cbatch *b = cb_get_part(cell, GC_M_ROCK, GC_LOD_FAR, 0);
    float q[4][3], n[3], f1[3], f2[3], fn[3], alb[3];
    int k, v0, cls = fabsf(in[0]) > fabsf(in[2]) ? 1 : 0;
    for (k = 0; k < 3; k++) {   /* (its top the plateau's edge itself, its foot leaning back: never a wall's plane) */
        q[0][k] = e0[k], q[1][k] = e1[k];
        q[2][k] = e1[k] - in[k] * 2.0f, q[3][k] = e0[k] - in[k] * 2.0f;
    }
    q[2][1] -= 28.0f, q[3][1] -= 28.0f;
    v3(n, in[0], 0, in[2]);
    norm3(n);
    v0 = b->nv;
    for (k = 0; k < 4; k++) {
        rock_albedo(q[k][1], q[k][0], q[k][2], alb);
        cv(b, q[k], n, alb, (cls ? q[k][2] : q[k][0]) / ROCK_P, -q[k][1] / ROCK_P);
    }
    for (k = 0; k < 3; k++)
        f1[k] = q[1][k] - q[0][k], f2[k] = q[2][k] - q[0][k];
    cross3(fn, f1, f2);
    if (dot3(fn, n) > 0) {
        ctri(b, v0, v0 + 1, v0 + 2);
        ctri(b, v0, v0 + 2, v0 + 3);
    } else {
        ctri(b, v0, v0 + 2, v0 + 1);
        ctri(b, v0, v0 + 3, v0 + 2);
    }
}

static void strip_build(void)
{
    int k, seg, lod, nseg;
    (void)k;
    int *maps[3], m0;
    for (m0 = 0; m0 < 3; m0++)
        maps[m0] = (int *)malloc((size_t)16 * MAXK * 9 * sizeof *maps[m0]);
    nseg = (int)ceilf((strip_s1 - strip_s0) / SEG_LEN);
    if (nseg > NSTRIP)
        nseg = NSTRIP;
    for (lod = GC_LOD_NEAR; lod <= GC_LOD_FAR; lod++) {
        float step = lod == GC_LOD_NEAR ? NEAR_COL : FAR_COL, tol = lod == GC_LOD_NEAR ? 4.0f : 8.0f, kl = lod == GC_LOD_NEAR ? 1.5f : 1.0f;
        int ncol_seg = (int)(SEG_LEN / step + 0.5f), ntri0 = 0;
        static column cols[16];
        for (seg = 0; seg < nseg; seg++) {
            int c, m;
            for (m = 0; m < 3; m++)
                for (k = 0; k < 16 * MAXK * 9; k++)
                    maps[m][k] = -1;
            for (c = 0; c <= ncol_seg; c++) {
                float s = strip_s0 + seg * SEG_LEN + c * SEG_LEN / ncol_seg;
                /* the segment's end columns the same at both levels (the far level's): they meet without cracks */
                int edge = c == 0 || c == ncol_seg;
                column_make(&cols[c], s, edge ? 8.0f : tol, edge ? 1.0f : kl);
            }
            /* The plateau past the rims is the same at both levels (the near level's columns, its washes to 3 m: seen
             * from the plateau it is near long before the canyon is, and drawn coarse there its washes and swells would
             * come and go as the level changed); the canyon between near or far. They meet at the rims: the far
             * level's a chord of the near's, a skirt of rock under the plateau's edge fills what would show */
            for (c = 0; c < ncol_seg; c++) {
                int qs[2], qn[2], e;
                for (e = 0; e < 2; e++)
                    plateau_runs(&cols[c + e], &qs[e], &qn[e]);
                if (lod == GC_LOD_NEAR) {   /* (in each level's own batches: no draws more) */
                    int lv;
                    for (lv = GC_LOD_NEAR; lv <= GC_LOD_FAR; lv++) {
                        stitch_range(STRIP0 + seg, lv, &cols[c], 0, qs[0], c, &cols[c + 1], 0, qs[1], c + 1,
                                     maps[lv == GC_LOD_NEAR ? 1 : 0]);
                        stitch_range(STRIP0 + seg, lv, &cols[c], qn[0], cols[c].nk - 1, c, &cols[c + 1], qn[1],
                                     cols[c + 1].nk - 1, c + 1, maps[lv == GC_LOD_NEAR ? 1 : 2]);
                    }
                    {   /* the skirts, under the near level's edges, in the far level */
                        float in_s[3], in_n[3];
                        v3(in_s, cols[c].n[0], 0, cols[c].n[1]);    /* (the south plateau's way into the canyon: north) */
                        v3(in_n, -cols[c].n[0], 0, -cols[c].n[1]);
                        plateau_skirt(STRIP0 + seg, cols[c].k[qs[0]].p, cols[c + 1].k[qs[1]].p, in_s);
                        plateau_skirt(STRIP0 + seg, cols[c].k[qn[0]].p, cols[c + 1].k[qn[1]].p, in_n);
                    }
                }
                stitch_range(STRIP0 + seg, lod, &cols[c], qs[0], qn[0], c, &cols[c + 1], qs[1], qn[1], c + 1,
                             maps[lod == GC_LOD_NEAR ? 1 : 0]);
            }
            if (lod == GC_LOD_NEAR) {   /* the rims at the segment's ends: each side's first knot of the plateau */
                int e, sd;
                for (e = 0; e < 2; e++) {
                    const column *cl = &cols[e ? ncol_seg : 0];
                    for (sd = 0; sd < 2; sd++) {
                        int q2 = sd ? cl->nk - 1 : 0, step2 = sd ? -1 : 1;
                        while (q2 + step2 >= 0 && q2 + step2 < cl->nk && (cl->k[q2 + step2].id == 1 || cl->k[q2 + step2].id == 2))
                            q2 += step2;
                        seg_rims[seg][sd][e * 2] = cl->k[q2].p[0];
                        seg_rims[seg][sd][e * 2 + 1] = cl->k[q2].p[2];
                    }
                }
            }
        }
        for (k = 0; k < nbatches; k++)
            if (batches[k].cell >= STRIP0 && batches[k].cell < STRIP0 + NSTRIP && batches[k].lod == lod)
                ntri0 += batches[k].ni / 3;
        printf("canyongen: the canyon's strip, %s: %d segments, %d triangles\n", lod == GC_LOD_NEAR ? "near" : "far", nseg,
               ntri0);
    }
    for (m0 = 0; m0 < 3; m0++)
        free(maps[m0]);
    /* the mask the land's mesh is cut by: well inside the strip's edge (1), and round that edge (2: small triangles,
     * so none kept reaches far in) */
    smask = (uint8_t *)calloc((size_t)G * G, 1);
    for (k = 0; k < G * G; k++) {
        float d = fabsf(cd[k]);
        smask[k] = (uint8_t)((d < STRIP_W - 1 ? 1 : 0) | (d > STRIP_W - 50 && d < STRIP_W + 24 ? 2 : 0));
    }
}

/* ---- The mesas: rays out from each one's middle, each simplified by its height (and the light), stitched round;
 * the core's at two levels of detail into the chunk of their middle, the ring's once into its sector, lit simply ---- */
static float mesa_alone(const mesa *m, float x, float z, float *nrm)
{
    int k;
    float e = 2.0f, hx0, hx1, hz0, hz1, h = maxf_(plateau_base(x, z), mesa_h(m, x, z, &k) + 0.5f * plateau_base(x, z));
    if (nrm) {
        hx0 = maxf_(plateau_base(x - e, z), mesa_h(m, x - e, z, &k) + 0.5f * plateau_base(x - e, z));
        hx1 = maxf_(plateau_base(x + e, z), mesa_h(m, x + e, z, &k) + 0.5f * plateau_base(x + e, z));
        hz0 = maxf_(plateau_base(x, z - e), mesa_h(m, x, z - e, &k) + 0.5f * plateau_base(x, z - e));
        hz1 = maxf_(plateau_base(x, z + e), mesa_h(m, x, z + e, &k) + 0.5f * plateau_base(x, z + e));
        v3(nrm, hx0 - hx1, 2 * e, hz0 - hz1);
        norm3(nrm);
    }
    return h;
}

static void ray_make(column *col, const mesa *m, float ang, float d1, float stepd, float tol, float kl, int ring)
{
    static float d[600], h[600], l[600];
    static int kd[600];
    static uint8_t keep[600];
    int k, n = (int)(d1 / stepd) + 1, a;
    n = n > 600 ? 600 : n < 2 ? 2 : n;
    col->c[0] = m->x, col->c[1] = m->z, col->n[0] = cosf(ang), col->n[1] = sinf(ang);
    col->nseg = 0;
    for (k = 0; k < n; k++) {
        float x = m->x + col->n[0] * k * stepd, z = m->z + col->n[1] * k * stepd;
        d[k] = k * stepd;
        h[k] = ring ? mesa_alone(m, x, z, NULL) : height_at(x, z);
        l[k] = ring ? 0 : lum_at(x, z);
        if (mesa_h(m, x, z, &kd[k]) <= 0)
            kd[k] = GK_SAND;
        keep[k] = 0;
    }
    /* the mesa's own pieces (its top, its wall, the ledge, the talus, the plain) each start with a knot */
    keep[0] = keep[n - 1] = 1;
    for (k = 1; k < n; k++)
        if (kd[k] != kd[k - 1])
            keep[k] = keep[k - 1] = 1;
    for (a = 0; a < n - 1;) {
        int b = a + 1;
        while (b < n - 1 && !keep[b])
            b++;
        dp(d, h, l, a, b, tol, kl, keep);
        a = b;
    }
    col->nk = 0;
    for (k = 0; k < n && col->nk < MAXK; k++)
        if (keep[k]) {
            knot *q = &col->k[col->nk++];
            q->d = q->key = d[k];
            q->id = 0;
            v3(q->p, m->x + col->n[0] * d[k], h[k] - (k == n - 1 ? 0.4f : 0), m->z + col->n[1] * d[k]);
            if (ring)
                mesa_alone(m, q->p[0], q->p[2], q->n);
        }
}

static int ring_cell = RING0 + NRING_GROUND, mesa_cell = MESAC0;

static void mesas_mesh(int core)
{
    static column cols[64];
    int *map = (int *)malloc((size_t)64 * MAXK * 9 * sizeof *map), i, k, ntri0 = 0;
    for (i = 0; i < nmesas; i++) {
        const mesa *m = &mesas[i];
        float reach = mesa_reach(m) + 8.0f, circ = 2 * CG_PI * m->r * (m->stretch > 1 ? m->stretch : 1) * 1.2f;
        int in = fabsf(m->x) < GC_HALF - 40 && fabsf(m->z) < GC_HALF - 40, lod;
        if (in != core || (!core && sqrtf(m->x * m->x + m->z * m->z) > GC_FAR - 400))
            continue;
        if (m->outcrop)
            reach = mesa_reach(m) + 3.0f, circ = 2 * CG_PI * m->r * m->stretch;
        int own = core ? mesa_cell++ : -1;
        if (own >= MESAC0 + NMESAC)
            own = -1;
        for (lod = core ? GC_LOD_NEAR : GC_LOD_ALL; lod <= (core ? (own >= 0 ? GC_LOD_VFAR : GC_LOD_FAR) : GC_LOD_ALL); lod++) {
            int nc = (int)(circ / (lod == GC_LOD_NEAR ? 18.0f : lod == GC_LOD_FAR ? 45.0f : 90.0f)), c, cell;
            int ncmax = lod == GC_LOD_NEAR ? 12 : lod == GC_LOD_FAR ? 7 : 6;
            float tol = lod == GC_LOD_NEAR ? 4.0f : lod == GC_LOD_FAR ? 14.0f : 30.0f, kl = lod == GC_LOD_NEAR ? 1.5f : 0.0f;
            nc = nc < (lod == GC_LOD_NEAR ? 10 : 6) ? (lod == GC_LOD_NEAR ? 10 : 6) : nc > ncmax ? ncmax : nc;
            if (m->outcrop)
                nc = lod == GC_LOD_NEAR ? 8 : 5, tol = lod == GC_LOD_NEAR ? 1.0f : 3.5f;
            if (lod == GC_LOD_VFAR && m->outcrop)
                continue;               /* (a low ledge past vfar_dist: nothing) */
            if (lod == GC_LOD_VFAR)
                nc = 5, tol = 40.0f, kl = 0;
            cell = core ? (own >= 0 ? own : core_cell(m->x, m->z)) : ring_cell++;
            if (!core && ring_cell > RING0 + NRING)
                continue;
            for (k = 0; k < 64 * MAXK * 9; k++)
                map[k] = -1;
            for (c = 0; c < nc; c++)
                ray_make(&cols[c], m, 2 * CG_PI * c / nc + m->ang, reach, core ? 1.0f : 4.0f, tol, kl, !core);
            vmode = !core;
            for (c = 0; c < nc; c++)
                stitch(cell, lod, &cols[c], c, &cols[(c + 1) % nc], (c + 1) % nc, map);
            vmode = 0;
        }
    }
    for (k = 0; k < nbatches; k++)
        if (batches[k].cell < NCORE || (batches[k].cell >= RING0 && batches[k].cell < RING0 + NRING))
            ntri0 += batches[k].ni / 3;
    printf("canyongen: mesas (%s) meshed: %d triangles there so far\n", core ? "core" : "ring", ntri0);
    free(map);
}

void terrain_meshes(const float *light)
{
    float *c = (float *)malloc((size_t)G * G * sizeof *c);
    size_t q;
    int lod;
    /* the colour value the error follows: the light's brightness times the ground's (albedo) */
    for (q = 0; q < (size_t)G * G; q++) {
        float alb[3];
        ground_albedo((int)(q % G), (int)(q / G), alb);
        c[q] = (light[q * 3] * 0.3f + light[q * 3 + 1] * 0.5f + light[q * 3 + 2] * 0.2f) *
               (alb[0] * 0.3f + alb[1] * 0.5f + alb[2] * 0.2f);
    }
    strip_build();
    mesas_mesh(1);
    rtin_mask = smask;
    mesh_h = hflat;
    err = (float *)malloc((size_t)G * G * sizeof *err);
    for (lod = GC_LOD_NEAR; lod <= GC_LOD_FAR; lod++) {
        float maxe = lod == GC_LOD_NEAR ? 3.0f : 20.0f, wc = lod == GC_LOD_NEAR ? 3.0f : 1.5f;
        band_leg = lod == GC_LOD_NEAR ? 16 : 32;
        rtin_errors(err, hflat, c, wc, TS, TS / GC_CHUNKS);
        rtin_extract(err, TS, maxe);
        printf("canyongen: core %s: %d triangles\n", lod == GC_LOD_NEAR ? "near" : "far", ntris);
        if (lod == GC_LOD_NEAR) {       /* the near level's vertices on the chunks' borders: the far level keeps them */
            uint8_t *force = (uint8_t *)calloc((size_t)G * G, 1);
            int t, k2, csz = TS / GC_CHUNKS;
            for (t = 0; t < ntris; t++) {
                int v[3] = { tris[t].a, tris[t].b, tris[t].c };
                for (k2 = 0; k2 < 3; k2++)
                    if ((v[k2] % G) % csz == 0 || (v[k2] / G) % csz == 0)
                        force[v[k2]] = 1;
            }
            rtin_force = force;
        }
        chunks_from(lod);
    }
    free((void *)rtin_force);
    rtin_force = NULL;
    rtin_mask = NULL;
    free(c);
    free(err);
    err = NULL;
}

/* ---- The far ring: the same land, coarser, to the horizon ---------------------------------------------------- */
#define RG 257
#define RTS (RG - 1)
static float *rh, *rlight, *rhf;
static float ring_x0, ring_step;

static float ring_flat(float x, float z)
{
    float fx = (x - ring_x0) / ring_step, fz = (z - ring_x0) / ring_step, tx, tz;
    int i, j;
    fx = clampf(fx, 0, RG - 1.001f), fz = clampf(fz, 0, RG - 1.001f);
    i = (int)fx, j = (int)fz;
    tx = fx - i, tz = fz - j;
    return lerpf(lerpf(rhf[(size_t)j * RG + i], rhf[(size_t)j * RG + i + 1], tx),
                 lerpf(rhf[(size_t)(j + 1) * RG + i], rhf[(size_t)(j + 1) * RG + i + 1], tx), tz);
}

float ring_height(float x, float z)
{
    float fx = (x - ring_x0) / ring_step, fz = (z - ring_x0) / ring_step, tx, tz;
    int i, j;
    if (!rh)
        return 0;
    fx = clampf(fx, 0, RG - 1.001f), fz = clampf(fz, 0, RG - 1.001f);
    i = (int)fx, j = (int)fz;
    tx = fx - i, tz = fz - j;
    return lerpf(lerpf(rh[(size_t)j * RG + i], rh[(size_t)j * RG + i + 1], tx),
                 lerpf(rh[(size_t)(j + 1) * RG + i], rh[(size_t)(j + 1) * RG + i + 1], tx), tz);
}

static int in_core(float x, float z, float margin)
{
    return fabsf(x) < GC_HALF - margin && fabsf(z) < GC_HALF - margin;
}

void ring_build(void)
{
    float *s_ = (float *)malloc((size_t)RG * RG * sizeof *s_), *d_ = (float *)malloc((size_t)RG * RG * sizeof *d_);
    /* (s_: the canyon line's distance here, d_ the river's) */
    uint8_t *kd = (uint8_t *)malloc((size_t)RG * RG);
    float *c = (float *)malloc((size_t)RG * RG * sizeof *c);
    int i, j, t;
    ring_step = 2 * GC_FAR / RTS;
    ring_x0 = -GC_FAR;
    rh = (float *)malloc((size_t)RG * RG * sizeof *rh);
    rhf = (float *)malloc((size_t)RG * RG * sizeof *rhf);
    rlight = (float *)malloc((size_t)RG * RG * 3 * sizeof *rlight);
    line_field(&river_l, d_, RG, ring_x0, ring_step, 300);
    line_field(&canyon_l, s_, RG, ring_x0, ring_step, 460);
    for (j = 0; j < RG; j++)
        for (i = 0; i < RG; i++) {
            int k;
            float x = ring_x0 + i * ring_step, z = ring_x0 + j * ring_step;
            size_t q = (size_t)j * RG + i;
            int k2;
            rh[q] = land(x, z, d_[q], s_[q], &k);
            rhf[q] = land_m(x, z, d_[q], s_[q], &k2, 0);
            kd[q] = (uint8_t)k2;
            if (in_core(x, z, 0))
                rhf[q] -= 4.0f;         /* (under the core's own land where they overlap) */
        }
    /* its light: the sun by marching the ring's heights, the sky by a few horizons */
    for (j = 0; j < RG; j++)
        for (i = 0; i < RG; i++) {
            size_t q = (size_t)j * RG + i;
            float x = ring_x0 + i * ring_step, z = ring_x0 + j * ring_step, n[3], p[3], sun = 1, dir, sky = 0;
            float alb[3], l[3], f;
            int a;
            v3(n, ring_height(x - ring_step, z) - ring_height(x + ring_step, z), 2 * ring_step,
               ring_height(x, z - ring_step) - ring_height(x, z + ring_step));
            norm3(n);
            v3(p, x, rh[q] + 1.0f, z);
            for (dir = ring_step * 0.7f; dir < 1600; dir += ring_step * 0.7f) {
                float yy = p[1] + GC_SUN_Y * dir;
                if (yy > 330)
                    break;
                if (ring_height(p[0] + GC_SUN_X * dir, p[2] + GC_SUN_Z * dir) > yy) {
                    sun = 0;
                    break;
                }
            }
            for (a = 0; a < 8; a++) {
                float ax = cosf(a * CG_PI / 4), az = sinf(a * CG_PI / 4), hmax = -1;
                for (dir = ring_step; dir < 900; dir *= 1.5f) {
                    float e = (ring_height(x + ax * dir, z + az * dir) - rh[q]) / dir;
                    if (e > hmax)
                        hmax = e;
                }
                sky += 1.0f - clampf(hmax / sqrtf(1 + hmax * hmax), 0, 1);
            }
            sky /= 8;
            f = clampf(n[0] * GC_SUN_X + n[1] * GC_SUN_Y + n[2] * GC_SUN_Z, 0, 1) * sun;
            l[0] = GC_SUN_R * f + GC_AMB_R * (sky * (0.55f + 0.45f * n[1]) + GC_FILL) + GC_BOUNCE_R * (1 - sky);
            l[1] = GC_SUN_G * f + GC_AMB_G * (sky * (0.55f + 0.45f * n[1]) + GC_FILL) + GC_BOUNCE_G * (1 - sky);
            l[2] = GC_SUN_B * f + GC_AMB_B * (sky * (0.55f + 0.45f * n[1]) + GC_FILL) + GC_BOUNCE_B * (1 - sky);
            memcpy(&rlight[q * 3], l, sizeof l);
            if (n[1] < 0.7f)
                rock_albedo(rh[q], x, z, alb);
            else if (kd[q] == GK_BED || kd[q] == GK_BANK || kd[q] == GK_FLOOD)
                v3(alb, 0.52f, 0.60f, 0.40f);
            else
                v3(alb, 1.0f, 0.76f, 0.54f);
            c[q] = (l[0] * 0.3f + l[1] * 0.5f + l[2] * 0.2f) * (alb[0] * 0.3f + alb[1] * 0.5f + alb[2] * 0.2f);
        }
    err = (float *)malloc((size_t)RG * RG * sizeof *err);
    rtin_errors(err, rhf, c, 0.0f, RTS, RTS / 4);
    rtin_extract(err, RTS, 90.0f);
    printf("canyongen: ring: %d triangles before the core's are cut\n", ntris);
    for (t = 0; t < ntris; t++) {
        int q[3] = { tris[t].a, tris[t].b, tris[t].c }, v[3], k, cell, mat, cls;
        float p[3][3], nrm[3], cx = 0, cz = 0;
        cbatch *b;
        for (k = 0; k < 3; k++) {
            sample_pos(q[k], RG, ring_x0, ring_step, rhf, p[k]);
            cx += p[k][0] / 3, cz += p[k][2] / 3;
        }
        if (in_core(p[0][0], p[0][2], 30) && in_core(p[1][0], p[1][2], 30) && in_core(p[2][0], p[2][2], 30))
            continue;
        mat = tri_material(p[0], p[1], p[2], nrm);
        cls = fabsf(nrm[0]) > fabsf(nrm[2]) ? 1 : 0;
        /* 4 x 4 squares (the ones round the middle hold what's left of the core's edge) */
        {
            int qx = (int)floorf((cx + GC_FAR) / (GC_FAR / 2)), qz = (int)floorf((cz + GC_FAR) / (GC_FAR / 2));
            qx = qx < 0 ? 0 : qx > 3 ? 3 : qx, qz = qz < 0 ? 0 : qz > 3 ? 3 : qz;
            cell = RING0 + qz * 4 + qx;
        }
        b = cb_get(cell, mat, GC_LOD_ALL);
        for (k = 0; k < 3; k++) {
            float n[3], alb[3], col[3], u, vv;
            int m;
            v3(n, ring_flat(p[k][0] - ring_step, p[k][2]) - ring_flat(p[k][0] + ring_step, p[k][2]), 2 * ring_step,
               ring_flat(p[k][0], p[k][2] - ring_step) - ring_flat(p[k][0], p[k][2] + ring_step));
            norm3(n);
            if (mat == GC_M_ROCK) {
                rock_albedo(p[k][1], p[k][0], p[k][2], alb);
                u = (cls ? p[k][2] : p[k][0]) / ROCK_P, vv = -p[k][1] / ROCK_P;
            } else {
                if (kd[q[k]] == GK_BED || kd[q[k]] == GK_BANK || kd[q[k]] == GK_FLOOD)
                    v3(alb, 0.52f, 0.60f, 0.40f);
                else if (kd[q[k]] == GK_SCREE || kd[q[k]] == GK_ROCK || kd[q[k]] == GK_BENCH)
                    v3(alb, 0.96f, 0.64f, 0.46f);
                else
                    v3(alb, 1.0f, 0.78f, 0.56f);
                u = p[k][0] / (GROUND_P * 4), vv = p[k][2] / (GROUND_P * 4);
            }
            for (m = 0; m < 3; m++)
                col[m] = alb[m] * rlight[(size_t)q[k] * 3 + m];
            gc_fit(col);
            v[k] = cv(b, p[k], n, col, u, vv);
            b->v[v[k]].lit = 1;
        }
        {
            float e1[3], e2[3], n2[3];
            int m;
            for (m = 0; m < 3; m++)
                e1[m] = p[1][m] - p[0][m], e2[m] = p[2][m] - p[0][m];
            cross3(n2, e1, e2);
            if (n2[1] < 0)
                m = v[1], v[1] = v[2], v[2] = m;
        }
        ctri(b, v[0], v[1], v[2]);
    }
    mesas_mesh(0);
    free(err);
    err = NULL;
    free(s_);
    free(d_);
    free(kd);
    free(c);
}

/* ---- The river's surface ------------------------------------------------------------------------------------- */
/* The river: five columns across near (the shallows by the banks lighter, a dark channel in the middle), three far;
 * riffles where it bends and white water in patches where it runs fast (the shallows' colours towards white) */
void river_ribbon(void)
{
    static const float across[5] = { -1.0f, -0.55f, 0.0f, 0.55f, 1.0f };
    static const float SHALLOW[3] = { 0.50f, 0.62f, 0.48f }, MID[3] = { 0.30f, 0.54f, 0.50f }, DEEP[3] = { 0.15f, 0.38f, 0.42f };
    static const float FOAM[3] = { 0.92f, 0.96f, 0.95f };
    int lod;
    for (lod = GC_LOD_NEAR; lod <= GC_LOD_FAR; lod++) {
        float s, step = lod == GC_LOD_NEAR ? 8.0f : 24.0f;
        int nc = lod == GC_LOD_NEAR ? 5 : 3;
        for (s = -48; s < 3200; s += step) {
            float x[2], z[2], dx[2], dz[2], w[2], foam[2], up[3] = { 0, 1, 0 };
            int cell, e, c, v0;
            cbatch *bt;
            for (e = 0; e < 2; e++) {
                float xa, za, dxa, dza, turn;
                gc_river_at(s + e * step, &x[e], &z[e], &dx[e], &dz[e]);
                gc_river_at(s + e * step + 20, &xa, &za, &dxa, &dza);
                turn = fabsf(dx[e] * dza - dz[e] * dxa);
                w[e] = 6.5f + 1.5f * n2(x[e], z[e], 70, 71u) + 2.6f;
                /* riffles at the bends, white water in patches (fbm along it) */
                foam[e] = clampf((turn - 0.05f) * 4.0f, 0, 0.55f) + clampf((fbm(s + e * step, 0.5f, 2, 2201u) - 0.62f) * 5.0f, 0, 0.6f) *
                                                                       (fbm((s + e * step) / 9.0f, 3.3f, 2, 2202u) > 0.5f ? 1 : 0.3f);
            }
            if (!in_core(0.5f * (x[0] + x[1]), 0.5f * (z[0] + z[1]), 2))
                continue;
            cell = canyon_cell(0.5f * (x[0] + x[1]), 0.5f * (z[0] + z[1]));
            bt = cb_get_part(cell, GC_M_WATER, lod, GC_BF_SOUTH | GC_BF_NORTH);
            v0 = bt->nv;
            for (e = 0; e < 2; e++)
                for (c = 0; c < nc; c++) {
                    float a = nc == 5 ? across[c] : (c - 1.0f), p[3], alb[3], depth = 1 - fabsf(a);
                    int m;
                    v3(p, x[e] + dz[e] * a * w[e], GC_WATER_Y, z[e] - dx[e] * a * w[e]);
                    for (m = 0; m < 3; m++) {
                        alb[m] = fabsf(a) > 0.8f ? SHALLOW[m] : depth > 0.9f ? DEEP[m] : MID[m];
                        if (fabsf(a) > 0.3f && fabsf(a) < 0.8f)        /* (the riffles break over the shallower water) */
                            alb[m] = lerpf(alb[m], FOAM[m], foam[e]);
                        else if (fabsf(a) <= 0.3f)
                            alb[m] = lerpf(alb[m], FOAM[m], foam[e] * 0.4f);
                    }
                    cv(bt, p, up, alb, 0.5f + 0.5f * a, (s + e * step) / 20.0f);
                }
            for (c = 0; c + 1 < nc; c++) {
                int a0 = v0 + c, b0 = v0 + c + 1, a1 = v0 + nc + c, b1 = v0 + nc + c + 1;
                float e1[3], e2[3], nn[3];
                int m;
                for (m = 0; m < 3; m++)
                    e1[m] = bt->v[b0].p[m] - bt->v[a0].p[m], e2[m] = bt->v[a1].p[m] - bt->v[a0].p[m];
                cross3(nn, e1, e2);
                if (nn[1] >= 0) {
                    ctri(bt, a0, b0, b1);
                    ctri(bt, a0, b1, a1);
                } else {
                    ctri(bt, a0, b1, b0);
                    ctri(bt, a0, a1, b1);
                }
            }
        }
    }
}

/* Sandbars: low domes of sand on the water at the insides of the river's bends, a dark wet rim at the waterline,
 * lit where they lie */
void sandbars(void)
{
    float s;
    int k = 0;
    for (s = 900; s < 2400; s += 70.0f, k++) {
        float x, z, dx, dz, xa, za, dxa, dza, turn, len = 20.0f + 8.0f * hashf(2101u, (uint32_t)k), wid = 4.2f + 2.0f * hashf(2102u, (uint32_t)k);
        float cx, cz, side, lt[3];
        int lod, j;
        gc_river_at(s, &x, &z, &dx, &dz);
        gc_river_at(s + 30, &xa, &za, &dxa, &dza);
        turn = dx * dza - dz * dxa;     /* > 0: bending right (south): its inside is to the right */
        if (fabsf(turn) < 0.08f || !in_core(x, z, 40))
            continue;
        side = turn > 0 ? -1.0f : 1.0f; /* (left positive) */
        cx = x + dz * side * 5.0f, cz = z - dx * side * 5.0f;
        light_bilinear(cx, cz, lt);
        for (lod = GC_LOD_NEAR; lod <= GC_LOD_FAR; lod++) {
            static const float rings[3][3] = { { 1.0f, 0.02f, 0 }, { 0.82f, 0.22f, 1 }, { 0.45f, 0.48f, 1 } };  /* size, height, dry */
            cbatch *b = cb_get_part(canyon_cell(cx, cz), GC_M_GROUND, lod, GC_BF_SOUTH | GC_BF_NORTH);
            int n = lod == GC_LOD_NEAR ? 10 : 6, nr = lod == GC_LOD_NEAR ? 3 : 2, base = b->nv, r, mid;
            float up[3] = { 0, 1, 0 }, p[3];
            for (r = 0; r < nr; r++) {
                int rr = nr == 3 ? r : r * 2;
                for (j = 0; j < n; j++) {
                    float a = 2 * CG_PI * j / n, wob = 1 + 0.12f * sinf(3 * a + k), along = cosf(a) * len * 0.5f * rings[rr][0] * wob;
                    float acr = sinf(a) * wid * 0.5f * rings[rr][0] * wob, alb[3];
                    int m;
                    v3(p, cx + dx * along + dz * acr, GC_WATER_Y + rings[rr][1], cz + dz * along - dx * acr);
                    if (rings[rr][2] > 0)
                        v3(alb, 1.00f, 0.86f, 0.66f);
                    else
                        v3(alb, 0.62f, 0.52f, 0.42f);       /* (wet) */
                    for (m = 0; m < 3; m++)
                        alb[m] *= lt[m] * 0.95f;
                    gc_fit(alb);
                    { int vi_ = cv(b, p, up, alb, p[0] / GROUND_P, p[2] / GROUND_P); b->v[vi_].lit = 1; }
                }
            }
            {
                float alb[3] = { 1.00f, 0.88f, 0.70f };
                int m;
                for (m = 0; m < 3; m++)
                    alb[m] *= lt[m] * 0.95f;
                gc_fit(alb);
                v3(p, cx, GC_WATER_Y + 0.62f, cz);
                mid = cv(b, p, up, alb, cx / GROUND_P, cz / GROUND_P);
                b->v[mid].lit = 1;
            }
            for (r = 0; r + 1 < nr; r++)
                for (j = 0; j < n; j++) {
                    int a0 = base + r * n + j, a1 = base + r * n + (j + 1) % n, b0 = a0 + n, b1 = a1 + n;
                    ctri(b, a0, a1, b1);
                    ctri(b, a0, b1, b0);
                }
            for (j = 0; j < n; j++)
                ctri(b, base + (nr - 1) * n + j, base + (nr - 1) * n + (j + 1) % n, mid);
            {   /* up-facing */
                int t;
                for (t = 0; t < b->ni; t += 3) {
                    cvert *v0_ = &b->v[b->ix[t]], *v1 = &b->v[b->ix[t + 1]], *v2 = &b->v[b->ix[t + 2]];
                    float e1[3], e2[3], nn[3];
                    int m;
                    if (b->ix[t] < base)
                        continue;
                    for (m = 0; m < 3; m++)
                        e1[m] = v1->p[m] - v0_->p[m], e2[m] = v2->p[m] - v0_->p[m];
                    cross3(nn, e1, e2);
                    if (nn[1] < 0) {
                        uint16_t tt = b->ix[t + 1];
                        b->ix[t + 1] = b->ix[t + 2];
                        b->ix[t + 2] = tt;
                    }
                }
            }
        }
    }
}

int core_cell(float x, float z)
{
    int cx = (int)floorf((x + GC_HALF) / GC_CHUNK), cz = (int)floorf((z + GC_HALF) / GC_CHUNK);
    cx = cx < 0 ? 0 : cx >= GC_CHUNKS ? GC_CHUNKS - 1 : cx;
    cz = cz < 0 ? 0 : cz >= GC_CHUNKS ? GC_CHUNKS - 1 : cz;
    return cz * GC_CHUNKS + cx;
}

float river_d_at(int q) { return rd[q]; }

/* whether a core chunk reaches into the canyon (the test's rim cull keeps it from inside) */
int chunk_canyon(int c)
{
    int csz = (G - 1) / GC_CHUNKS, i0 = (c % GC_CHUNKS) * csz, j0 = (c / GC_CHUNKS) * csz, i, j;
    for (j = j0; j <= j0 + csz; j++)
        for (i = i0; i <= i0 + csz; i++)
            if (fabsf(cd[IDX(i, j)]) < 150.0f)
                return 1;
    return 0;
}
