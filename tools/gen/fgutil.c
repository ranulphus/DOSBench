/* fgutil.c - forestgen's small maths, noise, the generator and the meshes (fg.h). */
#include "fg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void cross3(float *r, const float *a, const float *b)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    r[0] = x, r[1] = y, r[2] = z;
}

float norm3(float *v)
{
    float l = sqrtf(dot3(v, v));
    if (l > 1e-12f)
        v[0] /= l, v[1] /= l, v[2] /= l;
    return l;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }

float smoothstepf(float e0, float e1, float x)
{
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float hashf(uint32_t a, uint32_t b)
{
    return (float)(hash32(a * 0x9E3779B1u ^ hash32(b + 0x632BE5ABu)) >> 8) / 16777216.0f;
}

static float lattice(int x, int y, int period, uint32_t seed)
{
    if (period > 0) {
        x %= period, y %= period;
        if (x < 0) x += period;
        if (y < 0) y += period;
    }
    return hashf((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u, seed);
}

float vnoise(float x, float y, int period, uint32_t seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy, a, b, c, d;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    a = lattice(ix, iy, period, seed), b = lattice(ix + 1, iy, period, seed);
    c = lattice(ix, iy + 1, period, seed), d = lattice(ix + 1, iy + 1, period, seed);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

float fbm(float x, float y, int octaves, int period, uint32_t seed)
{
    float s = 0, amp = 0.5f, tot = 0;
    int k;
    for (k = 0; k < octaves; k++) {
        s += vnoise(x, y, period, seed + (uint32_t)k * 1013u) * amp;
        tot += amp;
        x *= 2, y *= 2;
        if (period > 0)
            period *= 2;
        amp *= 0.5f;
    }
    return s / tot;
}

void worley(float x, float y, int period, uint32_t seed, float *f1, float *f2, uint32_t *id)
{
    worley_p(x, y, period, period, seed, f1, f2, id);
}

void worley_p(float x, float y, int perx, int pery, uint32_t seed, float *f1, float *f2, uint32_t *id)
{
    const int period = perx;
    int ix = (int)floorf(x), iy = (int)floorf(y), dx, dy;
    float b1 = 1e9f, b2 = 1e9f;
    uint32_t bid = 0;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int cx = ix + dx, cy = iy + dy, wx = cx, wy = cy;
            float px, py, d;
            uint32_t h;
            if (period > 0) {
                wx %= perx, wy %= pery;
                if (wx < 0) wx += perx;
                if (wy < 0) wy += pery;
            }
            h = hash32((uint32_t)wx * 0x8DA6B343u ^ (uint32_t)wy * 0xD8163841u ^ seed);
            px = (float)cx + (float)(h & 0xFFFF) / 65536.0f;
            py = (float)cy + (float)(h >> 16) / 65536.0f;
            d = sqrtf((px - x) * (px - x) + (py - y) * (py - y));
            if (d < b1) {
                b2 = b1, b1 = d, bid = h;
            } else if (d < b2)
                b2 = d;
        }
    *f1 = b1, *f2 = b2;
    if (id)
        *id = bid;
}

uint32_t rng_u32(rng *r)
{
    r->s = r->s * 1664525u + 1013904223u;
    return hash32(r->s);
}

float rng_f(rng *r) { return (float)(rng_u32(r) >> 8) / 16777216.0f; }
float rng_range(rng *r, float lo, float hi) { return lo + (hi - lo) * rng_f(r); }
int rng_int(rng *r, int n) { return n > 0 ? (int)(rng_u32(r) % (uint32_t)n) : 0; }

/* ---- Meshes --------------------------------------------------------------------------------------------- */
fmesh *meshes;
int nmeshes;
static int capmeshes;

fmesh *fm_new(int kind, int mat, int model, int flags, int chunk)
{
    fmesh *m;
    if (nmeshes == capmeshes) {
        capmeshes = capmeshes ? capmeshes * 2 : 256;
        meshes = (fmesh *)realloc(meshes, (size_t)capmeshes * sizeof *meshes);
    }
    m = &meshes[nmeshes++];
    memset(m, 0, sizeof *m);
    m->kind = kind, m->mat = mat, m->model = model, m->flags = flags, m->chunk = chunk;
    return m;
}

int fm_v(fmesh *m, const float *p, const float *n, uint32_t rgba, float u, float v)
{
    gf_vtx *o;
    if (m->nv == m->capv) {
        m->capv = m->capv ? m->capv * 2 : 1024;
        m->v = (gf_vtx *)realloc(m->v, (size_t)m->capv * sizeof *m->v);
    }
    if (m->nv >= 65535) {
        fprintf(stderr, "forestgen: a mesh past 65535 vertices (kind %d mat %d model %d)\n", m->kind, m->mat,
                m->model);
        exit(1);
    }
    o = &m->v[m->nv];
    memset(o, 0, sizeof *o);
    memcpy(o->pos, p, sizeof o->pos);
    memcpy(o->nrm, n, sizeof o->nrm);
    o->rgba[0] = (uint8_t)(rgba >> 24), o->rgba[1] = (uint8_t)(rgba >> 16);
    o->rgba[2] = (uint8_t)(rgba >> 8), o->rgba[3] = (uint8_t)rgba;
    o->uv[0] = u, o->uv[1] = v;
    return m->nv++;
}

void fm_aux(fmesh *m, int vi, float a0, float a1, float a2, float a3)
{
    m->v[vi].aux[0] = a0, m->v[vi].aux[1] = a1, m->v[vi].aux[2] = a2, m->v[vi].aux[3] = a3;
}

void fm_tri(fmesh *m, int a, int b, int c)
{
    if (m->ni + 3 > m->capi) {
        m->capi = m->capi ? m->capi * 2 : 3072;
        m->ix = (uint16_t *)realloc(m->ix, (size_t)m->capi * sizeof *m->ix);
    }
    m->ix[m->ni++] = (uint16_t)a, m->ix[m->ni++] = (uint16_t)b, m->ix[m->ni++] = (uint16_t)c;
}

void fm_quad(fmesh *m, int a, int b, int c, int d)
{
    fm_tri(m, a, b, c);
    fm_tri(m, a, c, d);
}
