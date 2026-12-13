/* cgmesh.c - canyongen's small maths, batches and shapes (cg.h). */
#include "cg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cbatch *batches;
int nbatches;
static int capb;

/* ---- Small maths ---------------------------------------------------------------------------------------- */
void cross3(float *r, const float *a, const float *b)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    r[0] = x, r[1] = y, r[2] = z;
}

float norm3(float *v)
{
    float l = sqrtf(dot3(v, v));
    if (l > 0)
        v[0] /= l, v[1] /= l, v[2] /= l;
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

/* value noise without a period (the lattice hashed over a wide range) */
static float vn(float x, float y, uint32_t seed)
{
    int i = (int)floorf(x), j = (int)floorf(y);
    float fx = x - i, fy = y - j, a, b, c, d;
    a = hashf(seed, (uint32_t)(j * 73856093) ^ (uint32_t)(i * 19349663));
    b = hashf(seed, (uint32_t)(j * 73856093) ^ (uint32_t)((i + 1) * 19349663));
    c = hashf(seed, (uint32_t)((j + 1) * 73856093) ^ (uint32_t)(i * 19349663));
    d = hashf(seed, (uint32_t)((j + 1) * 73856093) ^ (uint32_t)((i + 1) * 19349663));
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}

float fbm(float x, float y, int octaves, uint32_t seed)
{
    float s = 0, a = 0.5f, norm = 0;
    int k;
    for (k = 0; k < octaves; k++) {
        s += a * vn(x, y, seed + (uint32_t)k * 101u);
        norm += a;
        x = x * 2.03f + 17.1f;
        y = y * 2.03f + 5.3f;
        a *= 0.5f;
    }
    return s / norm;
}

float vnoise1(float x, uint32_t seed)
{
    int i = (int)floorf(x);
    float f = x - i, a = hashf(seed, (uint32_t)i * 2654435761u), b = hashf(seed, (uint32_t)(i + 1) * 2654435761u);
    f = f * f * (3 - 2 * f);
    return lerpf(a, b, f);
}

uint32_t rng_u32(rng *r)
{
    r->s = r->s * 1664525u + 1013904223u;
    return hash32(r->s);
}
float rng_f(rng *r) { return (float)(rng_u32(r) & 0xFFFFFF) / 16777216.0f; }
float rng_range(rng *r, float lo, float hi) { return lo + (hi - lo) * rng_f(r); }
int rng_int(rng *r, int n) { return n > 0 ? (int)(rng_u32(r) % (uint32_t)n) : 0; }

void rgb_f(uint32_t c, float *out)
{
    out[0] = ((c >> 16) & 255) / 255.0f;
    out[1] = ((c >> 8) & 255) / 255.0f;
    out[2] = (c & 255) / 255.0f;
}

uint32_t rgb_mix(uint32_t a, uint32_t b, float t)
{
    float x[3], y[3];
    rgb_f(a, x);
    rgb_f(b, y);
    return (uint32_t)(lerpf(x[0], y[0], t) * 255 + 0.5f) << 16 | (uint32_t)(lerpf(x[1], y[1], t) * 255 + 0.5f) << 8 |
           (uint32_t)(lerpf(x[2], y[2], t) * 255 + 0.5f);
}

/* ---- Batches -------------------------------------------------------------------------------------------- */
cbatch *cb_get(int cell, int mat, int lod) { return cb_get_part(cell, mat, lod, 0); }

cbatch *cb_get_part(int cell, int mat, int lod, int part)
{
    int i;
    for (i = nbatches - 1; i >= 0; i--)
        if (batches[i].cell == cell && batches[i].mat == mat && batches[i].lod == lod && batches[i].part == part)
            return &batches[i];
    if (nbatches == capb) {
        capb = capb ? capb * 2 : 256;
        batches = (cbatch *)realloc(batches, (size_t)capb * sizeof *batches);
    }
    memset(&batches[nbatches], 0, sizeof batches[nbatches]);
    batches[nbatches].cell = cell;
    batches[nbatches].mat = mat;
    batches[nbatches].lod = lod;
    batches[nbatches].part = part;
    return &batches[nbatches++];
}

int cv(cbatch *b, const float *p, const float *n, const float *alb, float u, float v)
{
    cvert *o;
    if (b->nv == b->capv) {
        b->capv = b->capv ? b->capv * 2 : 64;
        b->v = (cvert *)realloc(b->v, (size_t)b->capv * sizeof *b->v);
    }
    o = &b->v[b->nv];
    memset(o, 0, sizeof *o);
    memcpy(o->p, p, sizeof o->p);
    memcpy(o->n, n, sizeof o->n);
    memcpy(o->alb, alb, sizeof o->alb);
    o->uv[0] = u;
    o->uv[1] = v;
    o->alpha = 255;
    o->gi = -1;
    return b->nv++;
}

void ctri(cbatch *b, int a, int c, int d)
{
    if (b->ni + 3 > b->capi) {
        b->capi = b->capi ? b->capi * 2 : 192;
        b->ix = (uint16_t *)realloc(b->ix, (size_t)b->capi * sizeof *b->ix);
    }
    b->ix[b->ni++] = (uint16_t)a;
    b->ix[b->ni++] = (uint16_t)c;
    b->ix[b->ni++] = (uint16_t)d;
    if (occ_on)
        occ_tri(b->v[a].p, b->v[c].p, b->v[d].p);
}

void cquad(cbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float uv[4][2],
           const float *alb)
{
    float e1[3], e2[3], n[3];
    int k, a, c, d, e;
    for (k = 0; k < 3; k++)
        e1[k] = p2[k] - p0[k], e2[k] = p3[k] - p1[k];
    cross3(n, e1, e2);
    norm3(n);
    a = cv(b, p0, n, alb, uv[0][0], uv[0][1]);
    c = cv(b, p1, n, alb, uv[1][0], uv[1][1]);
    d = cv(b, p2, n, alb, uv[2][0], uv[2][1]);
    e = cv(b, p3, n, alb, uv[3][0], uv[3][1]);
    ctri(b, a, c, d);
    ctri(b, a, d, e);
}

void cquad_r(cbatch *b, const float *p0, const float *p1, const float *p2, const float *p3, const float *uvr,
             const float *alb)
{
    float uv[4][2];
    uv[0][0] = uvr[0], uv[0][1] = uvr[3];
    uv[1][0] = uvr[2], uv[1][1] = uvr[3];
    uv[2][0] = uvr[2], uv[2][1] = uvr[1];
    uv[3][0] = uvr[0], uv[3][1] = uvr[1];
    cquad(b, p0, p1, p2, p3, (const float (*)[2])uv, alb);
}

void c_alpha(cbatch *b, int from, uint8_t a)
{
    int k;
    for (k = from; k < b->nv; k++)
        b->v[k].alpha = a;
}

void c_smooth(cbatch *b, int from)
{
    int k, j;
    for (k = from; k < b->nv; k++)
        v3(b->v[k].n, 0, 0, 0);
    for (k = 0; k < b->ni; k += 3) {
        int a = b->ix[k], c = b->ix[k + 1], d = b->ix[k + 2];
        float e1[3], e2[3], n[3];
        if (a < from && c < from && d < from)
            continue;
        for (j = 0; j < 3; j++)
            e1[j] = b->v[c].p[j] - b->v[a].p[j], e2[j] = b->v[d].p[j] - b->v[a].p[j];
        cross3(n, e1, e2);         /* (area weighted) */
        for (j = 0; j < 3; j++) {
            if (a >= from) b->v[a].n[j] += n[j];
            if (c >= from) b->v[c].n[j] += n[j];
            if (d >= from) b->v[d].n[j] += n[j];
        }
    }
    for (k = from; k < b->nv; k++)
        if (norm3(b->v[k].n) == 0)
            v3(b->v[k].n, 0, 1, 0);
}

void c_orient(cbatch *b, int from_index)
{
    int k, j;
    for (k = from_index; k + 2 < b->ni; k += 3) {
        int a = b->ix[k], c = b->ix[k + 1], d = b->ix[k + 2];
        float e1[3], e2[3], n[3], s[3];
        for (j = 0; j < 3; j++) {
            e1[j] = b->v[c].p[j] - b->v[a].p[j], e2[j] = b->v[d].p[j] - b->v[a].p[j];
            s[j] = b->v[a].n[j] + b->v[c].n[j] + b->v[d].n[j];
        }
        cross3(n, e1, e2);
        if (dot3(n, s) < 0) {
            b->ix[k + 1] = (uint16_t)d;
            b->ix[k + 2] = (uint16_t)c;
        }
    }
}

/* ---- Shapes --------------------------------------------------------------------------------------------- */
void s_box(cbatch *b, const float *lo, const float *hi, int faces, float yaw, const float *alb, const float *uvr)
{
    /* corners (0 lo, 1 hi per axis), anticlockwise from outside, the first its bottom left seen from outside (so the
     * faces are front out under GL_CCW, and their pictures upright and not mirrored from outside) */
    static const int fc[6][4][3] = {
        { { 0, 0, 0 }, { 0, 0, 1 }, { 0, 1, 1 }, { 0, 1, 0 } }, { { 1, 0, 1 }, { 1, 0, 0 }, { 1, 1, 0 }, { 1, 1, 1 } },
        { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 0, 1 }, { 0, 0, 1 } }, { { 0, 1, 1 }, { 1, 1, 1 }, { 1, 1, 0 }, { 0, 1, 0 } },
        { { 1, 0, 0 }, { 0, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 } }, { { 0, 0, 1 }, { 1, 0, 1 }, { 1, 1, 1 }, { 0, 1, 1 } },
    };
    float cx = 0.5f * (lo[0] + hi[0]), cz = 0.5f * (lo[2] + hi[2]), cs = cosf(yaw), sn = sinf(yaw);
    int f, k;
    for (f = 0; f < 6; f++) {
        float p[4][3];
        if (!(faces & (1 << f)))
            continue;
        for (k = 0; k < 4; k++) {
            float x = fc[f][k][0] ? hi[0] : lo[0], y = fc[f][k][1] ? hi[1] : lo[1], z = fc[f][k][2] ? hi[2] : lo[2];
            float dx = x - cx, dz = z - cz;
            v3(p[k], cx + dx * cs - dz * sn, y, cz + dx * sn + dz * cs);
        }
        cquad_r(b, p[0], p[1], p[2], p[3], uvr, alb);
    }
}

void s_frustum(cbatch *b, const float *c, float r0, float r1, float y0, float y1, int n, int caps, const float *alb,
               const float *uvr)
{
    int k, base = b->nv;
    float slope = (r0 - r1) / (y1 - y0 > 1e-6f ? y1 - y0 : 1e-6f);
    for (k = 0; k <= n; k++) {
        float a = 2 * CG_PI * k / n, cs = cosf(a), sn = sinf(a), p[3], nm[3], u = lerpf(uvr[0], uvr[2], (float)k / n);
        v3(nm, cs, slope, sn);
        norm3(nm);
        v3(p, c[0] + r0 * cs, y0, c[2] + r0 * sn);
        cv(b, p, nm, alb, u, uvr[3]);
        v3(p, c[0] + r1 * cs, y1, c[2] + r1 * sn);
        cv(b, p, nm, alb, u, uvr[1]);
    }
    for (k = 0; k < n; k++) {
        int a0 = base + 2 * k;
        ctri(b, a0, a0 + 1, a0 + 3);
        ctri(b, a0, a0 + 3, a0 + 2);
    }
    if (caps & 2 && r1 > 0) {
        float up[3] = { 0, 1, 0 }, p[3], uc = 0.5f * (uvr[0] + uvr[2]), vc = 0.5f * (uvr[1] + uvr[3]);
        int mid, first;
        v3(p, c[0], y1, c[2]);
        mid = cv(b, p, up, alb, uc, vc);
        first = b->nv;
        for (k = 0; k < n; k++) {
            float a = 2 * CG_PI * k / n;
            v3(p, c[0] + r1 * cosf(a), y1, c[2] + r1 * sinf(a));
            cv(b, p, up, alb, uc + 0.5f * (uvr[2] - uvr[0]) * cosf(a), vc + 0.5f * (uvr[3] - uvr[1]) * sinf(a));
        }
        for (k = 0; k < n; k++)
            ctri(b, mid, first + (k + 1) % n, first + k);
    }
    if (caps & 1 && r0 > 0) {
        float dn[3] = { 0, -1, 0 }, p[3], uc = 0.5f * (uvr[0] + uvr[2]), vc = 0.5f * (uvr[1] + uvr[3]);
        int mid, first;
        v3(p, c[0], y0, c[2]);
        mid = cv(b, p, dn, alb, uc, vc);
        first = b->nv;
        for (k = 0; k < n; k++) {
            float a = 2 * CG_PI * k / n;
            v3(p, c[0] + r0 * cosf(a), y0, c[2] + r0 * sinf(a));
            cv(b, p, dn, alb, uc, vc);
        }
        for (k = 0; k < n; k++)
            ctri(b, mid, first + k, first + (k + 1) % n);
    }
}

void s_ellipsoid(cbatch *b, const float *c, const float *r, int n, int rows, const float *alb, const float *uvr)
{
    int t, i, base = b->nv;
    for (t = 0; t <= rows; t++) {
        float ph = -CG_PI / 2 + CG_PI * t / rows;
        for (i = 0; i <= n; i++) {
            float a = 2 * CG_PI * i / n, s[3], p[3], nm[3];
            v3(s, cosf(ph) * cosf(a), sinf(ph), cosf(ph) * sinf(a));
            v3(p, c[0] + r[0] * s[0], c[1] + r[1] * s[1], c[2] + r[2] * s[2]);
            v3(nm, s[0] / r[0], s[1] / r[1], s[2] / r[2]);
            norm3(nm);
            cv(b, p, nm, alb, lerpf(uvr[0], uvr[2], (float)i / n), lerpf(uvr[3], uvr[1], (float)t / rows));
        }
    }
    for (t = 0; t < rows; t++)
        for (i = 0; i < n; i++) {
            int a0 = base + t * (n + 1) + i, a1 = a0 + n + 1;
            if (t > 0)
                ctri(b, a0, a1 + 1, a0 + 1);
            if (t < rows - 1)
                ctri(b, a0, a1, a1 + 1);
        }
}

void s_loft(cbatch *b, const loft_ring *rings, int nrings, const float (*prof)[2], int n, int caps, const float *alb,
            const float *uvr)
{
    int r, i, base = b->nv;
    for (r = 0; r < nrings; r++)
        for (i = 0; i <= n; i++) {
            const float *q = prof[i % n];
            float p[3], nm[3] = { 0, q[1], q[0] };
            v3(p, rings[r].x, rings[r].cy + q[1] * rings[r].hh, rings[r].cz + q[0] * rings[r].hw);
            norm3(nm);
            cv(b, p, nm, alb, lerpf(uvr[0], uvr[2], (float)r / (nrings - 1)), lerpf(uvr[1], uvr[3], (float)i / n));
        }
    {   /* the sides' winding, out from the axis whichever way the rings run along x and the profile goes round */
        int f0 = b->ni, out;
        float e1[3], e2[3], n0[3], rad[3];
        ctri(b, base, base + 1, base + n + 2);
        for (i = 0; i < 3; i++)
            e1[i] = b->v[base + 1].p[i] - b->v[base].p[i], e2[i] = b->v[base + n + 2].p[i] - b->v[base].p[i];
        cross3(n0, e1, e2);
        v3(rad, 0, prof[0][1] + prof[1][1], prof[0][0] + prof[1][0]);
        out = dot3(n0, rad) > 0;
        b->ni = f0;
        for (r = 0; r + 1 < nrings; r++)
            for (i = 0; i < n; i++) {
                int a0 = base + r * (n + 1) + i, a1 = a0 + n + 1;
                if (out) {
                    ctri(b, a0, a0 + 1, a1 + 1);
                    ctri(b, a0, a1 + 1, a1);
                } else {
                    ctri(b, a0, a1 + 1, a0 + 1);
                    ctri(b, a0, a1, a1 + 1);
                }
            }
    }
    c_smooth(b, base);
    for (r = 0; r < 2; r++) {
        const loft_ring *rg = &rings[r ? nrings - 1 : 0], *nb = &rings[r ? nrings - 2 : 1];
        float nm[3] = { rg->x >= nb->x ? 1.0f : -1.0f, 0, 0 }, p[3], uc = 0.5f * (uvr[0] + uvr[2]), vc = 0.5f * (uvr[1] + uvr[3]);
        int mid, first, f0 = b->ni;
        if (!(caps & (1 << r)) || (rg->hh <= 0 && rg->hw <= 0))
            continue;
        v3(p, rg->x, rg->cy, rg->cz);
        mid = cv(b, p, nm, alb, uc, vc);
        first = b->nv;
        for (i = 0; i < n; i++) {
            v3(p, rg->x, rg->cy + prof[i][1] * rg->hh, rg->cz + prof[i][0] * rg->hw);
            cv(b, p, nm, alb, uc, vc);
        }
        for (i = 0; i < n; i++)
            ctri(b, mid, first + i, first + (i + 1) % n);
        for (i = f0; i + 2 < b->ni; i += 3) {     /* (facing out along the axis) */
            float e1[3], e2[3], fn[3];
            int k;
            for (k = 0; k < 3; k++)
                e1[k] = b->v[b->ix[i + 1]].p[k] - b->v[b->ix[i]].p[k], e2[k] = b->v[b->ix[i + 2]].p[k] - b->v[b->ix[i]].p[k];
            cross3(fn, e1, e2);
            if (dot3(fn, nm) < 0) {
                uint16_t t = b->ix[i + 1];
                b->ix[i + 1] = b->ix[i + 2];
                b->ix[i + 2] = t;
            }
        }
    }
}

void s_wing(cbatch *b, float x, float y, float z0, float z1, float chord0, float chord1, float thick, int n,
            int axis, const float *alb, const float *uvr)
{
    /* an aerofoil-ish section: round at the leading edge (-x), thin at the trailing edge */
    float prof[12][2];
    int i, r, base = b->nv;
    n = n > 12 ? 12 : n;
    for (i = 0; i < n; i++) {
        float a = 2 * CG_PI * i / n, cx = cosf(a), sy = sinf(a);
        /* x along the chord in -0.5..0.5 (leading edge at -0.5), y the thickness, fuller at the front */
        float u = 0.5f * cx, th = (0.5f - u) * (1.2f - 0.9f * (u + 0.5f));
        prof[i][0] = -u;
        prof[i][1] = sy * th;
    }
    for (r = 0; r < 2; r++) {
        float zz = r ? z1 : z0, ch = r ? chord1 : chord0;
        for (i = 0; i <= n; i++) {
            float p[3], nm[3], px = x + prof[i % n][0] * ch, py = prof[i % n][1] * thick;
            float a = 2 * CG_PI * i / n;
            if (axis == 0)
                v3(p, px, y + py, zz), v3(nm, -cosf(a) * 0.4f, sinf(a), 0);
            else
                v3(p, px, zz, y + py), v3(nm, -cosf(a) * 0.4f, 0, sinf(a));
            norm3(nm);
            cv(b, p, nm, alb, lerpf(uvr[0], uvr[2], (float)r), lerpf(uvr[1], uvr[3], (float)i / n));
        }
    }
    for (i = 0; i < n; i++) {
        int a0 = base + i, a1 = base + n + 1 + i;
        if ((axis == 0) == (z1 > z0)) {
            ctri(b, a0, a1, a1 + 1);
            ctri(b, a0, a1 + 1, a0 + 1);
        } else {
            ctri(b, a0, a1 + 1, a1);
            ctri(b, a0, a0 + 1, a1 + 1);
        }
    }
    /* the tips: flat caps, fans from their middles (the section is slightly hollow by its leading edge: a fan from
     * its first point turned some triangles inward), each facing out along the span */
    for (r = 0; r < 2; r++) {
        float zz = r ? z1 : z0, nm[3] = { 0, 0, 0 }, uc = 0.5f * (uvr[0] + uvr[2]), vc = 0.5f * (uvr[1] + uvr[3]), mid[3] = { 0, 0, 0 };
        int first, centre, f0 = b->ni;
        nm[axis == 0 ? 2 : 1] = (zz == (z1 > z0 ? z1 : z0)) ? 1.0f : -1.0f;
        for (i = 0; i < n; i++) {
            float ch = r ? chord1 : chord0;
            mid[0] += (x + prof[i][0] * ch) / n, mid[1] += prof[i][1] * thick / n;
        }
        if (axis == 0)
            v3(mid, mid[0], y + mid[1], zz);
        else
            v3(mid, mid[0], zz, y + mid[1]);
        centre = cv(b, mid, nm, alb, uc, vc);
        first = b->nv;
        for (i = 0; i < n; i++) {
            float p[3], ch = r ? chord1 : chord0;
            if (axis == 0)
                v3(p, x + prof[i][0] * ch, y + prof[i][1] * thick, zz);
            else
                v3(p, x + prof[i][0] * ch, zz, y + prof[i][1] * thick);
            cv(b, p, nm, alb, uc, vc);
        }
        for (i = 0; i < n; i++)
            ctri(b, centre, first + i, first + (i + 1) % n);
        for (i = f0; i + 2 < b->ni; i += 3) {
            float e1[3], e2[3], fn[3];
            int k;
            for (k = 0; k < 3; k++)
                e1[k] = b->v[b->ix[i + 1]].p[k] - b->v[b->ix[i]].p[k], e2[k] = b->v[b->ix[i + 2]].p[k] - b->v[b->ix[i]].p[k];
            cross3(fn, e1, e2);
            if (dot3(fn, nm) < 0) {
                uint16_t t = b->ix[i + 1];
                b->ix[i + 1] = b->ix[i + 2];
                b->ix[i + 2] = t;
            }
        }
    }
}

void s_rod(cbatch *b, const float *a, const float *c, float r, int n, const float *alb, const float *uvr)
{
    float ax[3], u[3], w[3], t[3] = { 0, 1, 0 };
    int k, base = b->nv;
    for (k = 0; k < 3; k++)
        ax[k] = c[k] - a[k];
    norm3(ax);
    if (fabsf(ax[1]) > 0.9f)
        v3(t, 1, 0, 0);
    cross3(u, ax, t);
    norm3(u);
    cross3(w, ax, u);
    for (k = 0; k <= n; k++) {
        float an = 2 * CG_PI * k / n, nm[3], p[3];
        int j;
        for (j = 0; j < 3; j++)
            nm[j] = u[j] * cosf(an) + w[j] * sinf(an);
        for (j = 0; j < 3; j++)
            p[j] = a[j] + nm[j] * r;
        cv(b, p, nm, alb, lerpf(uvr[0], uvr[2], (float)k / n), uvr[3]);
        for (j = 0; j < 3; j++)
            p[j] = c[j] + nm[j] * r;
        cv(b, p, nm, alb, lerpf(uvr[0], uvr[2], (float)k / n), uvr[1]);
    }
    for (k = 0; k < n; k++) {
        int a0 = base + 2 * k;
        ctri(b, a0, a0 + 3, a0 + 1);
        ctri(b, a0, a0 + 2, a0 + 3);
    }
}
