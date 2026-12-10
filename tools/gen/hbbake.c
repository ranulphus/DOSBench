/* hbbake.c - GHARB's light, baked on the host (hb.h): the lightmap pages, the vertex-lit batches' colours, the
 * bumped batches' sun vectors and the reflection's cube and sphere maps. Every surface takes the sky (what it sees
 * of it: ambient occlusion, the sea's and the ground's bounce below the horizon) and the sun where a soft shadow
 * ray finds it. A ray tracer over everything occ_* collected: objects in a grid of 5 m squares, each object's box
 * first, then its triangles; the nearest hit for the reflections. Deterministic: every sample from a hash of
 * where it is. */
#include "hb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern float *occ_tris;
extern uint32_t *occ_col;
extern int *occ_obj, nocc_tris, nocc_obj, *occ_obj_kind;

float (*bake_ground_h)(float x, float z);
void (*bake_ground_n)(float x, float z, float *n);
void (*bake_ground_tint)(int cell, float x, float z, float *f);

static const float SUN[3] = { HB_SUN_X, HB_SUN_Y, HB_SUN_Z };

/* ---- The tracer ------------------------------------------------------------------------------------------- */
#define GCELL 5.0f
#define GHALF 450.0f
#define GN ((int)(2 * GHALF / GCELL))
static int *obj_first, *obj_count, *grid_start, *grid_list, *stamp, ray_id;
static float *obj_lo, *obj_hi;
static float top_y;

static int gidx(float v) { int i = (int)floorf((v + GHALF) / GCELL); return i < 0 ? 0 : i >= GN ? GN - 1 : i; }

void bake_init(void)
{
    int o, t, i, j, total, *fill;
    obj_first = (int *)calloc((size_t)nocc_obj + 1, sizeof(int));
    obj_count = (int *)calloc((size_t)nocc_obj + 1, sizeof(int));
    obj_lo = (float *)malloc(((size_t)nocc_obj + 1) * 3 * sizeof(float));
    obj_hi = (float *)malloc(((size_t)nocc_obj + 1) * 3 * sizeof(float));
    stamp = (int *)calloc((size_t)nocc_obj + 1, sizeof(int));
    for (o = 0; o < nocc_obj; o++) {
        obj_first[o] = -1;
        v3(obj_lo + o * 3, 1e9f, 1e9f, 1e9f);
        v3(obj_hi + o * 3, -1e9f, -1e9f, -1e9f);
    }
    top_y = 0;
    for (t = 0; t < nocc_tris; t++) {
        o = occ_obj[t];
        if (obj_first[o] < 0)
            obj_first[o] = t;
        obj_count[o]++;
        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++) {
                float v = occ_tris[t * 9 + i * 3 + j];
                if (v < obj_lo[o * 3 + j]) obj_lo[o * 3 + j] = v;
                if (v > obj_hi[o * 3 + j]) obj_hi[o * 3 + j] = v;
                if (j == 1 && v > top_y) top_y = v;
            }
    }
    grid_start = (int *)calloc((size_t)GN * GN + 1, sizeof(int));
    for (o = 0; o < nocc_obj; o++)
        if (obj_count[o])
            for (j = gidx(obj_lo[o * 3 + 2]); j <= gidx(obj_hi[o * 3 + 2]); j++)
                for (i = gidx(obj_lo[o * 3]); i <= gidx(obj_hi[o * 3]); i++)
                    grid_start[j * GN + i + 1]++;
    for (i = 0; i < GN * GN; i++)
        grid_start[i + 1] += grid_start[i];
    total = grid_start[GN * GN];
    grid_list = (int *)malloc(((size_t)total + 1) * sizeof(int));
    fill = (int *)calloc((size_t)GN * GN, sizeof(int));
    for (o = 0; o < nocc_obj; o++)
        if (obj_count[o])
            for (j = gidx(obj_lo[o * 3 + 2]); j <= gidx(obj_hi[o * 3 + 2]); j++)
                for (i = gidx(obj_lo[o * 3]); i <= gidx(obj_hi[o * 3]); i++)
                    grid_list[grid_start[j * GN + i] + fill[j * GN + i]++] = o;
    free(fill);
    printf("harbgen: %d shadow casters, %d triangles, the highest %.1f m\n", nocc_obj, nocc_tris, top_y);
}

static int box_hit(const float *o, const float *inv, const float *lo, const float *hi, float maxd)
{
    float t0 = 0, t1 = maxd;
    int k;
    for (k = 0; k < 3; k++) {
        float a = (lo[k] - o[k]) * inv[k], b = (hi[k] - o[k]) * inv[k];
        if (a > b) { float s = a; a = b; b = s; }
        if (a > t0) t0 = a;
        if (b < t1) t1 = b;
        if (t0 > t1)
            return 0;
    }
    return 1;
}

/* the distance to the triangle along d, or -1 */
static float tri_hit(const float *o, const float *d, const float *tri, float maxd)
{
    float e1[3], e2[3], p[3], q[3], s[3], det, u, v, t;
    v3(e1, tri[3] - tri[0], tri[4] - tri[1], tri[5] - tri[2]);
    v3(e2, tri[6] - tri[0], tri[7] - tri[1], tri[8] - tri[2]);
    cross3(p, d, e2);
    det = dot3(e1, p);
    if (fabsf(det) < 1e-10f)
        return -1;
    v3(s, o[0] - tri[0], o[1] - tri[1], o[2] - tri[2]);
    u = dot3(s, p) / det;
    if (u < 0 || u > 1)
        return -1;
    cross3(q, s, e1);
    v = dot3(d, q) / det;
    if (v < 0 || u + v > 1)
        return -1;
    t = dot3(e2, q) / det;
    return t > 1e-3f && t < maxd ? t : -1;
}

static int solid_only;                  /* (trace: only OCC_SOLID objects block) */

/* Walk the grid: any hit (nearest 0) or the nearest (nearest 1, its triangle in *tri). The distance, or -1. */
static float trace(const float *o, const float *d, float maxd, int nearest, int *tri)
{
    float inv[3], tmax[2], tdelta[2], t = 0, best = -1;
    int k, ix, iz, step[2];
    if (d[1] > 1e-4f) {
        float up = (top_y + 0.1f - o[1]) / d[1];
        if (up < maxd)
            maxd = up;
        if (maxd <= 0)
            return -1;
    }
    for (k = 0; k < 3; k++)
        inv[k] = 1.0f / (fabsf(d[k]) > 1e-12f ? d[k] : (d[k] < 0 ? -1e-12f : 1e-12f));
    ray_id++;
    ix = gidx(o[0]);
    iz = gidx(o[2]);
    for (k = 0; k < 2; k++) {
        float dk = d[k * 2], ok = o[k * 2] + GHALF, cell = floorf(ok / GCELL);
        if (fabsf(dk) < 1e-9f) {
            step[k] = 0;
            tmax[k] = tdelta[k] = 1e30f;
        } else {
            step[k] = dk > 0 ? 1 : -1;
            tmax[k] = ((cell + (dk > 0 ? 1 : 0)) * GCELL - ok) / dk;
            tdelta[k] = GCELL / fabsf(dk);
        }
    }
    for (;;) {
        int c = iz * GN + ix, i;
        if (ix < 0 || iz < 0 || ix >= GN || iz >= GN)
            return best;
        for (i = grid_start[c]; i < grid_start[c + 1]; i++) {
            int ob = grid_list[i], tt;
            if (stamp[ob] == ray_id)
                continue;
            stamp[ob] = ray_id;
            if (solid_only && occ_obj_kind[ob] != OCC_SOLID)
                continue;
            if (!box_hit(o, inv, obj_lo + ob * 3, obj_hi + ob * 3, best > 0 ? best : maxd))
                continue;
            for (tt = obj_first[ob]; tt < obj_first[ob] + obj_count[ob]; tt++) {
                float h = tri_hit(o, d, occ_tris + tt * 9, best > 0 ? best : maxd);
                if (h > 0) {
                    if (!nearest)
                        return h;
                    best = h;
                    *tri = tt;
                }
            }
        }
        if (tmax[0] < tmax[1]) {
            t = tmax[0];
            tmax[0] += tdelta[0];
            ix += step[0];
        } else {
            t = tmax[1];
            tmax[1] += tdelta[1];
            iz += step[1];
        }
        if (t > maxd || (best > 0 && t > best))
            return best;
    }
}

void bake_probe(float x, float z)        /* (a debugging aid: what stops the light at a point on the ground) */
{
    float p[3], n[3], out[3], d[3];
    int tri = -1, i;
    p[0] = x, p[2] = z, p[1] = bake_ground_h(x, z);
    bake_ground_n(x, z, n);
    bake_point(p, n, 64, out);
    printf("probe %.1f %.1f %.1f: n %.2f %.2f %.2f light %.2f %.2f %.2f sun %.2f\n", p[0], p[1], p[2], n[0], n[1], n[2],
           out[0], out[1], out[2], sun_visible(p, n, 8));
    for (i = 0; i < 8; i++) {
        float t;
        v3(d, (i & 1) ? 0.3f : -0.3f, 1.0f, (i & 2) ? 0.3f : -0.3f);
        if (i >= 4)
            v3(d, HB_SUN_X, HB_SUN_Y, HB_SUN_Z);
        norm3(d);
        {
            float o[3] = { p[0] + n[0] * 0.05f, p[1] + n[1] * 0.05f, p[2] + n[2] * 0.05f };
            t = trace(o, d, 600.0f, 1, &tri);
        }
        if (t > 0) {
            const float *q = occ_tris + tri * 9;
            printf("  ray %d hits at %.1f: object %d kind %d tri (%.1f %.1f %.1f) (%.1f %.1f %.1f) (%.1f %.1f %.1f)\n", i,
                   t, occ_obj[tri], occ_obj_kind[occ_obj[tri]], q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8]);
        }
    }
}

int ray_blocked(const float *o, const float *d, float maxd)
{
    int tri;
    return trace(o, d, maxd, 0, &tri) > 0;
}

/* How much a ray is stopped: 1 by something solid, a share by trees' crowns alone (light through the leaves), 0. */
static float ray_stopped(const float *o, const float *d, float maxd)
{
    int tri;
    float r;
    if (trace(o, d, maxd, 0, &tri) <= 0)
        return 0;
    solid_only = 1;
    r = trace(o, d, maxd, 0, &tri) > 0 ? 1.0f : 0.55f;
    solid_only = 0;
    return r;
}

/* ---- Light at a point ------------------------------------------------------------------------------------- */
#define AO_RANGE 12.0f

static void basis(const float *n, float *t, float *b)
{
    float a[3];
    if (fabsf(n[1]) < 0.9f) v3(a, 0, 1, 0); else v3(a, 1, 0, 0);
    cross3(t, a, n);
    norm3(t);
    cross3(b, n, t);
}

/* how much of the sun a surface facing it at cosine c takes */
static float facing(float c)
{
    return c > 0 ? c : 0;
}

/* the sky's light from direction d: the ambient, brighter toward the sun and the zenith */
static void sky_from(const float *d, float *out)
{
    float s = clampf(dot3(d, SUN), 0, 1), z = clampf(d[1], 0, 1);
    out[0] = HB_AMB_R * (0.92f + 0.22f * s * s + 0.06f * z);
    out[1] = HB_AMB_G * (0.92f + 0.18f * s * s + 0.06f * z);
    out[2] = HB_AMB_B * (0.94f + 0.08f * s * s + 0.06f * z);
}

float sun_visible(const float *p, const float *n, int rays)
{
    float st[3], sb[3], o[3], v = 0;
    int i, k;
    uint32_t seed = hash32((uint32_t)(int)floorf(p[0] * 61.0f) * 73856093u ^ (uint32_t)(int)floorf(p[1] * 67.0f) *
                           19349663u ^ (uint32_t)(int)floorf(p[2] * 71.0f) * 83492791u);
    if (dot3(n, SUN) <= 0)
        return 0;
    basis(SUN, st, sb);
    for (k = 0; k < 3; k++)
        o[k] = p[k] + n[k] * 0.05f;
    for (i = 0; i < rays; i++) {
        float a = 2 * HB_PI * (i + hashf(seed, (uint32_t)i + 101)) / rays, rr = 0.012f * sqrtf((i + 0.5f) / rays), d[3];
        for (k = 0; k < 3; k++)
            d[k] = SUN[k] + st[k] * rr * cosf(a) + sb[k] * rr * sinf(a);
        norm3(d);
        v += (1.0f - ray_stopped(o, d, 600.0f)) / rays;
    }
    return v;
}

void bake_point(const float *p, const float *n, int samples, float *out)
{
    static const float sea[3] = { 0.20f, 0.30f, 0.34f }, ground[3] = { 0.44f, 0.42f, 0.38f },
                       blocked[3] = { 0.30f, 0.31f, 0.33f };
    float t[3], b[3], o[3], ind[3] = { 0, 0, 0 }, rot, f;
    int i, k;
    uint32_t seed = hash32((uint32_t)(int)floorf(p[0] * 97.0f) * 73856093u ^ (uint32_t)(int)floorf(p[1] * 89.0f) *
                           19349663u ^ (uint32_t)(int)floorf(p[2] * 83.0f) * 83492791u);
    basis(n, t, b);
    for (k = 0; k < 3; k++)
        o[k] = p[k] + n[k] * 0.05f;
    rot = hashf(seed, 1);
    for (i = 0; i < samples; i++) {
        float u1 = (i + hashf(seed, (uint32_t)i + 7)) / samples, u2 = fmodf(i * 0.618034f + rot, 1.0f);
        float r = sqrtf(u1), ph = 2 * HB_PI * u2, lx = r * cosf(ph), ly = r * sinf(ph), lz = sqrtf(1 - u1), d[3];
        const float *c;
        float sc[3];
        for (k = 0; k < 3; k++)
            d[k] = t[k] * lx + b[k] * ly + n[k] * lz;
        {
            float st = ray_stopped(o, d, AO_RANGE);
            if (d[1] < -0.02f)
                c = o[1] < 1.0f ? sea : ground;     /* (below the horizon: the sea, or the ground round the town) */
            else {
                sky_from(d, sc);
                c = sc;
            }
            for (k = 0; k < 3; k++)
                ind[k] += lerpf(c[k], blocked[k], st);
        }
    }
    for (k = 0; k < 3; k++)
        out[k] = ind[k] / samples;
    f = facing(dot3(n, SUN));
    if (f > 0) {
        float v = sun_visible(p, n, 6);
        out[0] += HB_SUN_R * f * v;
        out[1] += HB_SUN_G * f * v;
        out[2] += HB_SUN_B * f * v;
    }
}

/* ---- The pages -------------------------------------------------------------------------------------------- */
#define GUTTER 2
#define LM_SAMPLES 28

static void chart_point(const chart *c, int tx, int ty, float *p, float *n)
{
    float dt = c->ground ? (c->h - 2 * GUTTER) / c->lt : c->dens;
    float u = clampf((tx - c->x - GUTTER + 0.5f) / c->dens, 0, c->ls), v = clampf((ty - c->y - GUTTER + 0.5f) / dt, 0, c->lt);
    int k;
    for (k = 0; k < 3; k++)
        p[k] = c->o[k] + c->s[k] * u + c->t[k] * v;
    memcpy(n, c->n, 12);
    if (c->ground && bake_ground_h) {
        p[1] = bake_ground_h(p[0], p[2]) + 0.08f;
        if (bake_ground_n)
            bake_ground_n(p[0], p[2], n);
    }
}

void bake_pages(int ncells)
{
    int cell, ci, x, y, k, done = 0;
    for (cell = 0; cell < ncells; cell++) {
        int W = page_w[cell], H = page_h[cell];
        float *acc;
        gimage *im;
        if (!W)
            continue;
        acc = (float *)malloc((size_t)W * H * 3 * sizeof(float));
        for (k = 0; k < W * H; k++)
            v3(acc + k * 3, 0.8f, 0.8f, 0.85f);
        for (ci = 0; ci < ncharts; ci++) {
            chart *c = &charts[ci];
            float *tmp;
            if (c->cell != cell)
                continue;
            for (y = c->y; y < c->y + c->h; y++)
                for (x = c->x; x < c->x + c->w; x++) {
                    float p[3], n[3], out[3];
                    chart_point(c, x, y, p, n);
                    bake_point(p, n, LM_SAMPLES, out);
                    if (c->ground && bake_ground_tint) {
                        float f[3];
                        bake_ground_tint(cell, p[0], p[2], f);
                        out[0] *= f[0], out[1] *= f[1], out[2] *= f[2];
                    }
                    if (!c->ground && fabsf(c->n[1]) < 0.5f && p[1] < 1.2f) {
                        /* a wall at the water: wet and weedy up to the tide's line, a darker band at it */
                        float f = smooth01((1.1f - p[1]) / 0.45f), line = smooth01(1.0f - fabsf(p[1] - 0.75f) / 0.12f);
                        out[0] *= lerpf(1.0f, 0.58f, f) * (1.0f - 0.12f * line);
                        out[1] *= lerpf(1.0f, 0.66f, f) * (1.0f - 0.12f * line);
                        out[2] *= lerpf(1.0f, 0.57f, f) * (1.0f - 0.12f * line);
                    }
                    memcpy(acc + ((size_t)y * W + x) * 3, out, 12);
                    done++;
                }
            /* a soft 1-2-1 blur inside the chart: the samples' grain gone */
            tmp = (float *)malloc((size_t)c->w * c->h * 3 * sizeof(float));
            for (k = 0; k < 2; k++) {
                for (y = 0; y < c->h; y++)
                    for (x = 0; x < c->w; x++) {
                        int x0 = x > 0 ? x - 1 : x, x1 = x + 1 < c->w ? x + 1 : x, y0 = y > 0 ? y - 1 : y,
                            y1 = y + 1 < c->h ? y + 1 : y, j;
                        for (j = 0; j < 3; j++) {
                            const float *a, *b, *m;
                            if (k == 0) {
                                a = acc + ((size_t)(c->y + y) * W + c->x + x0) * 3;
                                m = acc + ((size_t)(c->y + y) * W + c->x + x) * 3;
                                b = acc + ((size_t)(c->y + y) * W + c->x + x1) * 3;
                            } else {
                                a = acc + ((size_t)(c->y + y0) * W + c->x + x) * 3;
                                m = acc + ((size_t)(c->y + y) * W + c->x + x) * 3;
                                b = acc + ((size_t)(c->y + y1) * W + c->x + x) * 3;
                            }
                            tmp[((size_t)y * c->w + x) * 3 + j] = 0.25f * a[j] + 0.5f * m[j] + 0.25f * b[j];
                        }
                    }
                for (y = 0; y < c->h; y++)
                    memcpy(acc + ((size_t)(c->y + y) * W + c->x) * 3, tmp + (size_t)y * c->w * 3,
                           (size_t)c->w * 3 * sizeof(float));
            }
            free(tmp);
        }
        im = &images[nimages++];
        im->w = W;
        im->h = H;
        im->bpp = 3;
        im->flags = HB_IMG_CLAMP | HB_IMG_MIPMAP;
        im->fmt = HB_FMT_RGB;
        im->px = (uint8_t *)malloc((size_t)W * H * 3);
        for (k = 0; k < W * H * 3; k++)
            im->px[k] = (uint8_t)(clampf(acc[k], 0, 1) * 255.0f + 0.5f);
        free(acc);
        printf("harbgen: lightmap page %d (%dx%d) baked\n", cell, W, H);
        fflush(stdout);
    }
    printf("harbgen: %d lightmap texels baked\n", done);
}

/* how much of the hemisphere over n is closed within range of p (the close occlusion where members meet) */
static float near_occlusion(const float *p, const float *n, float range, int rays)
{
    float t[3], b[3], o[3], hit = 0;
    int i, k;
    uint32_t seed = hash32((uint32_t)(int)floorf(p[0] * 53.0f) * 73856093u ^ (uint32_t)(int)floorf(p[1] * 59.0f) *
                           19349663u ^ (uint32_t)(int)floorf(p[2] * 47.0f) * 83492791u);
    basis(n, t, b);
    for (k = 0; k < 3; k++)
        o[k] = p[k] + n[k] * 0.03f;
    for (i = 0; i < rays; i++) {
        float u1 = (i + hashf(seed, (uint32_t)i + 3)) / rays, u2 = fmodf(i * 0.618034f + hashf(seed, 99), 1.0f);
        float r = sqrtf(u1), ph = 2 * HB_PI * u2, d[3];
        for (k = 0; k < 3; k++)
            d[k] = t[k] * r * cosf(ph) + b[k] * r * sinf(ph) + n[k] * sqrtf(1 - u1);
        if (ray_blocked(o, d, range))
            hit += 1.0f;
    }
    return hit / rays;
}

int bake_crane_cells[2] = { -1, -1 };   /* (harbgen's: the cranes' cells, first and last) */

void bake_vertices(void)
{
    int bi, i;
    for (bi = 0; bi < nbatches; bi++) {
        gbatch *b = &batches[bi];
        int crane = b->cell >= bake_crane_cells[0] && b->cell <= bake_crane_cells[1];
        if ((b->mat != HB_M_PROPS && b->mat != HB_M_FAR) || b->cell >= MODEL0)
            continue;
        for (i = 0; i < b->nv; i++) {
            gvert *v = &b->v[i];
            float out[3], p[3];
            int k;
            uint32_t c = 0;
            if (v->alpha == 254) {      /* glowing: as painted */
                v->alpha = 255;
                continue;
            }
            for (k = 0; k < 3; k++)
                p[k] = v->p[k] + v->n[k] * 0.05f;
            bake_point(p, v->n, b->mat == HB_M_FAR ? 10 : 24, out);
            if (crane) {                /* the steel: each face its own light, darker where the members meet */
                float ao = near_occlusion(v->p, v->n, 3.0f, 16);
                for (k = 0; k < 3; k++)
                    out[k] *= 1.0f - 0.45f * ao;
            }
            for (k = 0; k < 3; k++) {
                float ch = ((v->rgb >> (16 - 8 * k)) & 255) * clampf(out[k], 0, 1.15f);
                c |= (uint32_t)(ch > 255 ? 255 : ch) << (16 - 8 * k);
            }
            v->rgb = c;
        }
    }
}

/* The bumped batches' colours: the sun's way in each vertex's tangent space, its part across the surface scaled
 * by how much of the sun the vertex sees (none in shadow: the lightmap's flat light) and a little of the sky's from
 * above, the part out of the surface a half (a flat texel's dot product, doubled by the test's combiner to 1). */
void bake_bump_vectors(void)
{
    static const float up[3] = { 0, 1, 0 };
    int bi, i, k;
    for (bi = 0; bi < nbatches; bi++) {
        gbatch *b = &batches[bi];
        if (b->mat > HB_M_BUMP_LAST || b->cell >= MODEL0)
            continue;
        for (i = 0; i < b->nv; i++) {
            gvert *v = &b->v[i];
            float lt[2], ut[2], vis = sun_visible(v->p, v->n, 4), l, xy[2], c[3];
            lt[0] = dot3(SUN, v->tan), lt[1] = dot3(SUN, v->bit);
            ut[0] = dot3(up, v->tan), ut[1] = dot3(up, v->bit);
            l = sqrtf(lt[0] * lt[0] + lt[1] * lt[1]);
            if (l > 1e-4f) {
                float s = fminf(0.80f, l * 1.5f) / l * vis;
                xy[0] = lt[0] * s, xy[1] = lt[1] * s;
            } else
                xy[0] = xy[1] = 0;
            xy[0] += ut[0] * 0.16f, xy[1] += ut[1] * 0.16f;
            l = sqrtf(xy[0] * xy[0] + xy[1] * xy[1]);
            if (l > 0.85f)
                xy[0] *= 0.85f / l, xy[1] *= 0.85f / l;
            v3(c, xy[0], xy[1], 0.5f);
            v->rgb = 0;
            for (k = 0; k < 3; k++)
                v->rgb |= (uint32_t)clampf(128.0f + 127.0f * c[k] + 0.5f, 0, 255) << (16 - 8 * k);
            v->alpha = 255;
        }
    }
}

/* ---- The sky ------------------------------------------------------------------------------------------------ */
cloud clouds[16];
int nclouds;

/* the cloud sheet's alpha and colour at (u, v) of variant k */
static float cloud_tex(int k, float u, float v, float *rgb)
{
    const gimage *im = &images[HB_T_CLOUD];
    int x = (k & 1) * 256 + (int)clampf(u * 256, 0, 255), y = (k >> 1) * 128 + (int)clampf(v * 128, 0, 127);
    const uint8_t *p = im->px + ((size_t)y * im->w + x) * 4;
    rgb[0] = p[0] / 255.0f, rgb[1] = p[1] / 255.0f, rgb[2] = p[2] / 255.0f;
    return p[3] / 255.0f;
}

void sky_colour(const float *d, float *out, int with_clouds)
{
    static const float zen[3] = { 0.20f, 0.44f, 0.84f }, hor[3] = { 0.74f, 0.85f, 0.96f };
    float el = d[1], s = dot3(d, SUN), t, g;
    int k;
    t = el <= 0 ? 0 : powf(el, 0.55f);
    for (k = 0; k < 3; k++)
        out[k] = lerpf(hor[k], zen[k], t);
    g = s > 0 ? powf(s, 10.0f) : 0;
    out[0] += 0.22f * g, out[1] += 0.20f * g, out[2] += 0.12f * g;
    if (s > 0.9994f)                    /* the sun's disc (about 4 degrees across, for the reflections) */
        v3(out, 1.0f, 0.99f, 0.94f);
    if (with_clouds && el > 0)
        for (k = 0; k < nclouds; k++) {
            const cloud *c = &clouds[k];
            float az = atan2f(d[0], -d[2]), e = asinf(clampf(el, -1, 1)), da = az - c->az, u, v, rgb[3], a;
            while (da > HB_PI) da -= 2 * HB_PI;
            while (da < -HB_PI) da += 2 * HB_PI;
            u = da * cosf(e) / c->w + 0.5f;
            v = 0.5f - (e - c->el) / c->h;
            if (u < 0 || u > 1 || v < 0 || v > 1)
                continue;
            a = cloud_tex((int)(c->seed & 3), u, v, rgb);
            out[0] = lerpf(out[0], rgb[0], a);
            out[1] = lerpf(out[1], rgb[1], a);
            out[2] = lerpf(out[2], rgb[2], a);
        }
}

/* ---- Reflections -------------------------------------------------------------------------------------------- */
/* What the water and the paint reflect: the sky (its gradient, the clouds, the sun's glow but not its disc: the
 * sparkle draws the sun on the water) over a thin band of the skyline (the hills and the upper town, the land past
 * ENV_NEAR metres of the basin's middle, its rise a little squashed, hazed); below the horizon the sea's own deep
 * colour. Nothing near: a reflection baked at one point can't put the boats or the quays where the eye sees them
 * (the test darkens the water along them instead). */
#define ENV_NEAR 190.0f
#define ENV_SQUASH 1.35f                /* the band's rise: its directions traced this much steeper */
void env_colour(const float *eye, const float *d, float *out)
{
    static const float zen[3] = { 0.20f, 0.44f, 0.84f }, hor[3] = { 0.74f, 0.85f, 0.96f },
                       sea[3] = { 0.10f, 0.27f, 0.32f };
    float el = d[1], s = dot3(d, SUN), t, g;
    int k;
    if (el < 0) {                       /* below the horizon: the sea, the haze at the horizon */
        float q = clampf(-el * 6.0f, 0, 1);
        for (k = 0; k < 3; k++)
            out[k] = lerpf(hor[k] * 0.92f, sea[k], q);
        return;
    }
    t = powf(el, 0.55f);
    for (k = 0; k < 3; k++)
        out[k] = lerpf(hor[k], zen[k], t);
    g = s > 0 ? powf(s, 12.0f) : 0;
    out[0] += 0.18f * g, out[1] += 0.16f * g, out[2] += 0.10f * g;
    for (k = 0; k < nclouds; k++) {     /* the clouds, as sky_colour has them */
        const cloud *c = &clouds[k];
        float az = atan2f(d[0], -d[2]), e = asinf(clampf(el, -1, 1)), da = az - c->az, u, v, rgb[3], a;
        while (da > HB_PI) da -= 2 * HB_PI;
        while (da < -HB_PI) da += 2 * HB_PI;
        u = da * cosf(e) / c->w + 0.5f;
        v = 0.5f - (e - c->el) / c->h;
        if (u < 0 || u > 1 || v < 0 || v > 1)
            continue;
        a = cloud_tex((int)(c->seed & 3), u, v, rgb);
        out[0] = lerpf(out[0], rgb[0], a);
        out[1] = lerpf(out[1], rgb[1], a);
        out[2] = lerpf(out[2], rgb[2], a);
    }
    if (el < 0.30f) {                   /* the skyline: the far land, traced from the eye */
        float dd[3], hz = sqrtf(d[0] * d[0] + d[2] * d[2]), e2 = asinf(clampf(el, 0, 1)) * ENV_SQUASH, o[3];
        int tri = -1;
        float hit;
        v3(dd, d[0] / hz * cosf(e2), sinf(e2), d[2] / hz * cosf(e2));
        v3(o, eye[0] + dd[0] * ENV_NEAR, eye[1] + dd[1] * ENV_NEAR, eye[2] + dd[2] * ENV_NEAR);
        hit = trace(o, dd, 2600.0f, 1, &tri);
        if (hit > 0) {
            const float *q = occ_tris + tri * 9;
            float e1[3], e2v[3], n[3], p[3], al[3], f, light[3], h;
            uint32_t c = occ_col[tri];
            v3(e1, q[3] - q[0], q[4] - q[1], q[5] - q[2]);
            v3(e2v, q[6] - q[0], q[7] - q[1], q[8] - q[2]);
            cross3(n, e1, e2v);
            norm3(n);
            if (dot3(n, dd) > 0)
                v3(n, -n[0], -n[1], -n[2]);
            for (k = 0; k < 3; k++)
                p[k] = o[k] + dd[k] * hit;
            al[0] = ((c >> 16) & 255) / 255.0f, al[1] = ((c >> 8) & 255) / 255.0f, al[2] = (c & 255) / 255.0f;
            f = facing(dot3(n, SUN));
            if (f > 0 && ray_blocked(p, SUN, 600.0f))
                f = 0;
            light[0] = HB_AMB_R * (0.8f + 0.2f * n[1]) + HB_SUN_R * f;
            light[1] = HB_AMB_G * (0.8f + 0.2f * n[1]) + HB_SUN_G * f;
            light[2] = HB_AMB_B * (0.8f + 0.2f * n[1]) + HB_SUN_B * f;
            /* the haze of the distance, and a reflection's own loss: the land a little darker and bluer */
            h = clampf(0.18f + (hit + ENV_NEAR) / 2600.0f, 0, 0.75f);
            for (k = 0; k < 3; k++)
                out[k] = lerpf(clampf(al[k] * light[k] * 0.92f, 0, 1), hor[k] * 0.96f, h);
        }
    }
}

/* env_colour over a texel: 2 x 2 samples (crisp, not blurred), d(sx, sy) the direction at a point of it */
static void env_texel(const float *eye, void (*dir)(float sx, float sy, const void *ctx, float *d), const void *ctx,
                      float sx, float sy, float px, float *out)
{
    static const float j[4][2] = { { -0.25f, -0.25f }, { 0.25f, -0.25f }, { -0.25f, 0.25f }, { 0.25f, 0.25f } };
    int i, k;
    out[0] = out[1] = out[2] = 0;
    for (i = 0; i < 4; i++) {
        float d[3], c[3];
        dir(sx + j[i][0] * px, sy + j[i][1] * px, ctx, d);
        norm3(d);
        env_colour(eye, d, c);
        for (k = 0; k < 3; k++)
            out[k] += 0.25f * c[k];
    }
}

static void cube_dir(float sc, float tc, const void *ctx, float *d)
{
    switch (*(const int *)ctx) {        /* GL's faces: +x -x +y -y +z -z */
    case 0: v3(d, 1, -tc, -sc); break;
    case 1: v3(d, -1, -tc, sc); break;
    case 2: v3(d, sc, 1, tc); break;
    case 3: v3(d, sc, -1, -tc); break;
    case 4: v3(d, sc, -tc, 1); break;
    default: v3(d, -sc, -tc, -1); break;
    }
}

void bake_cube(uint8_t *faces, int n, const float *eye)
{
    int f, x, y, k;
    for (f = 0; f < 6; f++)
        for (y = 0; y < n; y++)
            for (x = 0; x < n; x++) {
                float out[3];
                env_texel(eye, cube_dir, &f, 2.0f * (x + 0.5f) / n - 1.0f, 2.0f * (y + 0.5f) / n - 1.0f, 2.0f / n, out);
                for (k = 0; k < 3; k++)
                    faces[(((size_t)f * n + y) * n + x) * 3 + k] = (uint8_t)(clampf(out[k], 0, 1) * 255.0f + 0.5f);
            }
    printf("harbgen: the cube map (%d x %d a face) baked\n", n, n);
    fflush(stdout);
}

/* The hemisphere map (the water's reflection without cube maps): the world's directions round the up axis as a
 * paraboloid's (s = x / (1 + y), t = z / (1 + y), over HB_HEMI_R: a little below the horizon inside the square),
 * the test computing each water vertex's coordinates from its reflected ray (gharb.h). */
static void hemi_dir(float s, float t, const void *ctx, float *d)
{
    float r2;
    (void)ctx;
    s *= HB_HEMI_R, t *= HB_HEMI_R;
    r2 = s * s + t * t;
    v3(d, 2 * s / (1 + r2), (1 - r2) / (1 + r2), 2 * t / (1 + r2));
}

void bake_hemi(gimage *im, int n, const float *eye)
{
    int x, y, k;
    im->w = im->h = n;
    im->bpp = 3;
    im->flags = HB_IMG_CLAMP | HB_IMG_MIPMAP;
    im->fmt = HB_FMT_RGB;
    im->px = (uint8_t *)malloc((size_t)n * n * 3);
    for (y = 0; y < n; y++)
        for (x = 0; x < n; x++) {
            float out[3];
            env_texel(eye, hemi_dir, NULL, 2.0f * (x + 0.5f) / n - 1.0f, 2.0f * (y + 0.5f) / n - 1.0f, 2.0f / n, out);
            for (k = 0; k < 3; k++)
                im->px[((size_t)y * n + x) * 3 + k] = (uint8_t)(clampf(out[k], 0, 1) * 255.0f + 0.5f);
        }
    printf("harbgen: the hemisphere map (%d x %d) baked\n", n, n);
    fflush(stdout);
}

/* GL_SPHERE_MAP's eye-space reflection at each texel, for a camera looking north over the basin and pitched 12
 * degrees down (the story's usual view): the boats' paint without cube maps (the Quadro2) */
void bake_sphere(gimage *im, int n, const float *eye)
{
    float pitch = 12.0f * HB_PI / 180.0f, fwd[3], up[3], right[3] = { 1, 0, 0 };
    int x, y, k;
    v3(fwd, 0, -sinf(pitch), -cosf(pitch));
    v3(up, 0, cosf(pitch), -sinf(pitch));
    im->w = im->h = n;
    im->bpp = 3;
    im->flags = HB_IMG_CLAMP;
    im->fmt = HB_FMT_RGB;
    im->px = (uint8_t *)malloc((size_t)n * n * 3);
    for (y = 0; y < n; y++)
        for (x = 0; x < n; x++) {
            float sx = 2.0f * (x + 0.5f) / n - 1, sy = 2.0f * (y + 0.5f) / n - 1, r2 = sx * sx + sy * sy, nz, re[3], d[3], out[3];
            if (r2 > 0.998f) {          /* outside the disc: its rim */
                float l = sqrtf(r2 / 0.998f);
                sx /= l, sy /= l, r2 = 0.998f;
            }
            nz = sqrtf(1 - r2);
            v3(re, 2 * nz * sx, 2 * nz * sy, 2 * nz * nz - 1);
            for (k = 0; k < 3; k++)
                d[k] = right[k] * re[0] + up[k] * re[1] - fwd[k] * re[2];
            norm3(d);
            env_colour(eye, d, out);
            /* toward the rim (grazing reflections, where a sphere map crowds the whole view behind into a thin
               ring and a triangle's coordinates jump across it) only the sky's haze at the horizon */
            {
                float q = smooth01((r2 - 0.62f) / 0.36f), hz[3], dh[3];
                v3(dh, d[0], fmaxf(d[1], 0.0f) * 0.3f, d[2]);
                norm3(dh);
                sky_colour(dh, hz, 0);
                for (k = 0; k < 3; k++)
                    out[k] = lerpf(out[k], hz[k], q);
            }
            for (k = 0; k < 3; k++)
                im->px[((size_t)y * n + x) * 3 + k] = (uint8_t)(clampf(out[k], 0, 1) * 255.0f + 0.5f);
        }
    printf("harbgen: the sphere map (%d x %d) baked\n", n, n);
}
