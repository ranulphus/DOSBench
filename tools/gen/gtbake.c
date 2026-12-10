/* gtbake.c - GTOWN's light, baked on the host (gt.h): the lightmap pages, the props' vertex colours, the sun on
 * the ground for the cars and the sun and sky at each tree and person. Every surface takes the sky (what it sees
 * of it: ambient occlusion, the ground's warm bounce below the horizon), the low sun where a soft shadow ray
 * finds it, and the lamps' and lit windows' warm pools; then gt_fit (at most 1, its hue kept). A wall's paint
 * goes in its light (its windows and doors keep their own colours); the farmland's colours go in its pages. A ray
 * tracer over everything occ_* collected: objects in a grid of 4 m squares, each object's box first, then its
 * triangles. Deterministic: every sample from a hash of where it is. */
#include "gt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern float *occ_tris;
extern int *occ_obj, nocc_tris, nocc_obj, *occ_obj_kind;

gt_light *lights;
int nlights;
static int capl;
float (*bake_ground_h)(float x, float z);

void light_add(const float *p, const float *n, float r, float g, float b, float radius)
{
    gt_light *l;
    if (nlights >= capl) {
        capl = capl ? capl * 2 : 256;
        lights = (gt_light *)realloc(lights, (size_t)capl * sizeof *lights);
    }
    l = &lights[nlights++];
    memcpy(l->p, p, 12);
    if (n)
        memcpy(l->n, n, 12);
    else
        v3(l->n, 0, 0, 0);
    v3(l->rgb, r, g, b);
    l->radius = radius;
}

/* ---- The tracer ------------------------------------------------------------------------------------------- */
#define GCELL 4.0f
#define GHALF 420.0f
#define GN ((int)(2 * GHALF / GCELL))
static int *obj_first, *obj_count, *grid_start, *grid_list, *stamp, ray_id;
static float *obj_lo, *obj_hi;
static float top_y;                     /* the highest point anything reaches */

static int gidx(float v) { int i = (int)floorf((v + GHALF) / GCELL); return i < 0 ? 0 : i >= GN ? GN - 1 : i; }

void bake_init(void)
{
    int o, t, i, j, total = 0, *fill;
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
    printf("towngen: %d shadow casters, %d triangles, the highest %.1f m\n", nocc_obj, nocc_tris, top_y);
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

static int tri_hit(const float *o, const float *d, const float *tri, float maxd)
{
    float e1[3], e2[3], p[3], q[3], s[3], det, u, v, t;
    v3(e1, tri[3] - tri[0], tri[4] - tri[1], tri[5] - tri[2]);
    v3(e2, tri[6] - tri[0], tri[7] - tri[1], tri[8] - tri[2]);
    cross3(p, d, e2);
    det = dot3(e1, p);
    if (fabsf(det) < 1e-10f)
        return 0;
    v3(s, o[0] - tri[0], o[1] - tri[1], o[2] - tri[2]);
    u = dot3(s, p) / det;
    if (u < 0 || u > 1)
        return 0;
    cross3(q, s, e1);
    v = dot3(d, q) / det;
    if (v < 0 || u + v > 1)
        return 0;
    t = dot3(e2, q) / det;
    return t > 1e-3f && t < maxd;
}

static int obj_blocks(int ob, const float *o, const float *d, const float *inv, float maxd)
{
    int t;
    if (!box_hit(o, inv, obj_lo + ob * 3, obj_hi + ob * 3, maxd))
        return 0;
    for (t = obj_first[ob]; t < obj_first[ob] + obj_count[ob]; t++)
        if (tri_hit(o, d, occ_tris + t * 9, maxd))
            return 1;
    return 0;
}

int ray_blocked(const float *o, const float *d, float maxd, int solid_only)
{
    float inv[3], tmax[2], tdelta[2], t = 0;
    int k, ix, iz, step[2];
    if (d[1] > 1e-4f) {                 /* nothing above the highest roof */
        float up = (top_y + 0.1f - o[1]) / d[1];
        if (up < maxd)
            maxd = up;
        if (maxd <= 0)
            return 0;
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
            return 0;
        for (i = grid_start[c]; i < grid_start[c + 1]; i++) {
            int ob = grid_list[i];
            if (stamp[ob] == ray_id)
                continue;
            stamp[ob] = ray_id;
            if (solid_only && occ_obj_kind[ob] != OCC_SOLID)
                continue;
            if (obj_blocks(ob, o, d, inv, maxd))
                return 1;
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
        if (t > maxd)
            return 0;
    }
}

/* ---- Light at a point ------------------------------------------------------------------------------------- */
#define AO_RANGE 7.0f
static const float SUN[3] = { GT_SUN_X, GT_SUN_Y, GT_SUN_Z };

static void basis(const float *n, float *t, float *b)
{
    float a[3];
    if (fabsf(n[1]) < 0.9f) v3(a, 0, 1, 0); else v3(a, 1, 0, 0);
    cross3(t, a, n);
    norm3(t);
    cross3(b, n, t);
}

/* the sky's light from direction d: the ambient, warmer and brighter low towards the sun, bluer overhead */
static void sky_from(const float *d, float *out)
{
    float s = clampf(d[0] * SUN[0] + d[2] * SUN[2], 0, 1), low = 1.0f - clampf(d[1], 0, 1);
    s *= low * low;
    out[0] = GT_AMB_R * (0.94f + 0.30f * s);
    out[1] = GT_AMB_G * (0.96f + 0.12f * s);
    out[2] = GT_AMB_B * (1.02f - 0.12f * s);
}

void bake_point(const float *p, const float *n, int samples, float *out, int ignore_lights)
{
    static const float bounce[3] = { 0.50f, 0.45f, 0.44f }, blocked[3] = { 0.30f, 0.28f, 0.34f };
    float t[3], b[3], o[3], ind[3] = { 0, 0, 0 }, rot, sunv = 0, f;
    int i, k, nsun = 8;
    uint32_t seed = hash32((uint32_t)(int)floorf(p[0] * 97.0f) * 73856093u ^ (uint32_t)(int)floorf(p[1] * 89.0f) *
                           19349663u ^ (uint32_t)(int)floorf(p[2] * 83.0f) * 83492791u);
    basis(n, t, b);
    for (k = 0; k < 3; k++)
        o[k] = p[k] + n[k] * 0.04f;
    rot = hashf(seed, 1);
    for (i = 0; i < samples; i++) {
        /* stratified, cosine-weighted about n */
        float u1 = (i + hashf(seed, (uint32_t)i + 7)) / samples, u2 = fmodf(i * 0.618034f + rot, 1.0f);
        float r = sqrtf(u1), ph = 2 * GT_PI * u2, lx = r * cosf(ph), ly = r * sinf(ph), lz = sqrtf(1 - u1), d[3], c[3];
        for (k = 0; k < 3; k++)
            d[k] = t[k] * lx + b[k] * ly + n[k] * lz;
        if (d[1] < -0.02f) {
            float tg = (o[1] - 0.06f) / -d[1];
            if (ray_blocked(o, d, fminf(tg, AO_RANGE), 0))
                memcpy(c, blocked, 12);
            else
                memcpy(c, bounce, 12);
        } else if (ray_blocked(o, d, AO_RANGE, 0))
            memcpy(c, blocked, 12);
        else
            sky_from(d, c);
        for (k = 0; k < 3; k++)
            ind[k] += c[k];
    }
    for (k = 0; k < 3; k++)
        out[k] = ind[k] / samples;
    /* the sun: a soft disc of nsun rays (2.5 degrees across: long shadows soften with distance) */
    f = gt_facing(dot3(n, SUN));
    if (f > 0) {
        float st[3], sb[3];
        basis(SUN, st, sb);
        for (i = 0; i < nsun; i++) {
            float a = 2 * GT_PI * (i + hashf(seed, (uint32_t)i + 101)) / nsun, rr = 0.022f * sqrtf((i + 0.5f) / nsun), d[3];
            for (k = 0; k < 3; k++)
                d[k] = SUN[k] + st[k] * rr * cosf(a) + sb[k] * rr * sinf(a);
            norm3(d);
            if (!ray_blocked(o, d, 400.0f, 0))
                sunv += 1.0f / nsun;
        }
        out[0] += GT_SUN_R * f * sunv;
        out[1] += GT_SUN_G * f * sunv;
        out[2] += GT_SUN_B * f * sunv;
    }
    if (!ignore_lights)
        for (i = 0; i < nlights; i++) {
            const gt_light *l = &lights[i];
            float d[3], dist, cr, ce = 1, att;
            v3(d, l->p[0] - p[0], l->p[1] - p[1], l->p[2] - p[2]);
            dist = sqrtf(dot3(d, d));
            if (dist >= l->radius || dist < 1e-3f)
                continue;
            for (k = 0; k < 3; k++)
                d[k] /= dist;
            cr = dot3(n, d);
            if (cr <= 0)
                continue;
            if (dot3(l->n, l->n) > 0) {
                ce = -dot3(l->n, d);    /* a window: it shines out of its face */
                if (ce <= 0)
                    continue;
                ce = 0.3f + 0.7f * ce;
            }
            att = 1.0f - dist / l->radius;
            /* a lamp's pool: a soft disc under it; a window's glow: close to it */
            att = dot3(l->n, l->n) == 0 ? att * att : att * att / (1.0f + 0.15f * dist * dist);
            if (dot3(l->n, l->n) == 0 && ray_blocked(o, d, dist - 0.3f, 1))
                continue;
            for (k = 0; k < 3; k++)
                out[k] += l->rgb[k] * cr * ce * att;
        }
}

/* ---- The pages ---------------------------------------------------------------------------------------------- */
#define GUTTER 2
#define LM_SAMPLES 40

static void chart_point(const chart *c, int tx, int ty, float *p)
{
    float dt = c->ground ? (c->h - 2 * GUTTER) / c->lt : c->dens;
    float u = clampf((tx - c->x - GUTTER + 0.5f) / c->dens, 0, c->ls), v = clampf((ty - c->y - GUTTER + 0.5f) / dt, 0, c->lt);
    int k;
    for (k = 0; k < 3; k++)
        p[k] = c->o[k] + c->s[k] * u + c->t[k] * v;
    if (c->ground && bake_ground_h)
        p[1] = bake_ground_h(p[0], p[2]);
}

/* the ground's normal at (x, z) (the farmland's hills) */
static void ground_normal(float x, float z, float *n)
{
    const float d = 3.0f;
    v3(n, bake_ground_h(x - d, z) - bake_ground_h(x + d, z), 2 * d, bake_ground_h(x, z - d) - bake_ground_h(x, z + d));
    norm3(n);
}

/* a texel's tint: the chart's, but none in a window or door (with its frame) */
static void texel_tint(const chart *c, float u, float v, float *t)
{
    int w;
    memcpy(t, c->tint, 12);
    for (w = c->win0; c->nwin && w < c->win0 + c->nwin; w++) {
        const gt_window *wi = &windows[w];
        if (u >= wi->u0 - 0.12f && u <= wi->u1 + 0.12f && v >= wi->v0 - 0.16f && v <= wi->v1 + 0.10f) {
            v3(t, 1, 1, 1);
            return;
        }
    }
}

static const float WINDOW_LIT[3] = { 1.0f, 0.84f, 0.56f };

void bake_pages(int ncells)
{
    int cell, ci, x, y, k, done = 0;
    for (cell = 0; cell < ncells; cell++) {
        int W = page_w[cell], H = page_h[cell], land = 0;
        float *acc, *mul;
        gimage *im;
        if (!W)
            continue;
        acc = (float *)malloc((size_t)W * H * 3 * sizeof(float));
        mul = (float *)malloc((size_t)W * H * 3 * sizeof(float));
        for (k = 0; k < W * H; k++) {
            v3(acc + k * 3, 0.7f, 0.7f, 0.8f);
            v3(mul + k * 3, 1, 1, 1);
        }
        for (ci = 0; ci < ncharts; ci++) {
            chart *c = &charts[ci];
            float *tmp;
            if (c->cell != cell)
                continue;
            land |= c->land;
            for (y = c->y; y < c->y + c->h; y++)
                for (x = c->x; x < c->x + c->w; x++) {
                    float p[3], out[3], n[3], u, v, *m = mul + ((size_t)y * W + x) * 3;
                    int w, water = 0;
                    chart_point(c, x, y, p);
                    memcpy(n, c->n, 12);
                    if (c->ground && bake_ground_h)
                        ground_normal(p[0], p[2], n);
                    bake_point(p, n, c->ground ? (c->land ? LM_SAMPLES / 2 : LM_SAMPLES) : LM_SAMPLES * 3 / 4, out, 0);
                    u = (x - c->x - GUTTER + 0.5f) / c->dens;
                    v = (y - c->y - GUTTER + 0.5f) / c->dens;
                    /* lit windows glow whatever falls on their wall */
                    for (w = c->win0; c->nwin && w < c->win0 + c->nwin; w++) {
                        const gt_window *wi = &windows[w];
                        if (wi->lit > 0 && u >= wi->u0 && u <= wi->u1 && v >= wi->v0 && v <= wi->v1)
                            memcpy(out, WINDOW_LIT, 12);
                    }
                    if (c->land) {
                        land_albedo(p[0], p[2], m, &water);
                        if (water) {            /* the water: the sky's light in it, a glint towards the sun */
                            float d[3] = { -SUN[0], SUN[1], -SUN[2] }, sky[3];
                            sky_from(d, sky);
                            v3(out, 1.0f * sky[0] + 0.14f, 1.0f * sky[1] + 0.10f, 1.0f * sky[2] + 0.04f);
                        }
                    } else if (!c->ground)
                        texel_tint(c, u, v, m);
                    memcpy(acc + ((size_t)y * W + x) * 3, out, 12);
                    done++;
                }
            /* a soft 1-2-1 blur of the light inside the chart: the samples' grain gone, the windows' edges a glow
             * (the paint and the land's colours after it, sharp) */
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
        im->flags = GT_IMG_CLAMP | (land ? GT_IMG_MIPMAP : 0);
        im->px = (uint8_t *)malloc((size_t)W * H * 3);
        for (k = 0; k < W * H; k++) {
            float o[3];
            gt_fit(acc + k * 3);
            for (y = 0; y < 3; y++)
                o[y] = acc[k * 3 + y] * mul[k * 3 + y];
            for (y = 0; y < 3; y++)
                im->px[k * 3 + y] = (uint8_t)(clampf(o[y], 0, 1) * 255.0f + 0.5f);
        }
        free(acc);
        free(mul);
        printf("towngen: lightmap page %d (%dx%d) baked\n", cell, W, H);
        fflush(stdout);
    }
    printf("towngen: %d lightmap texels baked\n", done);
}

void bake_vertices(void)
{
    int bi, i;
    for (bi = 0; bi < nbatches; bi++) {
        gbatch *b = &batches[bi];
        if (b->mat != GT_M_PROPS && b->mat != GT_M_FAR)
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
            bake_point(p, v->n, b->mat == GT_M_FAR ? 12 : 32, out, b->mat == GT_M_FAR);
            gt_fit(out);
            for (k = 0; k < 3; k++) {
                float ch = ((v->rgb >> (16 - 8 * k)) & 255) * out[k];
                c |= (uint32_t)(ch > 255 ? 255 : ch + 0.5f) << (16 - 8 * k);
            }
            v->rgb = c;
        }
    }
}

/* Each instance's sun (the share of eight rays from its crown that reach the sun) and sky (of 16 upward rays,
 * those that see it). */
void bake_insts(gt_inst *in, int n)
{
    int i, k, j;
    float st[3], sb[3];
    basis(SUN, st, sb);
    for (i = 0; i < n; i++) {
        float o[3], sun = 0, sky = 0, h = in[i].kind == GT_IN_PERSON ? 1.3f : in[i].kind == GT_IN_CONE ? 2.6f : 3.0f;
        float r = in[i].kind == GT_IN_PERSON ? 0.3f : 1.7f;
        uint32_t seed = hash32((uint32_t)i * 7919u + 17u);
        /* from the crown's edge facing the sun (its own crown is no shadow over itself) */
        v3(o, in[i].pos[0] + SUN[0] * r * in[i].size, in[i].pos[1] + h * in[i].size,
           in[i].pos[2] + SUN[2] * r * in[i].size);
        for (k = 0; k < 8; k++) {
            float a = 2 * GT_PI * (k + hashf(seed, (uint32_t)k)) / 8, rr = 0.03f, d[3];
            for (j = 0; j < 3; j++)
                d[j] = SUN[j] + rr * (st[j] * cosf(a) + sb[j] * sinf(a));
            norm3(d);
            if (!ray_blocked(o, d, 400.0f, 0))
                sun += 1.0f / 8;
        }
        v3(o, in[i].pos[0], in[i].pos[1] + (h + r * 0.6f) * in[i].size, in[i].pos[2]);
        for (k = 0; k < 16; k++) {
            float a = 2 * GT_PI * (k + hashf(seed, (uint32_t)k + 50)) / 16, el = 0.25f + 0.9f * hashf(seed, (uint32_t)k + 90);
            float d[3];
            v3(d, cosf(el) * cosf(a), sinf(el), cosf(el) * sinf(a));
            if (!ray_blocked(o, d, 30.0f, 0))
                sky += 1.0f / 16;
        }
        in[i].sun = (uint8_t)(sun * 255.0f + 0.5f);
        in[i].sky = (uint8_t)(clampf(0.80f + 0.20f * sky, 0, 1) * 255.0f + 0.5f);
    }
}

void bake_sunvis(uint8_t *outp)
{
    int x, z, i, k;
    float st[3], sb[3];
    basis(SUN, st, sb);
    for (z = 0; z < GT_SV_N; z++)
        for (x = 0; x < GT_SV_N; x++) {
            float o[3], v = 0;
            v3(o, -GT_SV_HALF + (x + 0.5f) * 2 * GT_SV_HALF / GT_SV_N, 0.7f,
               -GT_SV_HALF + (z + 0.5f) * 2 * GT_SV_HALF / GT_SV_N);
            for (i = 0; i < 4; i++) {
                float a = 2 * GT_PI * i / 4 + 0.4f, d[3];
                for (k = 0; k < 3; k++)
                    d[k] = SUN[k] + 0.02f * (st[k] * cosf(a) + sb[k] * sinf(a));
                norm3(d);
                v += ray_blocked(o, d, 400.0f, 0) ? 0 : 0.25f;
            }
            outp[z * GT_SV_N + x] = (uint8_t)(v * 255.0f + 0.5f);
        }
}
