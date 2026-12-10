/* hbmesh.c - harbgen's batches, shapes, shadow casters and lightmap charts (hb.h). */
#include "hb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gbatch *batches;
int nbatches;
chart *charts;
int ncharts;
int page_w[32], page_h[32];

static int capb, capc;

/* ---- Small maths ---------------------------------------------------------------------------------------- */
void cross3(float *r, const float *a, const float *b)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    r[0] = x;
    r[1] = y;
    r[2] = z;
}

float norm3(float *v)
{
    float l = sqrtf(dot3(v, v));
    if (l > 0) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
    return l;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float smooth01(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float hashf(uint32_t a, uint32_t b)
{
    return (float)(hash32(a * 0x9E3779B9u ^ hash32(b + 0x632BE5ABu)) & 0xFFFFFF) / 16777215.0f;
}

float vnoise(float x, float y, int cells, uint32_t seed)
{
    int i = (int)floorf(x), j = (int)floorf(y);
    float fx = x - i, fy = y - j, a, b, c, d;
    int i0 = ((i % cells) + cells) % cells, j0 = ((j % cells) + cells) % cells;
    int i1 = (i0 + 1) % cells, j1 = (j0 + 1) % cells;
    a = hashf(seed, (uint32_t)(j0 * 4099 + i0));
    b = hashf(seed, (uint32_t)(j0 * 4099 + i1));
    c = hashf(seed, (uint32_t)(j1 * 4099 + i0));
    d = hashf(seed, (uint32_t)(j1 * 4099 + i1));
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}

float fbm(float x, float y, int cells, uint32_t seed, int octaves)
{
    float v = 0, amp = 0.5f, tot = 0;
    int o;
    for (o = 0; o < octaves; o++) {
        v += amp * vnoise(x, y, cells, seed + (uint32_t)o * 131u);
        tot += amp;
        x *= 2;
        y *= 2;
        cells *= 2;
        amp *= 0.5f;
    }
    return v / tot;
}

uint32_t rng_u32(rng *r)
{
    r->s = r->s * 1664525u + 1013904223u;
    return hash32(r->s);
}
float rng_f(rng *r) { return (float)(rng_u32(r) & 0xFFFFFF) / 16777216.0f; }
float rng_range(rng *r, float lo, float hi) { return lo + (hi - lo) * rng_f(r); }
int rng_int(rng *r, int n) { return n > 0 ? (int)(rng_u32(r) % (uint32_t)n) : 0; }

uint32_t rgb_scale(uint32_t c, float k)
{
    int r = (int)(((c >> 16) & 255) * k + 0.5f), g = (int)(((c >> 8) & 255) * k + 0.5f), b = (int)((c & 255) * k + 0.5f);
    r = r > 255 ? 255 : r;
    g = g > 255 ? 255 : g;
    b = b > 255 ? 255 : b;
    return (uint32_t)(r << 16 | g << 8 | b);
}

uint32_t rgb_mix(uint32_t a, uint32_t b, float t)
{
    int k, out = 0;
    for (k = 0; k < 24; k += 8)
        out |= (int)(lerpf((float)((a >> k) & 255), (float)((b >> k) & 255), t) + 0.5f) << k;
    return (uint32_t)out;
}

/* ---- Shadow casters: what hbbake traces ------------------------------------------------------------------- */
int occ_on, occ_kind;
uint32_t occ_rgb;
float *occ_tris;                        /* 9 floats a triangle */
uint32_t *occ_col;                      /* each triangle's albedo */
int *occ_obj;                           /* each triangle's object */
int nocc_tris, nocc_obj;
int *occ_obj_kind;
static int capo, capok;

void occ_begin(int kind, uint32_t albedo)
{
    occ_on = 1;
    occ_kind = kind;
    occ_rgb = albedo;
    if (nocc_obj >= capok) {
        capok = capok ? capok * 2 : 256;
        occ_obj_kind = (int *)realloc(occ_obj_kind, (size_t)capok * sizeof *occ_obj_kind);
    }
    occ_obj_kind[nocc_obj] = kind;
}

void occ_end(void)
{
    if (occ_on)
        nocc_obj++;
    occ_on = 0;
}

void occ_add(const float *a, const float *b, const float *c, uint32_t albedo)
{
    if (!occ_on)
        return;
    if (nocc_tris >= capo) {
        capo = capo ? capo * 2 : 4096;
        occ_tris = (float *)realloc(occ_tris, (size_t)capo * 9 * sizeof *occ_tris);
        occ_obj = (int *)realloc(occ_obj, (size_t)capo * sizeof *occ_obj);
        occ_col = (uint32_t *)realloc(occ_col, (size_t)capo * sizeof *occ_col);
    }
    memcpy(occ_tris + nocc_tris * 9, a, 12);
    memcpy(occ_tris + nocc_tris * 9 + 3, b, 12);
    memcpy(occ_tris + nocc_tris * 9 + 6, c, 12);
    occ_col[nocc_tris] = occ_rgb ? occ_rgb : albedo;
    occ_obj[nocc_tris++] = nocc_obj;
}

/* ---- Batches ---------------------------------------------------------------------------------------------- */
gbatch *gb_get(int cell, int mat, int lod)
{
    int i;
    for (i = 0; i < nbatches; i++)
        if (batches[i].cell == cell && batches[i].mat == mat && batches[i].lod == lod)
            return &batches[i];
    if (nbatches >= capb) {
        capb = capb ? capb * 2 : 256;
        batches = (gbatch *)realloc(batches, (size_t)capb * sizeof *batches);
    }
    memset(&batches[nbatches], 0, sizeof batches[0]);
    batches[nbatches].cell = cell;
    batches[nbatches].mat = mat;
    batches[nbatches].lod = lod;
    return &batches[nbatches++];
}

int gv(gbatch *b, const float *p, const float *n, uint32_t rgb, float u, float v)
{
    gvert *x;
    if (b->nv >= b->capv) {
        b->capv = b->capv ? b->capv * 2 : 256;
        b->v = (gvert *)realloc(b->v, (size_t)b->capv * sizeof *b->v);
    }
    x = &b->v[b->nv];
    memset(x, 0, sizeof *x);
    memcpy(x->p, p, 12);
    memcpy(x->n, n, 12);
    x->rgb = rgb;
    x->alpha = 255;
    x->uv[0] = u;
    x->uv[1] = v;
    x->chart = -1;
    if (b->nv >= 65535) {
        fprintf(stderr, "harbgen: batch (cell %d, material %d) over 65535 vertices\n", b->cell, b->mat);
        exit(1);
    }
    return b->nv++;
}

void gtri(gbatch *b, int a, int c, int d)
{
    if (b->ni + 3 > b->capi) {
        b->capi = b->capi ? b->capi * 2 : 768;
        b->ix = (uint16_t *)realloc(b->ix, (size_t)b->capi * sizeof *b->ix);
    }
    b->ix[b->ni++] = (uint16_t)a;
    b->ix[b->ni++] = (uint16_t)c;
    b->ix[b->ni++] = (uint16_t)d;
    if (occ_on)
        occ_add(b->v[a].p, b->v[c].p, b->v[d].p, b->v[a].rgb);
}

/* The tangent frame of a triangle from its positions and uv: dP/du, dP/dv, made square to n. */
static void tangents(const float *p0, const float *p1, const float *p2, const float *t0, const float *t1,
                     const float *t2, const float *n, float *tan, float *bit)
{
    float e1[3], e2[3], du1 = t1[0] - t0[0], dv1 = t1[1] - t0[1], du2 = t2[0] - t0[0], dv2 = t2[1] - t0[1], r, d;
    int k;
    v3(e1, p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]);
    v3(e2, p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]);
    r = du1 * dv2 - du2 * dv1;
    if (fabsf(r) < 1e-12f) {
        float a[3];
        if (fabsf(n[1]) < 0.9f) v3(a, 0, 1, 0); else v3(a, 1, 0, 0);
        cross3(tan, a, n);
        norm3(tan);
        cross3(bit, n, tan);
        return;
    }
    r = 1.0f / r;
    for (k = 0; k < 3; k++) {
        tan[k] = (e1[k] * dv2 - e2[k] * dv1) * r;
        bit[k] = (e2[k] * du1 - e1[k] * du2) * r;
    }
    d = dot3(tan, n);
    for (k = 0; k < 3; k++)
        tan[k] -= n[k] * d;
    norm3(tan);
    d = dot3(bit, n);
    for (k = 0; k < 3; k++)
        bit[k] -= n[k] * d;
    norm3(bit);
}

void gquad(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float uv[4][2],
           uint32_t rgb, int chart)
{
    float e1[3], e2[3], n[3], tan[3], bit[3];
    const float *p[4];
    int k, base = b->nv;
    p[0] = p0, p[1] = p1, p[2] = p2, p[3] = p3;
    v3(e1, p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]);
    v3(e2, p3[0] - p0[0], p3[1] - p0[1], p3[2] - p0[2]);
    cross3(n, e1, e2);
    if (norm3(n) < 1e-9f) {
        v3(e1, p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]);
        v3(e2, p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2]);
        cross3(n, e1, e2);
        norm3(n);
    }
    tangents(p0, p1, p3, uv[0], uv[1], uv[3], n, tan, bit);
    for (k = 0; k < 4; k++) {
        int i = gv(b, p[k], n, rgb, uv[k][0], uv[k][1]);
        b->v[i].chart = chart;
        memcpy(b->v[i].tan, tan, 12);
        memcpy(b->v[i].bit, bit, 12);
    }
    gtri(b, base, base + 1, base + 2);
    gtri(b, base, base + 2, base + 3);
}

void gtri3(gbatch *b, const float *p0, const float *p1, const float *p2, const float uv[3][2], uint32_t rgb,
           int chart)
{
    float e1[3], e2[3], n[3], tan[3], bit[3];
    const float *p[3];
    int k, base = b->nv;
    p[0] = p0, p[1] = p1, p[2] = p2;
    v3(e1, p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]);
    v3(e2, p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]);
    cross3(n, e1, e2);
    norm3(n);
    tangents(p0, p1, p2, uv[0], uv[1], uv[2], n, tan, bit);
    for (k = 0; k < 3; k++) {
        int i = gv(b, p[k], n, rgb, uv[k][0], uv[k][1]);
        b->v[i].chart = chart;
        memcpy(b->v[i].tan, tan, 12);
        memcpy(b->v[i].bit, bit, 12);
    }
    gtri(b, base, base + 1, base + 2);
}

/* ---- Shapes ----------------------------------------------------------------------------------------------- */
void g_box(gbatch *b, const float *lo, const float *hi, int faces, uint32_t rgb, const float *uvr)
{
    float v[8][3];
    const float uv[4][2] = { { uvr[0], uvr[3] }, { uvr[2], uvr[3] }, { uvr[2], uvr[1] }, { uvr[0], uvr[1] } };
    int k;
    for (k = 0; k < 8; k++)
        v3(v[k], k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1], k & 4 ? hi[2] : lo[2]);
    if (faces & 1) gquad(b, v[0], v[4], v[6], v[2], uv, rgb, -1);        /* -x */
    if (faces & 2) gquad(b, v[5], v[1], v[3], v[7], uv, rgb, -1);        /* +x */
    if (faces & 4) gquad(b, v[0], v[1], v[5], v[4], uv, rgb, -1);        /* -y */
    if (faces & 8) gquad(b, v[6], v[7], v[3], v[2], uv, rgb, -1);        /* +y */
    if (faces & 16) gquad(b, v[1], v[0], v[2], v[3], uv, rgb, -1);       /* -z */
    if (faces & 32) gquad(b, v[4], v[5], v[7], v[6], uv, rgb, -1);       /* +z */
}

void g_obox(gbatch *b, const float *c, const float *ax, const float *ay, float hx, float hy, float hz, int faces,
            uint32_t rgb, const float *uvr)
{
    float az[3], v[8][3];
    const float uv[4][2] = { { uvr[0], uvr[3] }, { uvr[2], uvr[3] }, { uvr[2], uvr[1] }, { uvr[0], uvr[1] } };
    int k, j;
    cross3(az, ax, ay);
    for (k = 0; k < 8; k++)
        for (j = 0; j < 3; j++)
            v[k][j] = c[j] + ax[j] * (k & 1 ? hx : -hx) + ay[j] * (k & 2 ? hy : -hy) + az[j] * (k & 4 ? hz : -hz);
    if (faces & 1) gquad(b, v[0], v[4], v[6], v[2], uv, rgb, -1);
    if (faces & 2) gquad(b, v[5], v[1], v[3], v[7], uv, rgb, -1);
    if (faces & 4) gquad(b, v[0], v[1], v[5], v[4], uv, rgb, -1);
    if (faces & 8) gquad(b, v[6], v[7], v[3], v[2], uv, rgb, -1);
    if (faces & 16) gquad(b, v[1], v[0], v[2], v[3], uv, rgb, -1);
    if (faces & 32) gquad(b, v[4], v[5], v[7], v[6], uv, rgb, -1);
}

void g_member(gbatch *b, const float *a, const float *bb, float r, int n, uint32_t rgb, const float *uvr)
{
    float d[3], s[3], t[3], up[3], ring[2][4][3], nm[4][3];
    int i, k, base;
    v3(d, bb[0] - a[0], bb[1] - a[1], bb[2] - a[2]);
    if (norm3(d) < 1e-4f)
        return;
    if (fabsf(d[1]) < 0.95f) v3(up, 0, 1, 0); else v3(up, 1, 0, 0);
    cross3(s, d, up);
    norm3(s);
    cross3(t, s, d);
    n = n < 3 ? 3 : n > 4 ? 4 : n;
    for (i = 0; i < n; i++) {
        float ang = 2 * HB_PI * i / n + (n == 4 ? 0.0f : HB_PI / 2);    /* (four: a face up, one down, the sides) */
        for (k = 0; k < 3; k++) {
            nm[i][k] = s[k] * cosf(ang) + t[k] * sinf(ang);
            ring[0][i][k] = a[k] + nm[i][k] * r;
            ring[1][i][k] = bb[k] + nm[i][k] * r;
        }
    }
    for (i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float fn[3], u0 = lerpf(uvr[0], uvr[2], (float)i / n), u1 = lerpf(uvr[0], uvr[2], (float)(i + 1) / n);
        for (k = 0; k < 3; k++)
            fn[k] = nm[i][k] + nm[j][k];
        norm3(fn);
        base = b->nv;
        gv(b, ring[0][i], fn, rgb, u0, uvr[3]);
        gv(b, ring[0][j], fn, rgb, u1, uvr[3]);
        gv(b, ring[1][j], fn, rgb, u1, uvr[1]);
        gv(b, ring[1][i], fn, rgb, u0, uvr[1]);
        gtri(b, base, base + 2, base + 1);      /* (facing out: the ring turns from s to t, about -d) */
        gtri(b, base, base + 3, base + 2);
    }
}

void g_prism(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
             const float *uvr, int top)
{
    int i, base = b->nv;
    for (i = 0; i <= n; i++) {
        float a = twist + 2 * HB_PI * i / n, nm[3], p[3], u = lerpf(uvr[0], uvr[2], (float)i / n);
        v3(nm, cosf(a), 0, sinf(a));
        v3(p, c[0] + r * nm[0], y0, c[2] + r * nm[2]);
        gv(b, p, nm, rgb, u, uvr[3]);
        p[1] = y1;
        gv(b, p, nm, rgb, u, uvr[1]);
    }
    for (i = 0; i < n; i++) {
        int a = base + 2 * i;
        gtri(b, a, a + 1, a + 3);
        gtri(b, a, a + 3, a + 2);
    }
    if (top) {
        float up[3] = { 0, 1, 0 }, p[3];
        int f = b->nv;
        for (i = 0; i < n; i++) {
            float a = twist + 2 * HB_PI * i / n;
            v3(p, c[0] + r * cosf(a), y1, c[2] + r * sinf(a));
            gv(b, p, up, rgb, lerpf(uvr[0], uvr[2], 0.5f + 0.5f * cosf(a)), lerpf(uvr[1], uvr[3], 0.5f + 0.5f * sinf(a)));
        }
        for (i = 1; i + 1 < n; i++)
            gtri(b, f, f + i + 1, f + i);
    }
}

void g_cone(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
            const float *uvr, int bottom)
{
    int i, base;
    float slope = r / (y1 - y0);
    for (i = 0; i < n; i++) {
        float a0 = twist + 2 * HB_PI * i / n, a1 = twist + 2 * HB_PI * (i + 1) / n, am = 0.5f * (a0 + a1);
        float p0[3], p1[3], apex[3], n0[3], n1[3], nm[3];
        v3(p0, c[0] + r * cosf(a0), y0, c[2] + r * sinf(a0));
        v3(p1, c[0] + r * cosf(a1), y0, c[2] + r * sinf(a1));
        v3(apex, c[0], y1, c[2]);
        v3(n0, cosf(a0), slope, sinf(a0));
        v3(n1, cosf(a1), slope, sinf(a1));
        v3(nm, cosf(am), slope, sinf(am));
        norm3(n0);
        norm3(n1);
        norm3(nm);
        base = b->nv;
        gv(b, p0, n0, rgb, lerpf(uvr[0], uvr[2], (float)i / n), uvr[3]);
        gv(b, apex, nm, rgb, lerpf(uvr[0], uvr[2], (i + 0.5f) / n), uvr[1]);
        gv(b, p1, n1, rgb, lerpf(uvr[0], uvr[2], (float)(i + 1) / n), uvr[3]);
        gtri(b, base, base + 1, base + 2);
    }
    if (bottom) {
        float dn[3] = { 0, -1, 0 }, p[3];
        int f = b->nv;
        for (i = 0; i < n; i++) {
            float a = twist + 2 * HB_PI * i / n;
            v3(p, c[0] + r * cosf(a), y0, c[2] + r * sinf(a));
            gv(b, p, dn, rgb_scale(rgb, 0.8f), lerpf(uvr[0], uvr[2], 0.5f + 0.5f * cosf(a)),
               lerpf(uvr[1], uvr[3], 0.5f + 0.5f * sinf(a)));
        }
        for (i = 1; i + 1 < n; i++)
            gtri(b, f, f + i, f + i + 1);
    }
}

void g_blob(gbatch *b, const float *c, const float *r, int n, int rows, uint32_t rgb, const float *uvr,
            uint32_t seed, float lumpy)
{
    int t, i, vid[9][17];
    n = n > 16 ? 16 : n;
    rows = rows > 8 ? 8 : rows;
    for (t = 0; t <= rows; t++) {
        float phi = -HB_PI / 2 + HB_PI * t / rows;
        for (i = 0; i < n; i++) {
            float a = 2 * HB_PI * (i + 0.5f * (t & 1)) / n, s[3], p[3], nm[3], k;
            if ((t == 0 || t == rows) && i > 0) {
                vid[t][i] = vid[t][0];
                continue;
            }
            v3(s, cosf(phi) * cosf(a), sinf(phi), cosf(phi) * sinf(a));
            k = 1.0f + lumpy * (hashf(seed, (uint32_t)(t * 31 + i)) - 0.5f) * (t > 0 && t < rows);
            v3(p, c[0] + r[0] * s[0] * k, c[1] + r[1] * s[1] * k, c[2] + r[2] * s[2] * k);
            v3(nm, s[0] / r[0], s[1] / r[1], s[2] / r[2]);
            norm3(nm);
            vid[t][i] = gv(b, p, nm, rgb, lerpf(uvr[0], uvr[2], 0.5f + 0.46f * cosf(phi) * cosf(a + 0.6f * sinf(a))),
                           lerpf(uvr[1], uvr[3], 0.5f - 0.46f * sinf(phi)));
        }
    }
    for (t = 0; t < rows; t++)
        for (i = 0; i < n; i++) {
            int j = (i + 1) % n, a = vid[t][i], bb = vid[t + 1][i], cc = vid[t + 1][j], d = vid[t][j];
            if (t == 0)
                gtri(b, a, bb, cc);
            else if (t == rows - 1)
                gtri(b, a, bb, d);
            else {
                gtri(b, a, bb, cc);
                gtri(b, a, cc, d);
            }
        }
}

/* ---- Hulls ------------------------------------------------------------------------------------------------ */
#define HS_MAX 24
#define HK_MAX 16

/* the hull's shape at xn (-1 stern .. 1 bow): half-breadth at the sheer, the keel's and the sheer's heights */
static void hull_station(const hull_spec *h, float xn, float *hb, float *yk, float *ys)
{
    float f;
    if (xn >= 0) {
        float q = powf(xn, 1.6f + 0.6f * h->entry);
        f = sqrtf(clampf(1.0f - q, 0, 1));
    } else {
        float q = powf(-xn, 5.0f);
        f = h->transom + (1.0f - h->transom) * sqrtf(clampf(1.0f - q, 0, 1));
    }
    *hb = 0.5f * h->beam * f;
    *yk = 0;
    if (xn > 0.55f) {                   /* the forefoot sweeps up into the stem */
        float q = (xn - 0.55f) / 0.45f;
        *yk = (h->depth * 0.80f) * q * q;
    }
    if (xn < -0.78f) {                  /* the stern lifts a little to the transom */
        float q = (-xn - 0.78f) / 0.22f;
        *yk = h->draft * 0.55f * q * q;
    }
    *ys = h->depth + h->sheer_bow * (xn > 0 ? xn * xn : 0) + h->sheer_stern * (xn < 0 ? xn * xn : 0);
}

static float flare_at(const hull_spec *h, float xn)
{
    return h->flare + h->bow_flare * smooth01((xn - 0.2f) / 0.7f);
}

/* a point of the section at xn, s up it (0 the keel, 1 the sheer): its height and half-breadth */
static void hull_point(const hull_spec *h, float xn, float s, float *y, float *z)
{
    float hb, yk, ys, n = 2.6f - h->deadrise, ang = 0.5f * HB_PI * s;
    hull_station(h, xn, &hb, &yk, &ys);
    if (xn >= 0.999f)
        hb = 0;
    *z = hb * powf(sinf(ang), 2.0f / n);
    *y = yk + (ys - yk) * (1.0f - powf(fmaxf(cosf(ang), 0.0f), 2.0f / (n * 0.8f)));    /* (cos 90 is -4e-8 in float) */
    if (*y > h->draft)
        *z *= 1.0f + flare_at(h, xn) * (*y - h->draft) / (ys - h->draft + 1e-3f);
}

float hull_z(const hull_spec *h, float xn, float y)
{
    float lo = 0, hi = 1, yy, z = 0;
    int k;
    for (k = 0; k < 30; k++) {
        float m = 0.5f * (lo + hi);
        hull_point(h, xn, m, &yy, &z);
        if (yy < y)
            lo = m;
        else
            hi = m;
    }
    hull_point(h, xn, 0.5f * (lo + hi), &yy, &z);
    return z;
}

float hull_deck(const hull_spec *h, float xn)
{
    float hb, yk, ys;
    hull_station(h, xn, &hb, &yk, &ys);
    return ys - h->bulwark;
}

void g_hull(gbatch *b, const hull_spec *h, const float *deck_uvr)
{
    float pts[HS_MAX + 1][HK_MAX + 1][3], wl = h->draft;
    int S = h->stations > HS_MAX ? HS_MAX : h->stations, K0 = h->sides > HK_MAX - 3 ? HK_MAX - 3 : h->sides;
    int K = h->coarse ? K0 : K0 + 3;
    int i, k, side;
    const float white[4] = { 0.0f, 0.0f, 0.01f, 0.01f }, *su = h->side_uvr ? h->side_uvr : white;
    float boot = h->boot_h > 0 ? h->boot_h : 0.18f * (h->depth / 2.0f + 0.4f), rh = h->rail_h > 0 ? h->rail_h : 0.06f * h->depth;
    /* each section's rows: K0 by its angle, and three more where the paint changes (the boot-top's foot at the
       waterline, its top, the rail's band under the sheer), so the colours' lines run clean along the hull */
    for (i = 0; i <= S; i++) {
        float xn = -1.0f + 2.0f * i / S, sv[HK_MAX + 1], hb, yk, ys, cut[3];
        int n = 0, c;
        hull_station(h, xn, &hb, &yk, &ys);
        cut[0] = wl - 0.08f, cut[1] = wl + boot, cut[2] = ys - rh;
        for (k = 0; k <= K0; k++)
            sv[n++] = (float)k / K0;
        for (c = 0; c < (h->coarse ? 0 : 3); c++) {     /* (the s where the section reaches each cut: bisection) */
            float lo = 0, hi = 1, y, z;
            int it;
            for (it = 0; it < 24; it++) {
                float m = 0.5f * (lo + hi);
                hull_point(h, xn, m, &y, &z);
                if (y < cut[c])
                    lo = m;
                else
                    hi = m;
            }
            sv[n++] = 0.5f * (lo + hi);
        }
        for (k = 1; k < n; k++) {       /* (sorted) */
            float v = sv[k];
            int j = k - 1;
            while (j >= 0 && sv[j] > v) {
                sv[j + 1] = sv[j];
                j--;
            }
            sv[j + 1] = v;
        }
        for (k = 0; k <= K; k++) {
            float y, z;
            hull_point(h, xn, sv[k], &y, &z);
            v3(pts[i][k], -0.5f * h->len + h->len * i / S, y, z);
        }
    }
    for (side = 0; side < 2; side++) {
        float sg = side ? -1.0f : 1.0f;
        for (i = 0; i < S; i++)
            for (k = 0; k < K; k++) {
                float q[4][3], mid, nm[4][3], uv[4][2];
                uint32_t col;
                int c, base, j;
                const int ii[4] = { i, i + 1, i + 1, i }, kk[4] = { k, k, k + 1, k + 1 };
                for (c = 0; c < 4; c++) {
                    int a = ii[c], bk = kk[c], a0 = a > 0 ? a - 1 : a, a1 = a < S ? a + 1 : a;
                    int k0 = bk > 0 ? bk - 1 : bk, k1 = bk < K ? bk + 1 : bk;
                    float da[3], dk[3];
                    memcpy(q[c], pts[a][bk], 12);
                    q[c][2] *= sg;
                    for (j = 0; j < 3; j++) {
                        da[j] = pts[a1][bk][j] - pts[a0][bk][j];
                        dk[j] = pts[a][k1][j] - pts[a][k0][j];
                    }
                    da[2] *= sg;
                    dk[2] *= sg;
                    cross3(nm[c], da, dk);
                    if (side)
                        v3(nm[c], -nm[c][0], -nm[c][1], -nm[c][2]);
                    if (norm3(nm[c]) < 1e-6f)
                        v3(nm[c], 0, 0, sg);
                    /* (each station's quad the texture once: along it, and up its row) */
                    uv[c][0] = lerpf(su[0], su[2], (c == 1 || c == 2) ? (side ? 0.0f : 1.0f) : (side ? 1.0f : 0.0f));
                    uv[c][1] = lerpf(su[3], su[1], c >= 2 ? 1.0f : 0.0f);
                }
                mid = 0.25f * (q[0][1] + q[1][1] + q[2][1] + q[3][1]);
                col = mid < wl - 0.08f ? h->bottom : mid < wl + boot ? h->boot : h->top;
                if (h->rail && mid > 0.5f * (pts[i][K][1] + pts[i + 1][K][1]) - rh)
                    col = h->rail;
                base = b->nv;
                for (c = 0; c < 4; c++) {
                    int vi = gv(b, q[c], nm[c], col, uv[c][0], uv[c][1]);
                    b->v[vi].alpha = h->gloss;
                }
                if (side) {
                    gtri(b, base, base + 2, base + 1);
                    gtri(b, base, base + 3, base + 2);
                } else {
                    gtri(b, base, base + 1, base + 2);
                    gtri(b, base, base + 2, base + 3);
                }
            }
    }
    /* the deck: from side to side at the sheer (or under the bulwark), stern to bow, facing up */
    for (i = 0; i < S; i++) {
        float q[4][3], up[3] = { 0, 1, 0 }, uv[4][2], in = h->bulwark > 0 ? 0.94f : 1.0f;
        int base = b->nv, c;
        memcpy(q[0], pts[i][K], 12);
        memcpy(q[1], pts[i + 1][K], 12);
        memcpy(q[2], pts[i + 1][K], 12);
        memcpy(q[3], pts[i][K], 12);
        q[2][2] = -q[2][2];
        q[3][2] = -q[3][2];
        for (c = 0; c < 4; c++)
            q[c][1] -= h->bulwark, q[c][2] *= in;
        uv[0][0] = lerpf(deck_uvr[0], deck_uvr[2], (float)i / S), uv[0][1] = deck_uvr[3];
        uv[1][0] = lerpf(deck_uvr[0], deck_uvr[2], (float)(i + 1) / S), uv[1][1] = deck_uvr[3];
        uv[2][0] = uv[1][0], uv[2][1] = deck_uvr[1];
        uv[3][0] = uv[0][0], uv[3][1] = deck_uvr[1];
        for (c = 0; c < 4; c++) {
            int vi = gv(b, q[c], up, h->deck, uv[c][0], uv[c][1]);
            b->v[vi].alpha = 0;
        }
        gtri(b, base, base + 1, base + 2);
        gtri(b, base, base + 2, base + 3);
        if (h->bulwark > 0)             /* the bulwark's inside, each side, facing in */
            for (side = 0; side < 2; side++) {
                float sg = side ? -1.0f : 1.0f, r[4][3], n[3] = { 0, 0, -sg };
                int bb = b->nv;
                memcpy(r[0], pts[i][K], 12), memcpy(r[1], pts[i + 1][K], 12);
                memcpy(r[2], r[1], 12), memcpy(r[3], r[0], 12);
                r[2][1] -= h->bulwark, r[3][1] -= h->bulwark;
                r[0][2] *= 0.985f, r[1][2] *= 0.985f, r[2][2] *= in, r[3][2] *= in;
                for (c = 0; c < 4; c++) {
                    int vi;
                    r[c][2] *= sg;
                    vi = gv(b, r[c], n, h->inner ? h->inner : h->rail ? h->rail : h->top, 0.005f, 0.005f);
                    b->v[vi].alpha = 0;
                }
                if (side) {
                    gtri(b, bb, bb + 2, bb + 1);
                    gtri(b, bb, bb + 3, bb + 2);
                } else {
                    gtri(b, bb, bb + 1, bb + 2);
                    gtri(b, bb, bb + 2, bb + 3);
                }
            }
    }
    /* the transom: a fan across the stern */
    {
        float back[3] = { -1, 0, 0 }, cmid[3];
        int f;
        v3(cmid, pts[0][0][0], 0.5f * (pts[0][0][1] + pts[0][K][1]), 0);
        f = gv(b, cmid, back, h->top, 0.005f, 0.005f);
        b->v[f].alpha = h->gloss;
        for (side = 0; side < 2; side++)
            for (k = 0; k < K; k++) {
                float a[3], c2[3], my = 0.5f * (pts[0][k][1] + pts[0][k + 1][1]);
                uint32_t col = my < wl - 0.08f ? h->bottom : my < wl + boot ? h->boot : h->top;
                int ia, ic;
                memcpy(a, pts[0][k], 12);
                memcpy(c2, pts[0][k + 1], 12);
                if (side) {
                    a[2] = -a[2];
                    c2[2] = -c2[2];
                }
                if (h->rail && my > pts[0][K][1] - rh)
                    col = h->rail;
                ia = gv(b, a, back, col, 0.005f, 0.005f);
                ic = gv(b, c2, back, col, 0.005f, 0.005f);
                b->v[ia].alpha = b->v[ic].alpha = h->gloss;
                if (side)
                    gtri(b, f, ic, ia);
                else
                    gtri(b, f, ia, ic);
            }
    }
}

/* The hull's waterline (y = draft): half its length, its middle's x, its widest half-breadth and the transom's share
 * of it at the after end (for the test's foam and darker water round it: gharb.h's hb_model). */
void hull_waterline(const hull_spec *h, float *half_len, float *mid, float *half_beam, float *transom)
{
    const int S = 200;
    float x0 = 1e9f, x1 = -1e9f, best = 0, aft = 0;
    int i, k, K = h->sides > HK_MAX ? HK_MAX : h->sides;
    for (i = 0; i <= S; i++) {
        float xn = -1.0f + 2.0f * i / S, hb, yk, ys, zw = -1;
        hull_station(h, xn, &hb, &yk, &ys);
        if (yk >= h->draft)
            continue;
        for (k = 0; k < K * 8; k++) {   /* up the section (as g_hull's) to the waterline */
            float s0 = (float)k / (K * 8), s1 = (float)(k + 1) / (K * 8), n = 2.6f - h->deadrise, y0, y1;
            y0 = yk + (ys - yk) * (1.0f - powf(fmaxf(cosf(0.5f * HB_PI * s0), 0.0f), 2.0f / (n * 0.8f)));
            y1 = yk + (ys - yk) * (1.0f - powf(fmaxf(cosf(0.5f * HB_PI * s1), 0.0f), 2.0f / (n * 0.8f)));
            if (y0 <= h->draft && y1 >= h->draft) {
                float f = y1 > y0 ? (h->draft - y0) / (y1 - y0) : 0, sm = s0 + (s1 - s0) * f;
                zw = hb * powf(sinf(0.5f * HB_PI * sm), 2.0f / n);
                break;
            }
        }
        if (zw <= 0)
            continue;
        if (xn * 0.5f * h->len < x0) {
            x0 = xn * 0.5f * h->len;
            aft = zw;
        }
        if (xn * 0.5f * h->len > x1)
            x1 = xn * 0.5f * h->len;
        if (zw > best)
            best = zw;
    }
    *half_len = 0.5f * (x1 - x0);
    *mid = 0.5f * (x0 + x1);
    *half_beam = best;
    *transom = best > 0 ? aft / best : 0;
}

/* ---- Charts ----------------------------------------------------------------------------------------------- */
int chart_new(int cell, const float *o, const float *s, const float *t, const float *n, float ls, float lt)
{
    chart *c;
    if (ncharts >= capc) {
        capc = capc ? capc * 2 : 512;
        charts = (chart *)realloc(charts, (size_t)capc * sizeof *charts);
    }
    c = &charts[ncharts];
    memset(c, 0, sizeof *c);
    c->cell = cell;
    memcpy(c->o, o, 12);
    memcpy(c->s, s, 12);
    memcpy(c->t, t, 12);
    memcpy(c->n, n, 12);
    c->ls = ls;
    c->lt = lt;
    c->want = 1.0f;
    return ncharts++;
}

#define GUTTER 2

static int sky_place(int *sky, int W, int H, int w, int h, int *ox, int *oy)
{
    int x, best = -1, by = 1 << 30;
    for (x = 0; x + w <= W; x++) {
        int k, y = 0;
        for (k = x; k < x + w; k++)
            if (sky[k] > y)
                y = sky[k];
        if (y + h <= H && y < by) {
            by = y;
            best = x;
        }
    }
    if (best < 0)
        return -1;
    for (x = best; x < best + w; x++)
        sky[x] = by + h;
    *ox = best;
    *oy = by;
    return 0;
}

static int cmp_h(const void *a, const void *b)
{
    const chart *ca = &charts[*(const int *)a], *cb = &charts[*(const int *)b];
    if (ca->h != cb->h)
        return cb->h - ca->h;
    if (ca->w != cb->w)
        return cb->w - ca->w;
    return *(const int *)a - *(const int *)b;
}

float page_ground_share[32];            /* the ground chart's share of its page's side (default a half) */

void charts_pack(int ncells)
{
    int cell, i, k, *list = (int *)malloc((size_t)(ncharts + 1) * sizeof *list);
    for (cell = 0; cell < ncells; cell++) {
        int W = page_w[cell], H = page_h[cell], n = 0, ground = -1, *sky;
        float d = 8.0f, share = page_ground_share[cell] > 0 ? page_ground_share[cell] : 0.5f;
        if (!W)
            continue;
        sky = (int *)calloc((size_t)W, sizeof *sky);
        for (i = 0; i < ncharts; i++)
            if (charts[i].cell == cell) {
                if (charts[i].ground)
                    ground = i;
                else
                    list[n++] = i;
            }
        for (;;) {
            int ok = 1, gx = 0, gy = 0;
            memset(sky, 0, (size_t)W * sizeof *sky);
            if (ground >= 0) {
                chart *g = &charts[ground];
                float gs = n ? share : 1.0f, aspect = g->ls / g->lt;
                /* the ground keeps its own shape: as large as the share allows */
                g->w = (int)(W * gs);
                g->h = (int)(g->w / aspect);
                if (g->h > (int)(H * gs)) {
                    g->h = (int)(H * gs);
                    g->w = (int)(g->h * aspect);
                }
                if (g->w > W) g->w = W;
                if (g->h > H) g->h = H;
                sky_place(sky, W, H, g->w, g->h, &gx, &gy);
                g->x = gx;
                g->y = gy;
                g->dens = (g->w - 2 * GUTTER) / g->ls;
            }
            for (i = 0; i < n; i++) {
                chart *c = &charts[list[i]];
                c->dens = d * c->want;
                c->w = (int)ceilf(c->ls * c->dens) + 2 * GUTTER;
                c->h = (int)ceilf(c->lt * c->dens) + 2 * GUTTER;
            }
            qsort(list, (size_t)n, sizeof *list, cmp_h);
            for (i = 0; i < n && ok; i++)
                ok = sky_place(sky, W, H, charts[list[i]].w, charts[list[i]].h, &charts[list[i]].x,
                               &charts[list[i]].y) == 0;
            if (ok)
                break;
            d *= 0.95f;
            if (d < 0.1f) {
                fprintf(stderr, "harbgen: cell %d's charts do not fit its page\n", cell);
                exit(1);
            }
        }
        printf("harbgen: cell %d: %d charts at %.2f texels a metre, ground %.2f\n", cell, n, d,
               ground >= 0 ? charts[ground].dens : 0.0f);
        free(sky);
    }
    free(list);
    for (k = 0; k < nbatches; k++) {
        gbatch *b = &batches[k];
        for (i = 0; i < b->nv; i++) {
            gvert *v = &b->v[i];
            chart *c;
            float q[3], u, t, dt, du;
            if (v->chart < 0)
                continue;
            c = &charts[v->chart];
            v3(q, v->p[0] - c->o[0], v->p[1] - c->o[1], v->p[2] - c->o[2]);
            u = clampf(dot3(q, c->s), 0, c->ls);
            t = clampf(dot3(q, c->t), 0, c->lt);
            du = c->dens;
            dt = c->ground ? (c->h - 2 * GUTTER) / c->lt : c->dens;
            v->uv1[0] = (c->x + GUTTER + u * du) / (float)page_w[c->cell];
            v->uv1[1] = (c->y + GUTTER + t * dt) / (float)page_h[c->cell];
        }
    }
}
