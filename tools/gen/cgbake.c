/* cgbake.c - GCANY's light (cg.h): the midday sun's shadows by marching the heightfield and tracing the casters
 * (the arch, the hoodoos, the trestle's deck, the buildings), the sky each point sees (horizons for the ground,
 * rays for the props), the sunlit rock's warm bounce into what the sky can't reach; into the terrain's vertex
 * colours (from the grid), the props' (traced), the plants' and the ground grid the test reads. */
#include "cg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define G GC_GRID
float *grid_light;

/* ---- The casters ------------------------------------------------------------------------------------------ */
typedef struct occ_obj { float lo[3], hi[3]; int first, n; } occ_obj;
static float (*otri)[9];
static int notri, capotri;
static occ_obj objs[512];
static int nobjs;
int occ_on;

void occ_begin(void)
{
    if (nobjs >= 512)
        return;
    objs[nobjs].first = notri;
    objs[nobjs].n = 0;
    occ_on = 1;
}

void occ_tri(const float *a, const float *b, const float *c)
{
    if (notri == capotri) {
        capotri = capotri ? capotri * 2 : 4096;
        otri = (float (*)[9])realloc(otri, (size_t)capotri * sizeof *otri);
    }
    memcpy(otri[notri], a, 12);
    memcpy(otri[notri] + 3, b, 12);
    memcpy(otri[notri] + 6, c, 12);
    notri++;
}

void occ_end(void)
{
    occ_obj *o = &objs[nobjs];
    int k, j;
    occ_on = 0;
    o->n = notri - o->first;
    if (!o->n)
        return;
    v3(o->lo, 1e9f, 1e9f, 1e9f);
    v3(o->hi, -1e9f, -1e9f, -1e9f);
    for (k = o->first; k < notri; k++)
        for (j = 0; j < 9; j++) {
            if (otri[k][j] < o->lo[j % 3]) o->lo[j % 3] = otri[k][j];
            if (otri[k][j] > o->hi[j % 3]) o->hi[j % 3] = otri[k][j];
        }
    nobjs++;
}

void occluders_ready(void)
{
    printf("canyongen: %d casters, %d triangles\n", nobjs, notri);
}

/* the distance from p to the triangle a b c (its nearest point: a vertex, an edge or the face) */
float tri_dist(const float *p, const float *a, const float *b, const float *c)
{
    float ab[3], ac[3], ap[3], bp[3], cp[3], q[3], d1, d2, d3, d4, d5, d6, va, vb, vc, v, w, den;
    int k;
    for (k = 0; k < 3; k++)
        ab[k] = b[k] - a[k], ac[k] = c[k] - a[k], ap[k] = p[k] - a[k], bp[k] = p[k] - b[k], cp[k] = p[k] - c[k];
    d1 = dot3(ab, ap), d2 = dot3(ac, ap), d3 = dot3(ab, bp), d4 = dot3(ac, bp), d5 = dot3(ab, cp), d6 = dot3(ac, cp);
    vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
    if (d1 <= 0 && d2 <= 0)
        memcpy(q, a, 12);
    else if (d3 >= 0 && d4 <= d3)
        memcpy(q, b, 12);
    else if (d6 >= 0 && d5 <= d6)
        memcpy(q, c, 12);
    else if (vc <= 0 && d1 >= 0 && d3 <= 0)
        for (v = d1 / (d1 - d3), k = 0; k < 3; k++)
            q[k] = a[k] + ab[k] * v;
    else if (vb <= 0 && d2 >= 0 && d6 <= 0)
        for (w = d2 / (d2 - d6), k = 0; k < 3; k++)
            q[k] = a[k] + ac[k] * w;
    else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0)
        for (w = (d4 - d3) / ((d4 - d3) + (d5 - d6)), k = 0; k < 3; k++)
            q[k] = b[k] + (c[k] - b[k]) * w;
    else
        for (den = 1.0f / (va + vb + vc), v = vb * den, w = vc * den, k = 0; k < 3; k++)
            q[k] = a[k] + ab[k] * v + ac[k] * w;
    for (k = 0; k < 3; k++)
        q[k] -= p[k];
    return sqrtf(dot3(q, q));
}

/* the distance from p to the nearest caster (at most maxd) */
float casters_dist(const float *p, float maxd)
{
    float best = maxd;
    int k, j, m;
    for (k = 0; k < nobjs; k++) {
        float e = 0;
        for (m = 0; m < 3; m++) {
            float o = p[m] < objs[k].lo[m] ? objs[k].lo[m] - p[m] : p[m] > objs[k].hi[m] ? p[m] - objs[k].hi[m] : 0;
            e += o * o;
        }
        if (e >= best * best)
            continue;
        for (j = objs[k].first; j < objs[k].first + objs[k].n; j++) {
            float d = tri_dist(p, otri[j], otri[j] + 3, otri[j] + 6);
            if (d < best)
                best = d;
        }
    }
    return best;
}

static int ray_box(const float *o, const float *d, float maxd, const float *lo, const float *hi)
{
    float t0 = 0, t1 = maxd;
    int k;
    for (k = 0; k < 3; k++) {
        if (fabsf(d[k]) < 1e-9f) {
            if (o[k] < lo[k] || o[k] > hi[k])
                return 0;
        } else {
            float a = (lo[k] - o[k]) / d[k], b = (hi[k] - o[k]) / d[k];
            if (a > b) { float t = a; a = b; b = t; }
            if (a > t0) t0 = a;
            if (b < t1) t1 = b;
            if (t0 > t1)
                return 0;
        }
    }
    return 1;
}

static int ray_tri(const float *o, const float *d, const float *t, float maxd)
{
    float e1[3], e2[3], p[3], q[3], s[3], det, u, v, w;
    int k;
    for (k = 0; k < 3; k++)
        e1[k] = t[3 + k] - t[k], e2[k] = t[6 + k] - t[k], s[k] = o[k] - t[k];
    cross3(p, d, e2);
    det = dot3(e1, p);
    if (fabsf(det) < 1e-9f)
        return 0;
    u = dot3(s, p) / det;
    if (u < 0 || u > 1)
        return 0;
    cross3(q, s, e1);
    v = dot3(d, q) / det;
    if (v < 0 || u + v > 1)
        return 0;
    w = dot3(e2, q) / det;
    return w > 0.02f && w < maxd;
}

static int casters_block(const float *o, const float *d, float maxd)
{
    int k, j;
    for (k = 0; k < nobjs; k++) {
        if (!ray_box(o, d, maxd, objs[k].lo, objs[k].hi))
            continue;
        for (j = objs[k].first; j < objs[k].first + objs[k].n; j++)
            if (ray_tri(o, d, otri[j], maxd))
                return 1;
    }
    return 0;
}

/* the heightfield along a ray: blocked within maxd? */
static int land_blocks(const float *o, const float *d, float maxd)
{
    float t;
    for (t = 0.8f; t < maxd; t += t < 40 ? 1.2f : t < 200 ? 2.5f : 6.0f) {
        float y = o[1] + d[1] * t;
        if (y > 330)
            return 0;
        if (height_at(o[0] + d[0] * t, o[2] + d[2] * t) > y)
            return 1;
    }
    return 0;
}

static const float SUN[3] = { GC_SUN_X, GC_SUN_Y, GC_SUN_Z };

int sun_blocked(const float *p)
{
    return land_blocks(p, SUN, 900) || casters_block(p, SUN, 400);
}

/* the sky a prop's point sees: twelve rays about its normal, cosine-spread */
float sky_seen(const float *p, const float *n)
{
    float t[3], b[3], a[3] = { 0, 1, 0 }, seen = 0, tot = 0;
    int k;
    if (fabsf(n[1]) > 0.9f)
        v3(a, 1, 0, 0);
    cross3(t, n, a);
    norm3(t);
    cross3(b, n, t);
    for (k = 0; k < 12; k++) {
        float az = k * 2.39996f, r = sqrtf((k + 0.5f) / 12.0f), d[3], w;
        int j;
        for (j = 0; j < 3; j++)
            d[j] = n[j] * sqrtf(1 - r * r) + (t[j] * cosf(az) + b[j] * sinf(az)) * r;
        w = d[1] > -0.1f ? 1.0f : 0.3f;            /* (rays down see the ground: counted, weakly) */
        tot += w;
        if (d[1] > 0 && !land_blocks(p, d, 300) && !casters_block(p, d, 120))
            seen += w;
    }
    return seen / tot;
}

/* What lights a point: the sun (facing, shadow), the sky (what it sees of it), the warm bounce. */
static void light_from(const float *n, float sun, float sky, float *out)
{
    float f = clampf(n[0] * GC_SUN_X + n[1] * GC_SUN_Y + n[2] * GC_SUN_Z, 0, 1) * sun;
    float amb = sky * (0.62f + 0.38f * n[1]) + GC_FILL, bounce = (1 - sky) * 0.85f + (1 - fabsf(n[1])) * 0.25f;
    f = f > 0 ? 0.18f + 0.82f * f : 0;          /* (a sunlit face never falls off to nothing at a glance) */
    out[0] = GC_SUN_R * f * 1.04f + GC_AMB_R * amb + GC_BOUNCE_R * bounce;
    out[1] = GC_SUN_G * f * 1.04f + GC_AMB_G * amb + GC_BOUNCE_G * bounce;
    out[2] = GC_SUN_B * f * 1.04f + GC_AMB_B * amb + GC_BOUNCE_B * bounce;
}

void bake_point(const float *p, const float *n, float *out)
{
    float q[3], sun, sky;
    int k;
    for (k = 0; k < 3; k++)
        q[k] = p[k] + n[k] * 0.06f;
    sun = (n[0] * GC_SUN_X + n[1] * GC_SUN_Y + n[2] * GC_SUN_Z > 0 && !sun_blocked(q)) ? 1.0f : 0.0f;
    sky = sky_seen(q, n);
    light_from(n, sun, sky, out);
}

/* ---- The grid ---------------------------------------------------------------------------------------------- */
void bake_grid(float *light, float *sun_y)
{
    int i, j;
    float *vis = (float *)malloc((size_t)G * G * sizeof *vis), *sky = (float *)malloc((size_t)G * G * sizeof *sky);
    for (j = 0; j < G; j++)
        for (i = 0; i < G; i++) {
            size_t q = (size_t)j * G + i;
            float x = -GC_HALF + i * GC_STEP, z = -GC_HALF + j * GC_STEP, n[3], p[3], s = 0;
            int a;
            normal_at(x, z, n);
            v3(p, x + n[0] * 0.4f, hgt[q] + 0.4f + n[1] * 0.2f, z + n[2] * 0.4f);
            vis[q] = n[0] * GC_SUN_X + n[1] * GC_SUN_Y + n[2] * GC_SUN_Z > -0.05f && !sun_blocked(p) ? 1.0f : 0.0f;
            /* the sky: horizons in eight ways, out to 220 m */
            for (a = 0; a < 8; a++) {
                float ax = cosf(a * CG_PI / 4 + 0.39f), az = sinf(a * CG_PI / 4 + 0.39f), hmax = -2, dd;
                for (dd = 2.5f; dd < 220; dd *= 1.35f) {
                    float e = (height_at(x + ax * dd, z + az * dd) - hgt[q]) / dd;
                    if (e > hmax)
                        hmax = e;
                }
                s += 1.0f - clampf(hmax / sqrtf(1 + hmax * hmax), 0, 1);
            }
            sky[q] = s / 8;
        }
    /* soften the sun's edge a sample (the sun is no point: about half a degree, and the grid's 2 m) */
    for (j = 0; j < G; j++)
        for (i = 0; i < G; i++) {
            size_t q = (size_t)j * G + i;
            float n[3], s = vis[q] * 4, w = 4;
            if (i > 0) s += vis[q - 1], w += 1;
            if (i < G - 1) s += vis[q + 1], w += 1;
            if (j > 0) s += vis[q - G], w += 1;
            if (j < G - 1) s += vis[q + G], w += 1;
            normal_at(-GC_HALF + i * GC_STEP, -GC_HALF + j * GC_STEP, n);
            light_from(n, s / w, sky[q], &light[q * 3]);
        }
    /* the ground grid: where the sun is seen from, for the craft */
    for (j = 0; j < GC_GR_N; j++)
        for (i = 0; i < GC_GR_N; i++) {
            float x = -GC_HALF + i * GC_GR_STEP, z = -GC_HALF + j * GC_GR_STEP, best = -1e9f, t;
            float hl = sqrtf(GC_SUN_X * GC_SUN_X + GC_SUN_Z * GC_SUN_Z), ux = GC_SUN_X / hl, uz = GC_SUN_Z / hl;
            float rise = GC_SUN_Y / hl;
            for (t = 0; t < 400; t += 2.0f) {
                float v = height_at(x + ux * t, z + uz * t) - rise * t;
                if (v > best)
                    best = v;
            }
            sun_y[(size_t)j * GC_GR_N + i] = best;
        }
    free(vis);
    free(sky);
    grid_light = light;
}

/* ---- Every batch's colours ---------------------------------------------------------------------------------- */
void bake_vertices(void)
{
    int b, k, traced = 0;
    for (b = 0; b < nbatches; b++) {
        cbatch *bt = &batches[b];
        if (bt->cell >= MODEL0 || bt->mat == GC_M_SKY || bt->mat == GC_M_CLOUD)
            continue;
        for (k = 0; k < bt->nv; k++) {
            cvert *v = &bt->v[k];
            float l[3];
            int m;
            if (v->lit)
                continue;
            if (v->gi >= 0)
                memcpy(l, &grid_light[(size_t)v->gi * 3], sizeof l);
            else if (bt->mat == GC_M_WATER) {
                /* the water: the grid's light where it lies, less the bounce, plus a sky's sheen */
                int i = (int)((v->p[0] + GC_HALF) / GC_STEP + 0.5f), j = (int)((v->p[2] + GC_HALF) / GC_STEP + 0.5f);
                i = i < 0 ? 0 : i >= G ? G - 1 : i;
                j = j < 0 ? 0 : j >= G ? G - 1 : j;
                memcpy(l, &grid_light[((size_t)j * G + i) * 3], sizeof l);
                l[0] = l[0] * 0.85f + 0.06f, l[1] = l[1] * 0.85f + 0.10f, l[2] = l[2] * 0.85f + 0.16f;
            } else {
                bake_point(v->p, v->n, l);
                traced++;
            }
            for (m = 0; m < 3; m++)
                v->alb[m] *= l[m];
            gc_fit(v->alb);
            v->lit = 1;
        }
    }
    printf("canyongen: %d prop vertices traced\n", traced);
}
