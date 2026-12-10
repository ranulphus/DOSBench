/* gtmesh.c - towngen's batches, shapes and lightmap charts (gt.h). */
#include "gt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gbatch *batches;
int nbatches;
chart *charts;
int ncharts;
gt_window *windows;
int nwindows;
int page_w[MAXCELLS], page_h[MAXCELLS];

static int capb, capc, capw;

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

uint32_t rgb_mul(uint32_t a, uint32_t b)
{
    uint32_t r = ((a >> 16) & 255) * ((b >> 16) & 255) / 255, g = ((a >> 8) & 255) * ((b >> 8) & 255) / 255;
    return r << 16 | g << 8 | (a & 255) * (b & 255) / 255;
}

void rgb_f(uint32_t c, float *out)
{
    out[0] = ((c >> 16) & 255) / 255.0f;
    out[1] = ((c >> 8) & 255) / 255.0f;
    out[2] = (c & 255) / 255.0f;
}

uint32_t rgb_mix(uint32_t a, uint32_t b, float t)
{
    int k, out = 0;
    for (k = 0; k < 24; k += 8)
        out |= (int)(lerpf((float)((a >> k) & 255), (float)((b >> k) & 255), t) + 0.5f) << k;
    return (uint32_t)out;
}

/* ---- Occluders: what gtbake traces ------------------------------------------------------------------------ */
int occ_on, occ_kind;
float *occ_tris;                        /* 9 floats a triangle */
int *occ_obj;                           /* each triangle's object */
int nocc_tris, capo, nocc_obj;
int *occ_obj_kind;
static int capok;

void occ_begin(int kind)
{
    occ_on = 1;
    occ_kind = kind;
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

void occ_add(const float *a, const float *b, const float *c)
{
    if (!occ_on)
        return;
    if (nocc_tris >= capo) {
        capo = capo ? capo * 2 : 4096;
        occ_tris = (float *)realloc(occ_tris, (size_t)capo * 9 * sizeof *occ_tris);
        occ_obj = (int *)realloc(occ_obj, (size_t)capo * sizeof *occ_obj);
    }
    memcpy(occ_tris + nocc_tris * 9, a, 12);
    memcpy(occ_tris + nocc_tris * 9 + 3, b, 12);
    memcpy(occ_tris + nocc_tris * 9 + 6, c, 12);
    occ_obj[nocc_tris++] = nocc_obj;
}

void occ_blob(const float *c, float rx, float ry)
{
    float p[6][3];
    static const int f[8][3] = { { 0, 2, 4 }, { 2, 1, 4 }, { 1, 3, 4 }, { 3, 0, 4 }, { 2, 0, 5 }, { 1, 2, 5 },
                                 { 3, 1, 5 }, { 0, 3, 5 } };
    int k, was = occ_on;
    v3(p[0], c[0] - rx, c[1], c[2]);
    v3(p[1], c[0] + rx, c[1], c[2]);
    v3(p[2], c[0], c[1], c[2] - rx);
    v3(p[3], c[0], c[1], c[2] + rx);
    v3(p[4], c[0], c[1] + ry, c[2]);
    v3(p[5], c[0], c[1] - ry, c[2]);
    if (!was)
        occ_begin(OCC_SOFT);
    for (k = 0; k < 8; k++)
        occ_add(p[f[k][0]], p[f[k][1]], p[f[k][2]]);
    if (!was)
        occ_end();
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
        fprintf(stderr, "towngen: batch (cell %d, material %d) over 65535 vertices\n", b->cell, b->mat);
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
        occ_add(b->v[a].p, b->v[c].p, b->v[d].p);
}

void gquad(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float uv[4][2],
           uint32_t rgb, int chart)
{
    float e1[3], e2[3], n[3];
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
    for (k = 0; k < 4; k++) {
        int i = gv(b, p[k], n, rgb, uv[k][0], uv[k][1]);
        b->v[i].chart = chart;
    }
    gtri(b, base, base + 1, base + 2);
    gtri(b, base, base + 2, base + 3);
}

void gquad_r(gbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float *uvr,
             uint32_t rgb)
{
    const float uv[4][2] = { { uvr[0], uvr[3] }, { uvr[2], uvr[3] }, { uvr[2], uvr[1] }, { uvr[0], uvr[1] } };
    gquad(b, p0, p1, p2, p3, uv, rgb, -1);
}

void g_alpha(gbatch *b, int from, uint8_t a)
{
    for (; from < b->nv; from++)
        b->v[from].alpha = a;
}

void gtri3(gbatch *b, const float *p0, const float *p1, const float *p2, const float uv[3][2], uint32_t rgb,
           int chart)
{
    float e1[3], e2[3], n[3];
    const float *p[3];
    int k, base = b->nv;
    p[0] = p0, p[1] = p1, p[2] = p2;
    v3(e1, p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]);
    v3(e2, p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]);
    cross3(n, e1, e2);
    norm3(n);
    for (k = 0; k < 3; k++) {
        int i = gv(b, p[k], n, rgb, uv[k][0], uv[k][1]);
        b->v[i].chart = chart;
    }
    gtri(b, base, base + 1, base + 2);
}

/* ---- Shapes ----------------------------------------------------------------------------------------------- */
void g_prism(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
             const float *uvr, int top)
{
    int i, base = b->nv;
    for (i = 0; i <= n; i++) {
        float a = twist + 2 * GT_PI * i / n, nm[3], p[3], u = lerpf(uvr[0], uvr[2], (float)i / n);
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
            float a = twist + 2 * GT_PI * i / n;
            v3(p, c[0] + r * cosf(a), y1, c[2] + r * sinf(a));
            gv(b, p, up, rgb, lerpf(uvr[0], uvr[2], 0.5f + 0.5f * cosf(a)), lerpf(uvr[1], uvr[3], 0.5f + 0.5f * sinf(a)));
        }
        for (i = 1; i + 1 < n; i++)
            gtri(b, f, f + i + 1, f + i);
    }
}

void g_frustum(gbatch *b, const float *c, float r0, float r1, float y0, float y1, int n, float twist, uint32_t rgb,
               const float *uvr, int caps)
{
    int i, base = b->nv;
    float slope = (r0 - r1) / (y1 - y0);
    for (i = 0; i <= n; i++) {
        float a = twist + 2 * GT_PI * i / n, nm[3], p[3], u = lerpf(uvr[0], uvr[2], (float)i / n);
        v3(nm, cosf(a), slope, sinf(a));
        norm3(nm);
        v3(p, c[0] + r0 * cosf(a), y0, c[2] + r0 * sinf(a));
        gv(b, p, nm, rgb, u, uvr[3]);
        v3(p, c[0] + r1 * cosf(a), y1, c[2] + r1 * sinf(a));
        gv(b, p, nm, rgb, u, uvr[1]);
    }
    for (i = 0; i < n; i++) {
        int a = base + 2 * i;
        gtri(b, a, a + 1, a + 3);
        gtri(b, a, a + 3, a + 2);
    }
    if (caps & 1) {
        float up[3] = { 0, 1, 0 }, p[3];
        int f = b->nv;
        for (i = 0; i < n; i++) {
            float a = twist + 2 * GT_PI * i / n;
            v3(p, c[0] + r1 * cosf(a), y1, c[2] + r1 * sinf(a));
            gv(b, p, up, rgb, lerpf(uvr[0], uvr[2], 0.5f + 0.5f * cosf(a)), lerpf(uvr[1], uvr[3], 0.5f + 0.5f * sinf(a)));
        }
        for (i = 1; i + 1 < n; i++)
            gtri(b, f, f + i + 1, f + i);
    }
}

void g_cone(gbatch *b, const float *c, float r, float y0, float y1, int n, float twist, uint32_t rgb,
            const float *uvr, int bottom)
{
    int i, base = b->nv;
    float slope = r / (y1 - y0);
    for (i = 0; i < n; i++) {
        float a0 = twist + 2 * GT_PI * i / n, a1 = twist + 2 * GT_PI * (i + 1) / n, am = 0.5f * (a0 + a1);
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
            float a = twist + 2 * GT_PI * i / n;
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
    int t, i, vid[8][16];
    n = n > 16 ? 16 : n;
    rows = rows > 6 ? 6 : rows;
    for (t = 0; t <= rows; t++) {
        float phi = -GT_PI / 2 + GT_PI * t / rows;
        for (i = 0; i < n; i++) {
            float a = 2 * GT_PI * (i + 0.5f * (t & 1)) / n, s[3], p[3], nm[3], k;
            if ((t == 0 || t == rows) && i > 0) {
                vid[t][i] = vid[t][0];
                continue;
            }
            v3(s, cosf(phi) * cosf(a), sinf(phi), cosf(phi) * sinf(a));
            k = 1.0f + lumpy * (hashf(seed, (uint32_t)(t * 31 + i)) - 0.5f) * (t > 0 && t < rows);
            v3(p, c[0] + r[0] * s[0] * k, c[1] + r[1] * s[1] * k, c[2] + r[2] * s[2] * k);
            v3(nm, s[0] / r[0], s[1] / r[1], s[2] / r[2]);
            norm3(nm);
            /* the leaves seen from the side, round and round: any seam is lost in the clumps */
            vid[t][i] = gv(b, p, nm, rgb, lerpf(uvr[0], uvr[2], 0.5f + 0.46f * cosf(phi) * cosf(a + 0.6f * sinf(a))),
                           lerpf(uvr[1], uvr[3], 0.5f - 0.46f * sinf(phi)));
        }
    }
    /* Outward and anticlockwise: (lower i, upper i, upper j) and (lower i, upper j, lower j); at a pole one. */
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

void g_box_yaw(gbatch *b, const float *lo, const float *hi, int faces, uint32_t rgb, const float *uvr, float cx,
               float cz, float yaw)
{
    int first = b->nv, k, was = occ_on, t0 = b->ni;
    float cy = cosf(yaw), sy = sinf(yaw);
    occ_on = 0;                         /* (the turned triangles go to the shadows below) */
    g_box(b, lo, hi, faces, rgb, uvr);
    occ_on = was;
    for (k = first; k < b->nv; k++) {
        gvert *v = &b->v[k];
        float x = v->p[0] - cx, z = v->p[2] - cz, nx = v->n[0], nz = v->n[2];
        v->p[0] = cx + x * cy - z * sy;
        v->p[2] = cz + x * sy + z * cy;
        v->n[0] = nx * cy - nz * sy;
        v->n[2] = nx * sy + nz * cy;
    }
    if (occ_on)
        for (k = t0; k < b->ni; k += 3)
            occ_add(b->v[b->ix[k]].p, b->v[b->ix[k + 1]].p, b->v[b->ix[k + 2]].p);
}

void g_dome(gbatch *b, const float *c, const float *r, int n, int rows, uint32_t rgb, const float *uvr)
{
    int t, i, vid[9][24];
    n = n > 24 ? 24 : n;
    rows = rows > 8 ? 8 : rows;
    for (t = 0; t <= rows; t++) {
        float phi = 0.5f * GT_PI * t / rows;
        for (i = 0; i < n; i++) {
            float a = 2 * GT_PI * (i + 0.5f * (t & 1)) / n, s[3], p[3], nm[3];
            if (t == rows && i > 0) {
                vid[t][i] = vid[t][0];
                continue;
            }
            v3(s, cosf(phi) * cosf(a), sinf(phi), cosf(phi) * sinf(a));
            v3(p, c[0] + r[0] * s[0], c[1] + r[1] * s[1], c[2] + r[2] * s[2]);
            v3(nm, s[0] / r[0], s[1] / r[1], s[2] / r[2]);
            norm3(nm);
            vid[t][i] = gv(b, p, nm, rgb, lerpf(uvr[0], uvr[2], 0.5f + 0.5f * cosf(phi) * cosf(a)),
                           lerpf(uvr[1], uvr[3], 0.5f + 0.5f * cosf(phi) * sinf(a)));
        }
    }
    for (t = 0; t < rows; t++)
        for (i = 0; i < n; i++) {
            int j = (i + 1) % n, a = vid[t][i], bb = vid[t + 1][i], cc = vid[t + 1][j], d = vid[t][j];
            if (t == rows - 1)
                gtri(b, a, bb, d);
            else {
                gtri(b, a, bb, cc);
                gtri(b, a, cc, d);
            }
        }
}

void g_smooth(gbatch *b, int from)
{
    int i, j, k;
    float (*acc)[3] = (float (*)[3])calloc((size_t)(b->nv - from + 1), sizeof *acc);
    for (i = from; i < b->nv; i++)
        for (j = from; j < b->nv; j++)
            if (fabsf(b->v[i].p[0] - b->v[j].p[0]) < 1e-5f && fabsf(b->v[i].p[1] - b->v[j].p[1]) < 1e-5f &&
                fabsf(b->v[i].p[2] - b->v[j].p[2]) < 1e-5f && dot3(b->v[i].n, b->v[j].n) > 0.2f)
                for (k = 0; k < 3; k++)
                    acc[i - from][k] += b->v[j].n[k];
    for (i = from; i < b->nv; i++) {
        memcpy(b->v[i].n, acc[i - from], 12);
        norm3(b->v[i].n);
    }
    free(acc);
}

void g_loft(gbatch *b, const loft_ring *rings, int nrings, const float (*profile)[2], int n,
            const uint32_t *band_rgb, const uint8_t *band_alpha, int caps, const float (*band_uvr)[4])
{
    int r, i, e;
    float p[12][10][3];
    for (r = 0; r < nrings && r < 12; r++)
        for (i = 0; i < n && i < 10; i++)
            v3(p[r][i], rings[r].x, rings[r].cy + rings[r].hh * profile[i][1], rings[r].cz + rings[r].hw * profile[i][0]);
    /* bands: each its own vertices (a flat colour a band, crisp edges between them) */
    for (i = 0; i + 1 < n; i++)
        for (r = 0; r + 1 < nrings; r++) {
            const float *u = band_uvr[i];
            const float uv[4][2] = { { u[0], u[3] }, { u[2], u[3] }, { u[2], u[1] }, { u[0], u[1] } };
            int base = b->nv, k;
            gquad(b, p[r][i], p[r + 1][i], p[r + 1][i + 1], p[r][i + 1], uv, band_rgb[i], -1);
            for (k = 0; k < 4; k++)
                b->v[base + k].alpha = band_alpha ? band_alpha[i] : 255;
        }
    for (e = 0; e < 2; e++) {           /* the ends: fans */
        int l = e ? nrings - 1 : 0, f = b->nv, k;
        float nm[3] = { e ? 1.0f : -1.0f, 0, 0 };
        const float *u = band_uvr[n - 1];
        if (!(caps & (e ? 2 : 1)))
            continue;
        for (k = 0; k < n; k++) {
            int vi = gv(b, p[l][k], nm, band_rgb[n - 1], lerpf(u[0], u[2], 0.5f + 0.5f * profile[k][0]),
                        lerpf(u[1], u[3], 0.5f - 0.5f * profile[k][1]));
            b->v[vi].alpha = band_alpha ? band_alpha[n - 1] : 255;
        }
        for (k = 1; k + 1 < n; k++)
            if (e)
                gtri(b, f, f + k + 1, f + k);
            else
                gtri(b, f, f + k, f + k + 1);
    }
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
    c->win0 = -1;
    v3(c->tint, 1, 1, 1);
    return ncharts++;
}

void chart_window(int ci, float u0, float v0, float u1, float v1, int lit, int throws)
{
    chart *c = &charts[ci];
    gt_window *w;
    int k;
    if (nwindows >= capw) {
        capw = capw ? capw * 2 : 512;
        windows = (gt_window *)realloc(windows, (size_t)capw * sizeof *windows);
    }
    w = &windows[nwindows];
    w->u0 = u0, w->v0 = v0, w->u1 = u1, w->v1 = v1;
    w->lit = lit;
    w->throws = throws && lit > 0;
    for (k = 0; k < 3; k++) {
        w->centre[k] = c->o[k] + c->s[k] * 0.5f * (u0 + u1) + c->t[k] * 0.5f * (v0 + v1) + c->n[k] * 0.25f;
        w->n[k] = c->n[k];
    }
    if (c->win0 < 0)
        c->win0 = nwindows;
    c->nwin++;
    nwindows++;
    if (w->throws)
        light_add(w->centre, w->n, 1.0f, 0.72f, 0.36f, 3.2f);
}

#define GUTTER 2

/* Place a w x h rectangle on the skyline (bottom-left rule): 0 and its corner, or -1. */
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

void charts_pack(int ncells)
{
    int cell, i, k, *list = (int *)malloc((size_t)(ncharts + 1) * sizeof *list);
    for (cell = 0; cell < ncells; cell++) {
        int W = page_w[cell], H = page_h[cell], n = 0, ground = -1, *sky;
        float d = 7.0f;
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
        for (;;) {                       /* as dense as fits */
            int ok = 1, gx = 0, gy = 0;
            memset(sky, 0, (size_t)W * sizeof *sky);
            if (ground >= 0) {
                chart *g = &charts[ground];
                g->w = n ? W / 2 + 4 : W;           /* the ground: half the page across, or all of it */
                g->h = n ? H / 2 + 4 : H;
                if (g->w > W) g->w = W;
                if (g->h > H) g->h = H;
                sky_place(sky, W, H, g->w, g->h, &gx, &gy);
                g->x = gx;
                g->y = gy;
                g->dens = (g->w - 2 * GUTTER) / g->ls;
            }
            for (i = 0; i < n; i++) {
                chart *c = &charts[list[i]];
                c->dens = d;
                c->w = (int)ceilf(c->ls * d) + 2 * GUTTER;
                c->h = (int)ceilf(c->lt * d) + 2 * GUTTER;
            }
            qsort(list, (size_t)n, sizeof *list, cmp_h);
            for (i = 0; i < n && ok; i++)
                ok = sky_place(sky, W, H, charts[list[i]].w, charts[list[i]].h, &charts[list[i]].x,
                               &charts[list[i]].y) == 0;
            if (ok)
                break;
            d *= 0.94f;
            if (d < 0.2f) {
                fprintf(stderr, "towngen: cell %d's charts do not fit its page\n", cell);
                exit(1);
            }
        }
        if (n)
            printf("towngen: cell %d: %d charts at %.2f texels a metre, ground %.2f\n", cell, n, d,
                   ground >= 0 ? charts[ground].dens : 0.0f);
        free(sky);
    }
    free(list);
    /* every vertex's place in its page */
    for (k = 0; k < nbatches; k++) {
        gbatch *b = &batches[k];
        for (i = 0; i < b->nv; i++) {
            gvert *v = &b->v[i];
            chart *c;
            float q[3], u, t, dt;
            if (v->chart < 0)
                continue;
            c = &charts[v->chart];
            v3(q, v->p[0] - c->o[0], v->p[1] - c->o[1], v->p[2] - c->o[2]);
            u = clampf(dot3(q, c->s), 0, c->ls);
            t = clampf(dot3(q, c->t), 0, c->lt);
            dt = c->ground ? (c->h - 2 * GUTTER) / c->lt : c->dens;
            v->uv1[0] = (c->x + GUTTER + u * c->dens) / (float)page_w[c->cell];
            v->uv1[1] = (c->y + GUTTER + t * dt) / (float)page_h[c->cell];
        }
    }
}
