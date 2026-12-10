/* fgpaint.c - GFORS's textures, painted by code (fg.h): the ground's details (grass, litter, moss, rock) and their
 * normal maps, the bark atlas (spruce, beech, birch, planks), the stone atlas (the chapel's dressed stone, the
 * wall's dry stone), the foliage atlas (sprays, leaves, fronds, tufts, flowers, far trees), the water's ripples,
 * the sky the water sees, the far forest's roof, a mote. Shapes are drawn with 4 x 4 samples a texel; the tiling
 * textures wrap at their edges. */
#include "fg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gimage images[GF_T_COUNT];
float fa_cells[GF_FA_COUNT][4];

/* ---- A canvas: RGBA floats and a height, drawn over (alpha) ------------------------------------------------ */
typedef struct cv {
    int w, h, wrap;
    float *c;                   /* RGBA */
    float *ht;                  /* height (normal maps) */
} cv;

static cv *cv_new(int w, int h, int wrap, float r, float g, float b, float a)
{
    cv *c = (cv *)calloc(1, sizeof *c);
    int k;
    c->w = w, c->h = h, c->wrap = wrap;
    c->c = (float *)malloc((size_t)w * h * 4 * sizeof(float));
    c->ht = (float *)calloc((size_t)w * h, sizeof(float));
    for (k = 0; k < w * h; k++)
        c->c[k * 4] = r, c->c[k * 4 + 1] = g, c->c[k * 4 + 2] = b, c->c[k * 4 + 3] = a;
    return c;
}

static void cv_free(cv *c)
{
    free(c->c);
    free(c->ht);
    free(c);
}

static int cv_at(const cv *c, int x, int y)
{
    if (c->wrap) {
        x %= c->w, y %= c->h;
        if (x < 0) x += c->w;
        if (y < 0) y += c->h;
    } else if (x < 0 || y < 0 || x >= c->w || y >= c->h)
        return -1;
    return y * c->w + x;
}

/* over: colour rgba at coverage cov; the height raised towards hv (hmode 0: none, 1: max, 2: add) */
static void cv_over(cv *c, int x, int y, const float *rgba, float cov, float hv, int hmode)
{
    int i = cv_at(c, x, y), k;
    float a = rgba[3] * cov, *p;
    if (i < 0 || a <= 0)
        return;
    p = &c->c[i * 4];
    for (k = 0; k < 3; k++)
        p[k] = p[k] * (1 - a) + rgba[k] * a;
    p[3] = p[3] + (1 - p[3]) * a;
    if (hmode == 1)
        c->ht[i] = c->ht[i] + (fmaxf(c->ht[i], hv) - c->ht[i]) * cov;
    else if (hmode == 2)
        c->ht[i] += hv * cov;
}

/* the polygon's coverage of texel (x, y): its winding number at 4 x 4 samples */
static int inside(const float *pts, int n, float px, float py)
{
    int i, j, w = 0;
    for (i = 0, j = n - 1; i < n; j = i++) {
        float xi = pts[i * 2], yi = pts[i * 2 + 1], xj = pts[j * 2], yj = pts[j * 2 + 1];
        if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi)
            w ^= 1;
    }
    return w;
}

static void cv_poly(cv *c, const float *pts, int n, const float *rgba, float hv, int hmode)
{
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int i, x, y;
    for (i = 0; i < n; i++) {
        x0 = fminf(x0, pts[i * 2]), x1 = fmaxf(x1, pts[i * 2]);
        y0 = fminf(y0, pts[i * 2 + 1]), y1 = fmaxf(y1, pts[i * 2 + 1]);
    }
    for (y = (int)floorf(y0); y <= (int)ceilf(y1); y++)
        for (x = (int)floorf(x0); x <= (int)ceilf(x1); x++) {
            int s = 0, sx, sy;
            for (sy = 0; sy < 4; sy++)
                for (sx = 0; sx < 4; sx++)
                    s += inside(pts, n, (float)x + (sx + 0.5f) / 4.0f, (float)y + (sy + 0.5f) / 4.0f);
            if (s)
                cv_over(c, x, y, rgba, (float)s / 16.0f, hv, hmode);
        }
}

static float *col4(float *o, float r, float g, float b, float a)
{
    o[0] = r, o[1] = g, o[2] = b, o[3] = a;
    return o;
}

/* a tapered, curved stroke: from (x0, y0) to (x1, y1) bending through (cx, cy) (a quadratic), width w0 at its
 * start and w1 at its end */
static void cv_stroke(cv *c, float x0, float y0, float cx, float cy, float x1, float y1, float w0, float w1,
                      const float *rgba, float hv, int hmode)
{
    float pts[2 * 2 * 13];
    int k, n = 12;
    for (k = 0; k <= n; k++) {
        float t = (float)k / n, u = 1 - t;
        float px = u * u * x0 + 2 * u * t * cx + t * t * x1, py = u * u * y0 + 2 * u * t * cy + t * t * y1;
        float dx = 2 * u * (cx - x0) + 2 * t * (x1 - cx), dy = 2 * u * (cy - y0) + 2 * t * (y1 - cy);
        float l = sqrtf(dx * dx + dy * dy), w = (w0 + (w1 - w0) * t) * 0.5f;
        if (l < 1e-6f)
            l = 1;
        pts[k * 2] = px - dy / l * w, pts[k * 2 + 1] = py + dx / l * w;
        pts[(2 * n + 1 - k) * 2] = px + dy / l * w, pts[(2 * n + 1 - k) * 2 + 1] = py - dx / l * w;
    }
    cv_poly(c, pts, 2 * (n + 1), rgba, hv, hmode);
}

static void cv_line(cv *c, float x0, float y0, float x1, float y1, float w, const float *rgba, float hv, int hmode)
{
    cv_stroke(c, x0, y0, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, x1, y1, w, w, rgba, hv, hmode);
}

static void cv_ellipse(cv *c, float cx, float cy, float rx, float ry, float ang, const float *rgba, float hv,
                       int hmode)
{
    float pts[2 * 24], ca = cosf(ang), sa = sinf(ang);
    int k;
    for (k = 0; k < 24; k++) {
        float a = (float)k / 24 * 2 * FG_PI, x = cosf(a) * rx, y = sinf(a) * ry;
        pts[k * 2] = cx + x * ca - y * sa, pts[k * 2 + 1] = cy + x * sa + y * ca;
    }
    cv_poly(c, pts, 24, rgba, hv, hmode);
}

/* A leaf from its base (bx, by) along angle ang: length len, width wid; shape: the width's profile (0 an oval
 * with a point, 1 a lance, 2 a triangle, broad near the base). Its two halves in slightly different shades, a
 * midrib, and side veins when veins. */
static void cv_leaf(cv *c, float bx, float by, float ang, float len, float wid, int shape, const float *rgba,
                    float shade, int veins, float hv)
{
    float pts[2 * 34], half[2 * 18], ca = cosf(ang), sa = sinf(ang), d[4];
    int k, n = 16;
    for (k = 0; k <= n; k++) {
        float t = (float)k / n, w;
        if (shape == 0)
            w = powf(sinf(FG_PI * t), 0.75f) * (1.0f - 0.25f * t);
        else if (shape == 1)
            w = powf(sinf(FG_PI * t), 1.2f);
        else
            w = t < 0.3f ? sinf(t / 0.3f * FG_PI * 0.5f) : (1 - t) / 0.7f;
        w *= wid * 0.5f;
        pts[k * 2] = bx + ca * len * t - sa * w, pts[k * 2 + 1] = by + sa * len * t + ca * w;
        pts[(2 * n + 1 - k) * 2] = bx + ca * len * t + sa * w, pts[(2 * n + 1 - k) * 2 + 1] = by + sa * len * t - ca * w;
        half[k * 2] = pts[k * 2], half[k * 2 + 1] = pts[k * 2 + 1];
    }
    cv_poly(c, pts, 2 * (n + 1), rgba, hv, 1);
    col4(d, rgba[0] * shade, rgba[1] * shade, rgba[2] * shade, rgba[3]);
    half[(n + 1) * 2] = bx + ca * len, half[(n + 1) * 2 + 1] = by + sa * len;     /* the midrib's side */
    cv_poly(c, half, n + 1, d, hv, 0);
    col4(d, fminf(1, rgba[0] * 1.25f + 0.05f), fminf(1, rgba[1] * 1.2f + 0.05f), fminf(1, rgba[2] * 1.15f), 0.55f);
    cv_line(c, bx, by, bx + ca * len * 0.92f, by + sa * len * 0.92f, fmaxf(0.7f, wid * 0.05f), d, hv, 0);
    if (veins)
        for (k = 1; k <= 6; k++) {
            float t = 0.12f + 0.13f * k, px = bx + ca * len * t, py = by + sa * len * t, s;
            float w = wid * 0.42f * (shape == 2 ? (t < 0.3f ? 1 : (1 - t) / 0.7f) : sinf(FG_PI * t));
            col4(d, d[0], d[1], d[2], 0.3f);
            for (s = -1; s <= 1; s += 2)
                cv_line(c, px, py, px + ca * len * 0.12f - sa * w * s, py + sa * len * 0.12f + ca * w * s, 0.7f, d, 0,
                        0);
        }
}

/* ---- Out to an image ------------------------------------------------------------------------------------ */
static uint8_t u8(float v)
{
    v = v * 255.0f + 0.5f;
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

static void to_image(int t, const cv *c, int bpp, int flags)
{
    gimage *im = &images[t];
    int k, n = c->w * c->h;
    im->w = c->w, im->h = c->h, im->bpp = bpp, im->flags = flags;
    im->px = (uint8_t *)malloc((size_t)n * bpp);
    for (k = 0; k < n; k++) {
        int j;
        for (j = 0; j < bpp; j++)
            im->px[k * bpp + j] = u8(c->c[k * 4 + j]);
    }
}

/* A normal map from the canvas's height: strength s (height units a texel); wraps when the canvas does. Tangent
 * space (x along u, y along v, z out) as RGB; or, for the ground's and the water's, laid flat in the world (x along u,
 * up, z along v: the programs add it to a surface's normal without a swizzle). */
static void to_normals_as(int t, const cv *c, float s, int flat);
static void to_normals(int t, const cv *c, float s) { to_normals_as(t, c, s, 0); }
static void to_normals_as(int t, const cv *c, float s, int flat)
{
    gimage *im = &images[t];
    int x, y;
    im->w = c->w, im->h = c->h, im->bpp = 3, im->flags = GF_IMG_MIPMAP | GF_IMG_NORMAL;
    im->px = (uint8_t *)malloc((size_t)c->w * c->h * 3);
    for (y = 0; y < c->h; y++)
        for (x = 0; x < c->w; x++) {
            int l = cv_at(c, x - 1, y), r = cv_at(c, x + 1, y), u = cv_at(c, x, y - 1), d = cv_at(c, x, y + 1);
            float n[3], hl, hr, hu, hd;
            hl = c->ht[l < 0 ? y * c->w + x : l], hr = c->ht[r < 0 ? y * c->w + x : r];
            hu = c->ht[u < 0 ? y * c->w + x : u], hd = c->ht[d < 0 ? y * c->w + x : d];
            n[0] = -(hr - hl) * 0.5f * s, n[1] = -(hd - hu) * 0.5f * s, n[2] = 1.0f;
            norm3(n);
            im->px[(y * c->w + x) * 3] = u8(0.5f + 0.5f * n[0]);
            im->px[(y * c->w + x) * 3 + 1] = u8(0.5f + 0.5f * n[flat ? 2 : 1]);
            im->px[(y * c->w + x) * 3 + 2] = u8(0.5f + 0.5f * n[flat ? 1 : 2]);
        }
}

/* RGB spread into the transparent texels (rows of passes from their opaque neighbours), so that filtering a cut-out's
 * edge blends towards its own colours, not black */
static void dilate(cv *c, int passes)
{
    float *tmp = (float *)malloc((size_t)c->w * c->h * 4 * sizeof(float));
    int p, x, y;
    for (p = 0; p < passes; p++) {
        memcpy(tmp, c->c, (size_t)c->w * c->h * 4 * sizeof(float));
        for (y = 0; y < c->h; y++)
            for (x = 0; x < c->w; x++) {
                float s[3] = { 0, 0, 0 }, wsum = 0;
                int dx, dy, i = y * c->w + x;
                if (tmp[i * 4 + 3] >= 0.5f)
                    continue;
                for (dy = -1; dy <= 1; dy++)
                    for (dx = -1; dx <= 1; dx++) {
                        int j = cv_at(c, x + dx, y + dy);
                        float w;
                        if (j < 0)
                            continue;
                        w = tmp[j * 4 + 3] + (p > 0 && tmp[j * 4 + 3] < 0.5f ? 0.02f : 0);
                        s[0] += tmp[j * 4] * w, s[1] += tmp[j * 4 + 1] * w, s[2] += tmp[j * 4 + 2] * w;
                        wsum += w;
                    }
                if (wsum > 0.05f && tmp[i * 4 + 3] < 0.02f)
                    c->c[i * 4] = s[0] / wsum, c->c[i * 4 + 1] = s[1] / wsum, c->c[i * 4 + 2] = s[2] / wsum;
            }
    }
    free(tmp);
}

/* ---- The ground's details ------------------------------------------------------------------------------- */
static void paint_grass(void)
{
    cv *c = cv_new(512, 512, 1, 0.16f, 0.21f, 0.07f, 1);
    rng r = { 101 };
    float k4[4];
    int k, x, y;
    for (y = 0; y < 512; y++)                   /* the soil and thatch between, mottled */
        for (x = 0; x < 512; x++) {
            float n = fbm(x / 32.0f, y / 32.0f, 4, 16, 7), *p = &c->c[(y * 512 + x) * 4];
            p[0] = 0.07f + 0.08f * n, p[1] = 0.11f + 0.10f * n, p[2] = 0.04f + 0.03f * n;
            c->ht[y * 512 + x] = n * 0.5f;
        }
    for (k = 0; k < 15000; k++) {               /* blades, from above at a slant: mostly up the image */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, len = rng_range(&r, 7, 22);
        float a = -FG_PI * 0.5f + rng_range(&r, -0.9f, 0.9f), g = rng_f(&r), patch = fbm(x0 / 64, y0 / 64, 2, 8, 3);
        float bend = rng_range(&r, -0.4f, 0.4f);
        float x1 = x0 + cosf(a) * len, y1 = y0 + sinf(a) * len, cx = (x0 + x1) * 0.5f - sinf(a) * len * bend * 0.3f,
              cy = (y0 + y1) * 0.5f + cosf(a) * len * bend * 0.3f;
        if (g < 0.08f)                          /* a dry one */
            col4(k4, 0.55f, 0.52f, 0.28f, 1);
        else
            col4(k4, 0.24f + 0.22f * g + 0.10f * patch, 0.40f + 0.24f * g + 0.06f * patch, 0.09f + 0.08f * g, 1);
        cv_stroke(c, x0, y0, cx, cy, x1, y1, rng_range(&r, 1.2f, 2.0f), 0.3f, k4, 1.0f, 1);
    }
    for (k = 0; k < 900; k++) {                 /* dew: tiny bright points */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512;
        cv_ellipse(c, x0, y0, 0.7f, 0.7f, 0, col4(k4, 0.85f, 0.92f, 0.85f, 0.6f), 0, 0);
    }
    to_image(GF_T_GRASS, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    cv_free(c);
}

static void paint_litter(cv **height_out)
{
    cv *c = cv_new(512, 512, 1, 0.14f, 0.10f, 0.06f, 1);
    rng r = { 202 };
    float k4[4];
    int k, x, y;
    static const float leafc[6][3] = { { 0.52f, 0.32f, 0.13f }, { 0.60f, 0.36f, 0.14f }, { 0.40f, 0.25f, 0.11f },
                                       { 0.62f, 0.48f, 0.26f }, { 0.33f, 0.21f, 0.11f }, { 0.55f, 0.42f, 0.20f } };
    for (y = 0; y < 512; y++)
        for (x = 0; x < 512; x++) {
            float n = fbm(x / 32.0f, y / 32.0f, 4, 16, 11), *p = &c->c[(y * 512 + x) * 4];
            p[0] = 0.07f + 0.07f * n, p[1] = 0.05f + 0.045f * n, p[2] = 0.03f + 0.025f * n;
        }
    for (k = 0; k < 1800; k++) {                /* needles and bits under the leaves */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, a = rng_f(&r) * 2 * FG_PI, l = rng_range(&r, 6, 14);
        float g = rng_f(&r);
        cv_line(c, x0, y0, x0 + cosf(a) * l, y0 + sinf(a) * l, 1.1f,
                col4(k4, 0.40f + 0.2f * g, 0.27f + 0.12f * g, 0.14f + 0.06f * g, 1), 0.3f, 1);
    }
    for (k = 0; k < 900; k++) {                 /* fallen leaves, each over the last */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, a = rng_f(&r) * 2 * FG_PI, len = rng_range(&r, 14, 30);
        const float *lc = leafc[rng_int(&r, 6)];
        float v = rng_range(&r, 0.8f, 1.15f), hv = 0.4f + k / 900.0f;
        cv_leaf(c, x0, y0, a, len, len * rng_range(&r, 0.5f, 0.65f), 0,
                col4(k4, lc[0] * v, lc[1] * v, lc[2] * v, 1), 0.85f, 1, hv);
    }
    for (k = 0; k < 2600; k++) {                /* needles over them, thin and sharp */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, a = rng_f(&r) * 2 * FG_PI, l = rng_range(&r, 7, 15);
        float g = rng_f(&r);
        cv_line(c, x0, y0, x0 + cosf(a) * l, y0 + sinf(a) * l, 0.9f,
                col4(k4, 0.46f + 0.2f * g, 0.31f + 0.12f * g, 0.16f + 0.06f * g, 1), 1.4f, 1);
    }
    for (k = 0; k < 70; k++) {                  /* small stones, lit from the top left */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, rx = rng_range(&r, 3, 9), ry = rx * rng_range(&r, 0.6f, 0.9f);
        float a = rng_f(&r) * FG_PI, t = rng_range(&r, 0.8f, 1.15f);
        cv_ellipse(c, x0 + 1.5f, y0 + 1.5f, rx, ry, a, col4(k4, 0.05f, 0.04f, 0.03f, 0.7f), 0, 0);
        cv_ellipse(c, x0, y0, rx, ry, a, col4(k4, 0.40f * t, 0.39f * t, 0.36f * t, 1), 2.2f, 1);
        cv_ellipse(c, x0 - rx * 0.3f, y0 - ry * 0.3f, rx * 0.45f, ry * 0.4f, a, col4(k4, 0.55f * t, 0.54f * t, 0.5f * t, 0.6f), 0, 0);
    }
    for (k = 0; k < 8; k++) {                   /* roots snaking through */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, a = rng_f(&r) * 2 * FG_PI, l = rng_range(&r, 80, 200);
        float x1 = x0 + cosf(a) * l, y1 = y0 + sinf(a) * l;
        cv_stroke(c, x0, y0, (x0 + x1) / 2 + rng_range(&r, -40, 40), (y0 + y1) / 2 + rng_range(&r, -40, 40), x1, y1, 7,
                  2, col4(k4, 0.26f, 0.19f, 0.13f, 1), 2.5f, 1);
    }
    for (k = 0; k < 10; k++) {                  /* moss patches */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, rad = rng_range(&r, 14, 34);
        int j;
        for (j = 0; j < 60; j++) {
            float a = rng_f(&r) * 2 * FG_PI, d = sqrtf(rng_f(&r)) * rad, g = rng_f(&r);
            cv_ellipse(c, x0 + cosf(a) * d, y0 + sinf(a) * d, rng_range(&r, 2, 5), rng_range(&r, 2, 4), 0,
                       col4(k4, 0.16f + 0.12f * g, 0.30f + 0.14f * g, 0.07f + 0.04f * g, 1), 1.0f, 1);
        }
    }
    for (k = 0; k < 40; k++) {                  /* twigs */
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, a = rng_f(&r) * 2 * FG_PI, l = rng_range(&r, 20, 60);
        float x1 = x0 + cosf(a) * l, y1 = y0 + sinf(a) * l;
        cv_stroke(c, x0, y0, (x0 + x1) / 2 + rng_range(&r, -6, 6), (y0 + y1) / 2 + rng_range(&r, -6, 6), x1, y1, 2.6f,
                  1.2f, col4(k4, 0.24f, 0.17f, 0.11f, 1), 1.8f, 1);
    }
    to_image(GF_T_LITTER, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    *height_out = c;
}

static void paint_moss(void)
{
    cv *c = cv_new(512, 512, 1, 0, 0, 0, 1);
    int x, y;
    for (y = 0; y < 512; y++)
        for (x = 0; x < 512; x++) {
            float f1, f2, n = fbm(x / 8.0f, y / 8.0f, 3, 64, 31), m = fbm(x / 64.0f, y / 64.0f, 3, 8, 32), dome, *p;
            uint32_t id;
            worley(x * 23 / 512.0f, y * 23 / 512.0f, 23, 33, &f1, &f2, &id);
            dome = clampf(1.0f - f1 * 1.1f, 0, 1);
            dome = sqrtf(dome);
            p = &c->c[(y * 512 + x) * 4];
            p[0] = (0.17f + 0.16f * n + 0.08f * m) * (0.55f + 0.5f * dome) + 0.04f * (float)(id & 3) / 3.0f;
            p[1] = (0.30f + 0.22f * n + 0.08f * m) * (0.6f + 0.45f * dome);
            p[2] = (0.06f + 0.05f * n) * (0.6f + 0.4f * dome);
            if (n > 0.72f)                      /* the bright tips */
                p[0] += 0.12f, p[1] += 0.12f, p[2] += 0.02f;
        }
    to_image(GF_T_MOSS, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    cv_free(c);
}

static void paint_rock(void)
{
    cv *c = cv_new(512, 512, 1, 0, 0, 0, 1);
    int x, y;
    for (y = 0; y < 512; y++)
        for (x = 0; x < 512; x++) {
            float n = fbm(x * 11 / 512.0f, y * 11 / 512.0f, 5, 11, 41), m = fbm(x / 128.0f, y / 128.0f, 3, 4, 42);
            float g = fbm(x * 85 / 512.0f, y * 85 / 512.0f, 2, 85, 43), f1, f2, crack, lich, *p;
            worley(x * 6 / 512.0f + (fbm(x * 8 / 512.0f, y * 8 / 512.0f, 3, 8, 46) - 0.5f) * 1.2f,
                   y * 6 / 512.0f + (fbm(x * 8 / 512.0f + 3, y * 8 / 512.0f, 3, 8, 47) - 0.5f) * 1.2f, 6, 44, &f1, &f2, NULL);
            crack = smoothstepf(0.0f, 0.035f, f2 - f1);
            crack = lerpf(1.0f, crack, smoothstepf(0.45f, 0.6f, fbm(x * 4 / 512.0f, y * 4 / 512.0f, 3, 4, 48)));
            lich = smoothstepf(0.62f, 0.70f, fbm(x * 26 / 512.0f, y * 26 / 512.0f, 3, 26, 45));
            p = &c->c[(y * 512 + x) * 4];
            p[0] = (0.44f + 0.22f * (n - 0.5f) * 2 + 0.08f * m + 0.10f * g) * (0.45f + 0.55f * crack);
            p[1] = (0.44f + 0.20f * (n - 0.5f) * 2 + 0.05f * m + 0.10f * g) * (0.45f + 0.55f * crack);
            p[2] = (0.41f + 0.18f * (n - 0.5f) * 2 + 0.02f * m + 0.10f * g) * (0.47f + 0.53f * crack);
            p[0] = lerpf(p[0], 0.62f, lich * 0.55f), p[1] = lerpf(p[1], 0.64f, lich * 0.55f);
            p[2] = lerpf(p[2], 0.50f, lich * 0.55f);
            c->ht[y * 512 + x] = n * 6.0f + g * 1.2f + crack * 2.0f;
        }
    to_image(GF_T_ROCK, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    to_normals(GF_T_ROCK_N, c, 1.6f);
    cv_free(c);
}

/* ---- Bark: four columns of 256 x 512 (u round the trunk, v along it: tiling both ways in its column) ---------- */
static void paint_bark(void)
{
    cv *c = cv_new(1024, 512, 1, 0, 0, 0, 1);
    rng r = { 303 };
    float k4[4];
    int x, y, k;
    /* spruce: small scaly plates, warped, grey-brown with rusty flakes, thin dark fissures (tiling: a lattice of
     * 16 x 16 cells over the 256 x 512 column, and the warp of the same period) */
    for (y = 0; y < 512; y++)
        for (x = 0; x < 256; x++) {
            float u = x * 16 / 256.0f, v = y * 16 / 512.0f, f1, f2, *p = &c->c[(y * 1024 + x) * 4], edge, dome;
            float n = fbm(u, v, 4, 16, 51), wu = (fbm(u * 0.5f, v * 0.5f, 3, 8, 53) - 0.5f) * 1.6f;
            float wv = (fbm(u * 0.5f + 5, v * 0.5f, 3, 8, 54) - 0.5f) * 1.6f, rust;
            uint32_t id;
            worley(u + wu, v + wv, 16, 52, &f1, &f2, &id);
            edge = smoothstepf(0.0f, 0.10f, f2 - f1);
            dome = clampf(1 - f1 * 0.9f, 0, 1);
            rust = (float)(id & 255) / 255.0f;
            {
                float g = 0.62f + 0.38f * dome + 0.25f * (n - 0.5f);
                p[0] = (0.30f + 0.12f * rust) * g * (0.25f + 0.75f * edge);
                p[1] = (0.25f + 0.05f * rust) * g * (0.25f + 0.75f * edge);
                p[2] = (0.21f + 0.02f * rust) * g * (0.28f + 0.72f * edge);
                c->ht[y * 1024 + x] = edge * 2.0f + dome * 1.5f + n * 1.0f;
            }
        }
    /* beech: smooth blue-grey, mottled, faint rings */
    for (y = 0; y < 512; y++)
        for (x = 0; x < 256; x++) {
            float n = fbm(x * 8 / 256.0f, y * 8 / 512.0f, 4, 8, 61), m = fbm(x * 21 / 256.0f, y * 21 / 512.0f, 3, 21, 62);
            float ring = 0.5f + 0.5f * sinf(y * 2 * FG_PI * 9 / 512.0f + 3.0f * fbm(x * 6 / 256.0f, y * 6 / 512.0f, 2, 6, 63));
            float alg = smoothstepf(0.55f, 0.75f, fbm(x * 5 / 256.0f, y * 5 / 512.0f, 3, 5, 64)), *p = &c->c[(y * 1024 + 256 + x) * 4];
            p[0] = 0.36f + 0.12f * n + 0.06f * m - 0.04f * ring;
            p[1] = 0.37f + 0.11f * n + 0.06f * m - 0.04f * ring;
            p[2] = 0.36f + 0.09f * n + 0.05f * m - 0.03f * ring;
            p[0] = lerpf(p[0], 0.36f, alg * 0.5f), p[1] = lerpf(p[1], 0.45f, alg * 0.5f), p[2] = lerpf(p[2], 0.30f, alg * 0.5f);
            c->ht[y * 1024 + 256 + x] = m * 0.6f + ring * 0.3f;
        }
    /* birch: white, black lenticels across, dark patches */
    for (y = 0; y < 512; y++)
        for (x = 0; x < 256; x++) {
            float n = fbm(x * 11 / 256.0f, y * 11 / 512.0f, 4, 11, 71), d = fbm(x * 7 / 256.0f, y * 14 / 512.0f, 3, 7, 72);
            float *p = &c->c[(y * 1024 + 512 + x) * 4];
            float dark = smoothstepf(0.66f, 0.72f, d);
            p[0] = 0.86f - 0.10f * n, p[1] = 0.85f - 0.10f * n, p[2] = 0.80f - 0.10f * n;
            p[0] = lerpf(p[0], 0.12f, dark), p[1] = lerpf(p[1], 0.11f, dark), p[2] = lerpf(p[2], 0.10f, dark);
            c->ht[y * 1024 + 512 + x] = n * 0.4f - dark * 1.5f;
        }
    for (k = 0; k < 260; k++) {
        float x0 = rng_f(&r) * 256, y0 = rng_f(&r) * 512, l = rng_range(&r, 8, 36), w = rng_range(&r, 1.4f, 3.2f);
        int rep;
        for (rep = -1; rep <= 1; rep++) {       /* (drawn at the column's other side too: it wraps round) */
            float xs = x0 + rep * 256.0f;
            float pts[8];
            pts[0] = 512 + xs - l / 2, pts[1] = y0, pts[2] = 512 + xs + l / 2, pts[3] = y0 - w * 0.3f;
            pts[4] = 512 + xs + l / 2, pts[5] = y0 + w * 0.4f, pts[6] = 512 + xs - l / 2, pts[7] = y0 + w;
            {
                int i, ok = 1;
                for (i = 0; i < 4; i++)
                    if (pts[i * 2] < 512 - 4 || pts[i * 2] > 768 + 4)
                        ok = 0;
                if (ok || rep == 0) {
                    float q[8];
                    for (i = 0; i < 4; i++)     /* clamp into the column: no drawing into the planks */
                        q[i * 2] = clampf(pts[i * 2], 512, 767.99f), q[i * 2 + 1] = pts[i * 2 + 1];
                    cv_poly(c, q, 4, col4(k4, 0.10f, 0.09f, 0.09f, 0.92f), -1.2f, 2);
                }
            }
        }
    }
    /* planks: weathered grey-brown wood, grain along v, seams every 64 texels across */
    for (y = 0; y < 512; y++)
        for (x = 0; x < 256; x++) {
            int plank = x / 64;
            float g = fbm((x % 64) / 3.0f + plank * 7.0f, y * 6 / 512.0f, 3, 6, 81), n = fbm(x * 13 / 256.0f, y * 13 / 512.0f, 3, 13, 82);
            float seam = smoothstepf(0.0f, 2.5f, (float)(x % 64)) * smoothstepf(0.0f, 2.5f, (float)(63 - x % 64));
            float t = 0.9f + 0.2f * hashf((uint32_t)plank, 83), *p = &c->c[(y * 1024 + 768 + x) * 4];
            float grain = 0.5f + 0.5f * sinf(((x % 64) + 6.0f * g) * 1.7f);
            p[0] = (0.40f + 0.10f * n + 0.06f * grain) * t * (0.4f + 0.6f * seam);
            p[1] = (0.34f + 0.08f * n + 0.05f * grain) * t * (0.4f + 0.6f * seam);
            p[2] = (0.27f + 0.06f * n + 0.04f * grain) * t * (0.42f + 0.58f * seam);
            c->ht[y * 1024 + 768 + x] = seam * 2.0f + grain * 0.4f;
        }
    to_image(GF_T_BARK, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    to_normals(GF_T_BARK_N, c, 1.4f);
    cv_free(c);
}

/* ---- Stone: the chapel's dressed blocks (left 512) and the wall's dry stone (right 512), each its own texture -- */
static void paint_stone(void)
{
    cv *c = cv_new(1024, 512, 1, 0.40f, 0.38f, 0.34f, 1);
    rng r = { 404 };
    float k4[4];
    int x, y, row = 0;
    float yb = 0;
    /* the chapel's rubble walling: irregular stones in rough courses, big and small mixed, in a pale lime mortar;
     * each stone its own shade (grey, buff, a few rusty), its face domed, chipped at the edges (a 2 m square) */
    for (y = 0; y < 512; y++)
        for (x = 0; x < 512; x++) {
            float u = x / 512.0f, v = y / 512.0f, f1, f2, g1, g2, edge, dome, n, g, mix, t, hue, *p;
            uint32_t id, id2, use;
            worley_p(u * 4 + (fbm(u * 8, v * 8, 2, 8, 401) - 0.5f) * 0.4f, v * 7, 4, 7, 402, &f1, &f2, &id);
            worley_p(u * 7 + (fbm(u * 8 + 3, v * 8, 2, 8, 403) - 0.5f) * 0.5f, v * 12, 7, 12, 404, &g1, &g2, &id2);
            mix = smoothstepf(0.55f, 0.62f, fbm(u * 4, v * 4, 3, 4, 405));       /* smaller infill stones here */
            edge = mix > 0.5f ? g2 - g1 : f2 - f1;
            dome = mix > 0.5f ? clampf(1 - g1 * 1.2f, 0, 1) : clampf(1 - f1 * 1.1f, 0, 1);
            use = mix > 0.5f ? id2 : id;
            n = fbm(u * 64, v * 64, 3, 64, 406), g = fbm(u * 170, v * 170, 2, 170, 407);
            p = &c->c[(y * 1024 + x) * 4];
            if (edge < 0.06f + 0.04f * n) {     /* mortar, a little recessed, near the stones' own tone */
                p[0] = 0.42f + 0.05f * n, p[1] = 0.41f + 0.05f * n, p[2] = 0.37f + 0.04f * n;
                c->ht[y * 1024 + x] = -1.0f + n;
                continue;
            }
            t = 0.86f + 0.22f * (float)(use & 255) / 255.0f, hue = (float)((use >> 8) & 255) / 255.0f;
            {                                   /* each stone a shade of one weathered grey-buff */
                static const float pal[5][3] = { { 0.40f, 0.39f, 0.37f }, { 0.43f, 0.41f, 0.37f }, { 0.38f, 0.37f, 0.35f },
                                                 { 0.45f, 0.42f, 0.36f }, { 0.36f, 0.35f, 0.33f } };
                const float *pc = pal[(use >> 16) % 5];
                p[0] = (pc[0] + 0.03f * hue + 0.12f * n + 0.06f * g) * t;
                p[1] = (pc[1] + 0.02f * hue + 0.11f * n + 0.06f * g) * t;
                p[2] = (pc[2] + 0.10f * n + 0.06f * g) * t;
            }
            {                                   /* lichen: pale grey-green and orange crusts */
                float li = smoothstepf(0.6f, 0.68f, fbm(u * 10, v * 10, 4, 10, 408)), lo = smoothstepf(0.68f, 0.74f, fbm(u * 14, v * 14, 3, 14, 409));
                p[0] = lerpf(p[0], 0.58f, li * 0.35f), p[1] = lerpf(p[1], 0.60f, li * 0.35f), p[2] = lerpf(p[2], 0.50f, li * 0.35f);
                p[0] = lerpf(p[0], 0.70f, lo * 0.45f), p[1] = lerpf(p[1], 0.48f, lo * 0.45f), p[2] = lerpf(p[2], 0.20f, lo * 0.45f);
            }
            p[0] *= 0.9f + 0.1f * smoothstepf(0.06f, 0.2f, edge), p[1] *= 0.9f + 0.1f * smoothstepf(0.06f, 0.2f, edge);
            p[2] *= 0.9f + 0.1f * smoothstepf(0.06f, 0.2f, edge);
            c->ht[y * 1024 + x] = 2.4f * sqrtf(dome) + 1.2f * smoothstepf(0.07f, 0.16f, edge) + 0.8f * n + 0.25f * g;
        }
    (void)k4, (void)r, (void)row, (void)yb;
    /* dry stone: flat stones in rough courses, dark gaps */
    for (y = 0; y < 512; y++)
        for (x = 512; x < 1024; x++) {
            float *p = &c->c[(y * 1024 + x) * 4];
            p[0] = 0.06f, p[1] = 0.06f, p[2] = 0.05f;
            c->ht[y * 1024 + x] = -1.0f;
        }
    {
        float yy = 0;
        while (yy < 512) {
            float hh = rng_range(&r, 18, 34), xx = rng_range(&r, -40, 0);
            while (xx < 512) {
                float w = rng_range(&r, 40, 120), t = rng_range(&r, 0.75f, 1.15f), hue = rng_f(&r);
                float cx = xx + w / 2, cy = yy + hh / 2 + rng_range(&r, -3, 3), ang = rng_range(&r, -0.12f, 0.12f);
                int rep;
                col4(k4, (0.54f + 0.10f * hue) * t, (0.53f + 0.06f * hue) * t, (0.49f + 0.03f * hue) * t, 1);
                for (rep = -1; rep <= 1; rep++) {
                    float sx = cx + rep * 512.0f, pts[2 * 16];
                    int k, ok = 1;
                    for (k = 0; k < 16; k++) {
                        float a = (float)k / 16 * 2 * FG_PI, ca = cosf(a), sa = sinf(a);
                        float rr = 1.0f - 0.12f * hashf((uint32_t)k, (uint32_t)(cx * 7 + cy));
                        /* rounder ends, flat tops: a superellipse */
                        float px = (ca >= 0 ? 1 : -1) * powf(fabsf(ca), 0.6f) * (w / 2 - 2) * rr;
                        float py = (sa >= 0 ? 1 : -1) * powf(fabsf(sa), 0.4f) * (hh / 2 - 1.5f) * rr;
                        pts[k * 2] = 512 + sx + px * cosf(ang) - py * sinf(ang);
                        pts[k * 2 + 1] = cy + px * sinf(ang) + py * cosf(ang);
                    }
                    for (k = 0; k < 16; k++)
                        if (pts[k * 2] < 512 || pts[k * 2] >= 1024)
                            ok = 0;
                    if (ok)
                        cv_poly(c, pts, 16, k4, 2.0f, 1);
                    else {                      /* across the edge: drawn into the cell only, the rest wraps */
                        float q[2 * 16];
                        for (k = 0; k < 16; k++)
                            q[k * 2] = clampf(pts[k * 2], 512, 1023.99f), q[k * 2 + 1] = pts[k * 2 + 1];
                        if (pts[0] > 512 - 60 && pts[0] < 1024 + 60)
                            cv_poly(c, q, 16, k4, 2.0f, 1);
                    }
                }
                xx += w + rng_range(&r, 1, 5);
            }
            yy += hh + rng_range(&r, 1, 4);
        }
        for (y = 0; y < 512; y++)               /* grain on the stones, and their rounded faces in the height */
            for (x = 512; x < 1024; x++) {
                float n = fbm((x - 512) * 51 / 512.0f, y * 51 / 512.0f, 3, 51, 95), *p = &c->c[(y * 1024 + x) * 4];
                p[0] *= 0.85f + 0.3f * n, p[1] *= 0.85f + 0.3f * n, p[2] *= 0.85f + 0.3f * n;
                c->ht[y * 1024 + x] += n * 0.8f;
            }
    }
    {                                           /* the two halves, each its own tiling texture */
        cv *h = cv_new(512, 512, 1, 0, 0, 0, 1);
        int half;
        for (half = 0; half < 2; half++) {
            for (y = 0; y < 512; y++)
                for (x = 0; x < 512; x++) {
                    memcpy(&h->c[(y * 512 + x) * 4], &c->c[(y * 1024 + half * 512 + x) * 4], 4 * sizeof(float));
                    h->ht[y * 512 + x] = c->ht[y * 1024 + half * 512 + x];
                }
            to_image(half ? GF_T_DRY : GF_T_STONE, h, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
            to_normals(half ? GF_T_DRY_N : GF_T_STONE_N, h, half ? 1.0f : 0.55f);
        }
        cv_free(h);
    }
    cv_free(c);
}

/* ---- Foliage: a 4 x 4 atlas of 256 x 256 cells -------------------------------------------------------------- */
static void cell_of(int k, int cx, int cy)
{
    fa_cells[k][0] = (cx * 256 + 1.5f) / 1024.0f, fa_cells[k][1] = (cy * 256 + 1.5f) / 1024.0f;
    fa_cells[k][2] = (cx * 256 + 254.5f) / 1024.0f, fa_cells[k][3] = (cy * 256 + 254.5f) / 1024.0f;
}

/* a spruce spray: the twig along the cell's middle from its left (the branch's base) to its right (its tip) */
static void spray(cv *c, int ox, int oy, rng *r)
{
    float k4[4];
    int k, s;
    cv_stroke(c, ox + 4, oy + 128, ox + 128, oy + 124, ox + 250, oy + 130, 5, 1.5f, col4(k4, 0.25f, 0.17f, 0.11f, 1),
              1, 1);
    for (s = 0; s < 11; s++) {                  /* side twiglets, alternating */
        float t = 0.06f + 0.08f * s, bx = ox + 4 + 246 * t, by = oy + 128, side = (s & 1) ? 1.0f : -1.0f;
        float l = 120 * (1 - t * 0.7f), tx = bx + l * 0.7f, ty = by + side * l * 0.55f;
        int n;
        cv_stroke(c, bx, by, bx + l * 0.3f, by + side * l * 0.45f, tx, ty, 2.5f, 1, col4(k4, 0.27f, 0.19f, 0.12f, 1),
                  1, 1);
        for (n = 0; n < 40; n++) {
            float u = (float)n / 40, px = bx + (tx - bx) * u, py = by + (ty - by) * u;
            float nl = 17 * (1 - u * 0.45f) + rng_range(r, -2, 2), a = atan2f(ty - by, tx - bx);
            float g = rng_f(r), young = u > 0.75f ? 1.0f : 0.0f;
            col4(k4, 0.10f + 0.06f * g + 0.14f * young, 0.22f + 0.08f * g + 0.17f * young, 0.13f + 0.04f * g + 0.04f * young,
                 1);
            for (k = -1; k <= 1; k += 2) {
                float na = a + k * rng_range(r, 0.7f, 1.2f);
                cv_line(c, px, py, px + cosf(na) * nl, py + sinf(na) * nl, 1.6f, k4, 1, 1);
            }
        }
    }
    for (k = 0; k < 150; k++) {                 /* needles on the main twig */
        float u = (float)k / 150, px = ox + 4 + 246 * u, py = oy + 128 + 4 * sinf(u * 3), g = rng_f(r);
        float nl = 28 * (1 - u * 0.5f) + rng_range(r, -3, 3), young = u > 0.8f ? 1.0f : 0.0f;
        int sd;
        col4(k4, 0.11f + 0.06f * g + 0.14f * young, 0.24f + 0.08f * g + 0.18f * young, 0.14f + 0.04f * g + 0.04f * young, 1);
        for (sd = -1; sd <= 1; sd += 2) {
            float na = sd * rng_range(r, 0.6f, 1.3f);
            cv_line(c, px, py, px + cosf(na) * nl, py + sinf(na) * nl, 1.8f, k4, 1, 1);
        }
    }
}

static void broadleaf(cv *c, int ox, int oy, rng *r, int birch)
{
    float k4[4];
    int k, n = birch ? 34 : 22;
    /* twigs from the bottom middle */
    for (k = 0; k < 5; k++) {
        float a = -FG_PI * 0.5f + (k - 2) * 0.45f, l = birch ? 110 : 95;
        cv_stroke(c, ox + 128, oy + 250, ox + 128 + cosf(a) * l * 0.4f, oy + 250 + sinf(a) * l * 0.6f,
                  ox + 128 + cosf(a) * l, oy + 250 + sinf(a) * l, 4, 1.2f, col4(k4, 0.28f, 0.22f, 0.15f, 1), 1, 1);
    }
    n = birch ? 46 : 44;
    for (k = 0; k < n; k++) {
        float a = rng_f(r) * 2 * FG_PI, d = sqrtf(rng_f(r)) * (birch ? 86 : 84);
        float cx = ox + 128 + cosf(a) * d * 0.95f, cy = oy + 118 + sinf(a) * d * 0.8f, g = rng_f(r);
        float len = birch ? rng_range(r, 22, 30) : rng_range(r, 30, 42), ang;
        if (birch)
            ang = FG_PI * 0.5f + rng_range(r, -0.7f, 0.7f);     /* hanging */
        else
            ang = a + rng_range(r, -0.6f, 0.6f);               /* pointing out */
        if (birch)
            col4(k4, 0.34f + 0.12f * g, 0.50f + 0.12f * g, 0.12f + 0.05f * g, 1);
        else
            col4(k4, 0.20f + 0.12f * g, 0.40f + 0.13f * g, 0.08f + 0.05f * g, 1);
        cv_leaf(c, cx - cosf(ang) * len * 0.4f, cy - sinf(ang) * len * 0.4f, ang, len,
                len * (birch ? 0.68f : 0.56f), 0, k4, 0.92f, 1, 1.0f + k * 0.02f);
        col4(k4, fminf(1, k4[0] * 1.18f + 0.03f), fminf(1, k4[1] * 1.15f + 0.03f), k4[2], 0.35f);
        cv_leaf(c, cx - cosf(ang) * len * 0.05f, cy - sinf(ang) * len * 0.05f, ang, len * 0.5f, len * 0.3f, 0, k4, 1.0f,
                0, 0);
    }
}

static void frond(cv *c, int ox, int oy, rng *r)
{
    float k4[4];
    int k;
    cv_stroke(c, ox + 128, oy + 252, ox + 132, oy + 130, ox + 128, oy + 6, 4, 1, col4(k4, 0.26f, 0.38f, 0.12f, 1), 1, 1);
    for (k = 0; k < 26; k++) {                  /* pinnae in pairs, longest a third of the way up */
        float t = 0.06f + 0.92f * k / 26, py = oy + 252 - 246 * t, px = ox + 128 + 4 * sinf(t * 3.0f);
        float l = 108 * powf(sinf(FG_PI * (0.12f + 0.88f * t)), 0.9f) * (1 - t * 0.35f), sd;
        float young = t * 0.12f;
        for (sd = -1; sd <= 1; sd += 2) {
            float a = (sd < 0 ? FG_PI : 0) - sd * 0.32f, ex = px + cosf(a) * l, ey = py - fabsf(sinf(a)) * l * 0.55f;
            int j, nj = (int)(l / 7);
            float g = rng_f(r);
            col4(k4, 0.13f + 0.07f * g + young * 0.7f, 0.33f + 0.09f * g + young, 0.09f + 0.03f * g, 1);
            cv_line(c, px, py, ex, ey, 1.4f, k4, 1, 1);
            for (j = 0; j < nj; j++) {          /* the pinnules along it */
                float u = (j + 0.5f) / nj, qx = px + (ex - px) * u, qy = py + (ey - py) * u;
                float pl = 9 * (1 - u * 0.6f), pa = atan2f(ey - py, ex - px);
                cv_leaf(c, qx, qy, pa + 1.2f, pl, pl * 0.55f, 1, k4, 0.85f, 0, 1);
                cv_leaf(c, qx, qy, pa - 1.2f, pl, pl * 0.55f, 1, k4, 0.85f, 0, 1);
            }
        }
    }
}

static void tuft(cv *c, int ox, int oy, rng *r, int blades, float dry)
{
    float k4[4];
    int k;
    for (k = 0; k < blades; k++) {
        float bx = ox + 128 + rng_range(r, -26, 26), by = oy + 255, h = rng_range(r, 120, 248);
        float lean = rng_range(r, -1, 1), tx = bx + lean * rng_range(r, 30, 100), ty = by - h;
        float g = rng_f(r), d = rng_f(r) < dry ? 1.0f : 0.0f;
        if (d > 0)
            col4(k4, 0.55f + 0.1f * g, 0.52f + 0.08f * g, 0.30f, 1);
        else
            col4(k4, 0.20f + 0.16f * g, 0.40f + 0.18f * g, 0.08f + 0.06f * g, 1);
        cv_stroke(c, bx, by, bx + lean * 8, by - h * 0.6f, tx, ty, rng_range(r, 5, 8), 0.6f, k4, 1, 1);
    }
}

static void flowers(cv *c, int ox, int oy, rng *r, int kind)
{
    float k4[4];
    int k;
    tuft(c, ox, oy, r, 22, 0.05f);
    for (k = 0; k < 9; k++) {
        float bx = ox + 128 + rng_range(r, -40, 40), h = rng_range(r, 110, 230), lean = rng_range(r, -40, 40);
        float tx = bx + lean, ty = oy + 255 - h;
        int p;
        cv_stroke(c, bx, oy + 255, bx + lean * 0.2f, oy + 255 - h * 0.5f, tx, ty, 3, 2, col4(k4, 0.22f, 0.38f, 0.10f, 1),
                  1, 1);
        if (kind == 0 && (k & 1)) {             /* a daisy */
            for (p = 0; p < 14; p++) {
                float a = p / 14.0f * 2 * FG_PI;
                cv_leaf(c, tx, ty, a, 17, 6.5f, 1, col4(k4, 0.97f, 0.96f, 0.92f, 1), 0.92f, 0, 2);
            }
            cv_ellipse(c, tx, ty, 5.5f, 5.5f, 0, col4(k4, 0.98f, 0.78f, 0.12f, 1), 2, 1);
        } else if (kind == 0) {                 /* a buttercup */
            for (p = 0; p < 5; p++) {
                float a = p / 5.0f * 2 * FG_PI + 0.3f;
                cv_ellipse(c, tx + cosf(a) * 5.5f, ty + sinf(a) * 5.5f, 6.5f, 5, a, col4(k4, 1.0f, 0.86f, 0.10f, 1), 2, 1);
            }
            cv_ellipse(c, tx, ty, 2.5f, 2.5f, 0, col4(k4, 0.85f, 0.62f, 0.05f, 1), 2, 1);
        } else if (k & 1) {                     /* bluebells: drooping bells down one side */
            int b;
            for (b = 0; b < 5; b++) {
                float u = 0.55f + 0.1f * b, qx = bx + (tx - bx) * u + 6, qy = oy + 255 - h * u;
                cv_leaf(c, qx, qy, FG_PI * 0.5f + 0.25f, 18, 11, 2, col4(k4, 0.46f, 0.40f, 0.90f, 1), 0.82f, 0, 2);
            }
        } else {                                /* red campion */
            for (p = 0; p < 5; p++) {
                float a = p / 5.0f * 2 * FG_PI + 0.5f;
                cv_leaf(c, tx, ty, a, 13, 10, 0, col4(k4, 0.95f, 0.38f, 0.62f, 1), 0.88f, 0, 2);
            }
        }
    }
}

/* a whole tree seen from afar, for cards: lit from the top a little */
static void far_tree(cv *c, int ox, int oy, rng *r, int kind)
{
    float k4[4];
    int k;
    if (kind == 0 || kind == 3 || kind == 4) {  /* spruce: a cone of drooping tiers of sprays (3 slender, 4 broad
                                                 * and ragged, an old one) */
        float wid = kind == 3 ? 0.62f : kind == 4 ? 1.15f : 1.0f, base = kind == 3 ? 228 : 238;
        cv_line(c, ox + 128, oy + 255, ox + 128, oy + 200, kind == 4 ? 10 : 7, col4(k4, 0.22f, 0.16f, 0.11f, 1), 1, 1);
        for (k = 0; k < 420; k++) {
            float t = powf(rng_f(r), 0.8f), y = oy + base - t * (base - 8), half = 88 * wid * powf(1 - t, kind == 4 ? 0.7f : 1.0f) + 5;
            if (kind == 4 && fbm(t * 6, (float)k * 0.01f, 1, 0, 33) > 0.62f)    /* gaps in the old one */
                continue;
            float sd = rng_f(r) < 0.5f ? -1.0f : 1.0f, l = half * rng_range(r, 0.45f, 1.0f), g = rng_f(r);
            float droop = l * rng_range(r, 0.15f, 0.4f), x1 = ox + 128 + sd * l, y1 = y + droop;
            float lit = clampf(0.3f + 0.7f * (1 - t) * 0.3f + (sd > 0 ? 0.2f : 0) + rng_range(r, -0.15f, 0.25f), 0, 1);
            col4(k4, 0.05f + 0.05f * g + 0.10f * lit, 0.13f + 0.06f * g + 0.13f * lit, 0.09f + 0.03f * g + 0.04f * lit, 1);
            cv_stroke(c, ox + 128 + sd * 2, y, ox + 128 + sd * l * 0.6f, y - droop * 0.2f, x1, y1,
                      rng_range(r, 7, 12), 2.5f, k4, 1, 1);
        }
    } else {                                    /* a broad crown (beech) or a narrow one (birch): lumps of leaves */
        float wide = kind == 1 ? 104 : 66, top = 6, bot = kind == 1 ? 178 : 196, cy = (top + bot) * 0.5f;
        float ry = (bot - top) * 0.5f;
        int j;
        cv_stroke(c, ox + 128, oy + 255, ox + 127, oy + 215, ox + 128, oy + bot - 30, kind == 1 ? 11 : 7, 5,
                  kind == 1 ? col4(k4, 0.24f, 0.22f, 0.20f, 1) : col4(k4, 0.78f, 0.77f, 0.72f, 1), 1, 1);
        for (k = 0; k < 46; k++) {              /* lumps: each a disc of small leafy blobs, lit from the top left */
            float a = rng_f(r) * 2 * FG_PI, d = sqrtf(rng_f(r)) * 0.82f;
            float lx = cosf(a) * d * wide, ly = sinf(a) * d * ry, rad = rng_range(r, 14, 24) * (kind == 1 ? 1 : 0.8f);
            float dark = 0.55f + 0.45f * clampf(0.5f - ly / ry * 0.6f - lx / wide * 0.3f, 0, 1);
            for (j = 0; j < 26; j++) {
                float b2 = rng_f(r) * 2 * FG_PI, e = sqrtf(rng_f(r)) * rad, g = rng_f(r);
                float px = ox + 128 + lx + cosf(b2) * e, py = oy + cy + ly + sinf(b2) * e * 0.85f;
                float lit = dark * (0.75f + 0.25f * (1 - e / rad)) * (0.85f + 0.3f * g);
                if (kind == 1)
                    col4(k4, (0.13f + 0.04f * g) * lit, (0.24f + 0.06f * g) * lit, (0.08f + 0.02f * g) * lit, 1);
                else
                    col4(k4, (0.20f + 0.05f * g) * lit, (0.32f + 0.06f * g) * lit, (0.10f + 0.03f * g) * lit, 1);
                cv_ellipse(c, px, py, rng_range(r, 3.5f, 6.5f), rng_range(r, 2.5f, 4.5f), rng_f(r) * FG_PI, k4, 1, 1);
            }
        }
    }
}

/* a sward: a dense row of blades across the whole cell's width, drawn thin (the card is about 2.5 times wider than
 * tall), darker towards their feet, varied in height, lean and colour; dry ones among them when dry */
static void sward(cv *c, int ox, int oy, rng *r, float dry)
{
    float k4[4];
    int k;
    for (k = 0; k < 330; k++) {
        float bx = ox + 2 + rng_f(r) * 252, h = rng_range(r, 70, 250) * (0.6f + 0.4f * rng_f(r));
        float lean = rng_range(r, -0.35f, 0.35f) * h, tx = bx + lean, ty = oy + 255 - h, g = rng_f(r);
        float w = rng_range(r, 1.6f, 3.0f), d = rng_f(r) < dry ? 1.0f : 0.0f, dark = 0.55f + 0.45f * (h / 250.0f);
        if (tx < ox + 1 || tx > ox + 255)
            tx = bx - lean * 0.3f;
        if (d > 0)
            col4(k4, (0.58f + 0.12f * g) * dark, (0.54f + 0.10f * g) * dark, (0.30f + 0.06f * g) * dark, 1);
        else
            col4(k4, (0.17f + 0.16f * g) * dark, (0.36f + 0.20f * g) * dark, (0.07f + 0.07f * g) * dark, 1);
        cv_stroke(c, bx, oy + 255, bx + lean * 0.15f, oy + 255 - h * 0.55f, tx, ty, w, 0.5f, k4, 1, 1);
    }
}

/* ivy climbing from the cell's foot: a few stems branching upwards, small lobed leaves along them, dark and glossy,
 * thinning towards the top: a ragged outline */
static void ivy_stem(cv *c, float x, float y, float ang, float len, int depth, int ox, int oy, rng *r)
{
    float k4[4], x1 = x + cosf(ang) * len, y1 = y + sinf(ang) * len, cx = (x + x1) / 2 + rng_range(r, -12, 12);
    float cy = (y + y1) / 2 + rng_range(r, -6, 6);
    int k, n = (int)(len / 6);
    x1 = clampf(x1, ox + 10, ox + 246), y1 = clampf(y1, oy + 6, oy + 250);
    cv_stroke(c, x, y, cx, cy, x1, y1, depth == 0 ? 3.2f : 2.0f, 1.0f, col4(k4, 0.22f, 0.17f, 0.11f, 1), 1, 1);
    for (k = 0; k < n; k++) {
        float t = (k + rng_f(r)) / n, u = 1 - t, px = u * u * x + 2 * u * t * cx + t * t * x1, py = u * u * y + 2 * u * t * cy + t * t * y1;
        float sz = rng_range(r, 12, 20) * (1.0f - 0.3f * (oy + 256 - py) / 256.0f), g = rng_f(r), tone = 0.75f + 0.5f * g;
        float la = ang + (k & 1 ? 1.2f : -1.2f) + rng_range(r, -0.4f, 0.4f);
        int l;
        col4(k4, 0.045f * tone + 0.01f, 0.13f * tone + 0.02f, 0.085f * tone + 0.02f, 1);
        for (l = 0; l < 5; l++)
            cv_leaf(c, px, py, la + (l - 2) * 0.62f, sz * (l == 2 ? 1.0f : 0.7f), sz * 0.55f, 2, k4, 0.8f, 0, 1.0f + k * 0.01f);
        col4(k4, 0.40f, 0.52f, 0.50f, 0.55f);  /* (the glossy glint where the light catches it) */
        cv_ellipse(c, px + cosf(la - 0.9f) * sz * 0.3f, py + sinf(la - 0.9f) * sz * 0.3f, sz * 0.22f, sz * 0.1f, la, k4, 0, 0);
        col4(k4, 0.22f * tone, 0.32f * tone, 0.22f * tone, 0.45f);
        cv_line(c, px, py, px + cosf(la) * sz * 0.8f, py + sinf(la) * sz * 0.8f, 0.8f, k4, 0, 0);
    }
    if (depth < 2)
        for (k = 0; k < 2; k++)
            ivy_stem(c, x1, y1, ang + (k ? 1.0f : -1.0f) * rng_range(r, 0.35f, 0.9f), len * rng_range(r, 0.5f, 0.7f), depth + 1, ox,
                     oy, r);
}

static void ivy(cv *c, int ox, int oy, rng *r)
{
    int k;
    for (k = 0; k < 6; k++)
        ivy_stem(c, ox + 28 + k * 40 + rng_range(r, -10, 10), oy + 252, -FG_PI * 0.5f + (k - 2.5f) * 0.16f + rng_range(r, -0.3f, 0.3f),
                 rng_range(r, 120, 170), 0, ox, oy, r);
}

/* a rough tuft with nettles: grass blades and three nettle stalks (paired, toothed leaves up an upright stem) */
static void nettles(cv *c, int ox, int oy, rng *r)
{
    float k4[4];
    int k, j;
    tuft(c, ox, oy, r, 26, 0.25f);
    for (k = 0; k < 3; k++) {
        float bx = ox + 70 + k * 55 + rng_range(r, -12, 12), h = rng_range(r, 170, 240), lean = rng_range(r, -18, 18);
        cv_stroke(c, bx, oy + 255, bx + lean * 0.4f, oy + 255 - h * 0.5f, bx + lean, oy + 255 - h, 3.2f, 1.6f,
                  col4(k4, 0.20f, 0.30f, 0.12f, 1), 1, 1);
        for (j = 0; j < 7; j++) {
            float t = 0.2f + 0.11f * j, px = bx + lean * t, py = oy + 255 - h * t, sz = 34 * (1.05f - t * 0.7f), sd;
            float g = rng_f(r);
            col4(k4, 0.10f + 0.06f * g, 0.25f + 0.08f * g, 0.08f + 0.03f * g, 1);
            for (sd = -1; sd <= 1; sd += 2) {
                float a = (sd < 0 ? FG_PI : 0) - sd * 0.55f + (j & 1 ? 0.4f : 0);
                cv_leaf(c, px, py, a, sz, sz * 0.55f, 0, k4, 0.8f, 1, 1.0f + j * 0.05f);
            }
        }
    }
}

static void paint_foliage(void)
{
    cv *c = cv_new(1024, 1024, 0, 0.2f, 0.3f, 0.1f, 0);
    rng r = { 505 };
    cell_of(GF_FA_SPRUCE, 0, 0), spray(c, 0, 0, &r);
    cell_of(GF_FA_BEECH, 1, 0), broadleaf(c, 256, 0, &r, 0);
    cell_of(GF_FA_BIRCH, 2, 0), broadleaf(c, 512, 0, &r, 1);
    cell_of(GF_FA_FERN, 3, 0), frond(c, 768, 0, &r);
    cell_of(GF_FA_GRASS0, 0, 1), tuft(c, 0, 256, &r, 46, 0.06f);
    cell_of(GF_FA_GRASS1, 1, 1), nettles(c, 256, 256, &r);
    cell_of(GF_FA_FLOWER0, 2, 1), flowers(c, 512, 256, &r, 0);
    cell_of(GF_FA_FLOWER1, 3, 1), flowers(c, 768, 256, &r, 1);
    cell_of(GF_FA_FAR_SPRUCE, 0, 2), far_tree(c, 0, 512, &r, 0);
    cell_of(GF_FA_FAR_BROAD, 1, 2), far_tree(c, 256, 512, &r, 1);
    cell_of(GF_FA_FAR_BIRCH, 2, 2), far_tree(c, 512, 512, &r, 2);
    cell_of(GF_FA_SWARD0, 3, 2), sward(c, 768, 512, &r, 0.05f);
    cell_of(GF_FA_SWARD1, 0, 3), sward(c, 0, 768, &r, 0.25f);
    cell_of(GF_FA_FAR_SPRUCE2, 1, 3), far_tree(c, 256, 768, &r, 3);
    cell_of(GF_FA_FAR_SPRUCE3, 2, 3), far_tree(c, 512, 768, &r, 4);
    cell_of(GF_FA_IVY, 3, 3), ivy(c, 768, 768, &r);
    dilate(c, 12);
    to_image(GF_T_FOLIAGE, c, 4, GF_IMG_MIPMAP | GF_IMG_CUTOUT);
    cv_free(c);
}

/* ---- Water, sky, canopy, mote ----------------------------------------------------------------------------- */
/* value noise tiling over px x py lattice cells (periods apart for each axis) */
static float vnoise2p(float x, float y, int px, int py, uint32_t seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y), k;
    float fx = x - (float)ix, fy = y - (float)iy, v[4];
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    for (k = 0; k < 4; k++) {
        int lx = ((ix + (k & 1)) % px + px) % px, ly = ((iy + (k >> 1)) % py + py) % py;
        v[k] = hashf((uint32_t)lx * 73856093u ^ (uint32_t)ly * 19349663u, seed);
    }
    return (v[0] + (v[1] - v[0]) * fx) + ((v[2] + (v[3] - v[2]) * fx) - (v[0] + (v[1] - v[0]) * fx)) * fy;
}

/* the water's ripples: noise drawn out along u (the flow), several octaves */
static void paint_ripple(void)
{
    cv *c = cv_new(256, 256, 1, 0, 0, 0, 1);
    int x, y, k;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float h = 0, amp = 1;
            int px = 3, py = 8;
            for (k = 0; k < 5; k++) {
                h += amp * vnoise2p(x * px / 256.0f, y * py / 256.0f, px, py, 111u + (uint32_t)k);
                px *= 2, py *= 2, amp *= 0.5f;
            }
            c->ht[y * 256 + x] = h * 14.0f;
        }
    to_normals_as(GF_T_RIPPLE, c, 1.0f, 1);
    cv_free(c);
}

/* the sky over the water: a paraboloid of the upper hemisphere (u, v from the direction's x, z over 1 + y); the
 * banks' trees standing up to 25-40 degrees round it */
static void paint_skymap(void)
{
    cv *c = cv_new(256, 256, 0, 0, 0, 0, 1);
    static const float sun[3] = { GF_SUN_X, GF_SUN_Y, GF_SUN_Z };
    int x, y;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float u = (x + 0.5f) / 128.0f - 1, v = (y + 0.5f) / 128.0f - 1, rr = u * u + v * v, d[3], el, az, edge;
            float *p = &c->c[(y * 256 + x) * 4], s, glow, mist;
            if (rr > 1)
                rr = 1;
            d[0] = 2 * u / (1 + rr), d[1] = (1 - rr) / (1 + rr), d[2] = 2 * v / (1 + rr);
            el = asinf(clampf(d[1], -1, 1));
            az = atan2f(d[2], d[0]);
            s = clampf(dot3(d, sun), 0, 1);
            glow = powf(s, 6) * 0.45f + powf(s, 60) * 0.6f;
            p[0] = lerpf(0.86f, 0.52f, powf(d[1], 0.6f)) + glow;
            p[1] = lerpf(0.88f, 0.66f, powf(d[1], 0.6f)) + glow * 0.85f;
            p[2] = lerpf(0.88f, 0.84f, powf(d[1], 0.6f)) + glow * 0.6f;
            /* the banks' trees: a ragged edge of crowns; near the horizon the mist */
            edge = 0.16f + 0.14f * fbm(az * 6.0f + 20, 0.5f, 3, 0, 121) + 0.05f * sinf(az * 23.0f);
            mist = clampf(el / 0.35f, 0, 1);
            if (el < edge) {
                float g = fbm(az * 30, el * 30, 3, 0, 122);
                float m = 1 - mist * 0.85f;     /* the low trunks are misty */
                p[0] = lerpf(0.10f + 0.07f * g, 0.58f, m * 0.3f);
                p[1] = lerpf(0.20f + 0.10f * g, 0.66f, m * 0.3f);
                p[2] = lerpf(0.13f + 0.05f * g, 0.70f, m * 0.3f);
                if (s > 0.5f)                   /* the sun through them */
                    p[0] += 0.25f * powf(s, 8), p[1] += 0.2f * powf(s, 8), p[2] += 0.12f * powf(s, 8);
            }
            p[0] = clampf(p[0], 0, 1), p[1] = clampf(p[1], 0, 1), p[2] = clampf(p[2], 0, 1);
        }
    to_image(GF_T_SKYMAP, c, 3, GF_IMG_MIPMAP | GF_IMG_CLAMP);
    cv_free(c);
}

static void paint_canopy(void)
{
    cv *c = cv_new(256, 256, 1, 0, 0, 0, 1);
    int x, y;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float u = x * 14 / 256.0f, v = y * 14 / 256.0f, f1, f2, g1, g2, *p = &c->c[(y * 256 + x) * 4], dome, lit, kind;
            float n = fbm(x * 43 / 256.0f, y * 43 / 256.0f, 3, 43, 131);
            uint32_t id, id2;
            worley(u, v, 14, 132, &f1, &f2, &id);
            worley(u - 0.12f, v + 0.06f, 14, 132, &g1, &g2, &id2);     /* (towards the light: the lit side) */
            dome = clampf(1 - f1 * f1 / 0.55f, 0, 1);
            lit = clampf(0.45f + (g1 - f1) * 1.8f + 0.25f * dome, 0, 1);
            kind = (float)(id & 255) / 255.0f;
            if (kind < 0.55f)                   /* spruce: dark blue-green */
                p[0] = 0.06f + 0.09f * lit, p[1] = 0.13f + 0.13f * lit, p[2] = 0.10f + 0.06f * lit;
            else                                /* broadleaf: brighter */
                p[0] = 0.13f + 0.16f * lit, p[1] = 0.24f + 0.19f * lit, p[2] = 0.07f + 0.07f * lit;
            p[0] *= (0.7f + 0.3f * dome) * (0.8f + 0.4f * n), p[1] *= (0.7f + 0.3f * dome) * (0.8f + 0.4f * n);
            p[2] *= (0.7f + 0.3f * dome) * (0.8f + 0.4f * n);
        }
    to_image(GF_T_CANOPY, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    cv_free(c);
}

static void paint_mote(void)
{
    cv *c = cv_new(32, 32, 0, 1, 1, 1, 0);
    int x, y;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            float dx = (x + 0.5f) / 16.0f - 1, dy = (y + 0.5f) / 16.0f - 1, d = dx * dx + dy * dy;
            c->c[(y * 32 + x) * 4 + 3] = clampf(expf(-d * 5.0f) - 0.01f, 0, 1);
        }
    to_image(GF_T_MOTE, c, 4, GF_IMG_MIPMAP | GF_IMG_CLAMP);
    cv_free(c);
}

/* falling water: thin bright streaks down v (tiling 64 x 256), varying in brightness and thickness, gaps between */
static void paint_streak(void)
{
    cv *c = cv_new(64, 256, 1, 1, 1, 1, 0);
    int x, y;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 64; x++) {
            float u = x / 64.0f, v = y / 256.0f, s = 0, *p = &c->c[(y * 64 + x) * 4];
            int k;
            for (k = 0; k < 3; k++) {           /* streaks: noise across, stretched far along */
                float per = (float)(12 << k), n = fbm(u * per, v * 2.0f * (k + 1), 2, (int)per, 701u + (uint32_t)k);
                s += smoothstepf(0.45f, 0.75f, n) * (0.55f - 0.12f * k);
            }
            s += 0.25f * fbm(u * 32, v * 32, 2, 32, 710);
            p[0] = 0.92f + 0.08f * s, p[1] = 0.95f + 0.05f * s, p[2] = 1.0f;
            p[3] = clampf(0.18f + 0.9f * s, 0, 1);
        }
    to_image(GF_T_STREAK, c, 4, GF_IMG_MIPMAP);
    cv_free(c);
}

/* a billow of mist: soft lumpy alpha fading well inside the edges */
static void paint_cloud(void)
{
    cv *c = cv_new(128, 128, 0, 1, 1, 1, 0);
    int x, y;
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            float dx = (x + 0.5f) / 64.0f - 1, dy = (y + 0.5f) / 64.0f - 1, d = sqrtf(dx * dx + dy * dy);
            float n = fbm(x / 22.0f, y / 22.0f, 4, 0, 720), edge = 1 - smoothstepf(0.35f, 0.98f, d + (n - 0.5f) * 0.5f);
            c->c[(y * 128 + x) * 4 + 3] = clampf(edge * (0.55f + 0.6f * n), 0, 1);
        }
    to_image(GF_T_CLOUD, c, 4, GF_IMG_MIPMAP | GF_IMG_CLAMP);
    cv_free(c);
}

/* the stream's bed: rounded pebbles in greys, buffs and a few dark green-browns over coarse sand, lit from the top
 * left, a dark crease round each */
static void paint_pebble(void)
{
    cv *c = cv_new(512, 512, 1, 0, 0, 0, 1);
    rng r = { 730 };
    float k4[4];
    int x, y, k;
    for (y = 0; y < 512; y++)
        for (x = 0; x < 512; x++) {
            float n = fbm(x * 64 / 512.0f, y * 64 / 512.0f, 3, 64, 731), g = fbm(x * 170 / 512.0f, y * 170 / 512.0f, 2, 170, 732);
            float *p = &c->c[(y * 512 + x) * 4];
            p[0] = 0.50f + 0.10f * n + 0.08f * g, p[1] = 0.45f + 0.09f * n + 0.08f * g, p[2] = 0.35f + 0.07f * n + 0.06f * g;
        }
    for (k = 0; k < 380; k++) {
        float x0 = rng_f(&r) * 512, y0 = rng_f(&r) * 512, rx = rng_range(&r, 7, 26), ry = rx * rng_range(&r, 0.6f, 0.95f);
        float a = rng_f(&r) * FG_PI, pick = rng_f(&r), t = rng_range(&r, 0.75f, 1.15f), cr, cg, cb;
        int rep;
        if (pick < 0.35f)
            cr = 0.52f, cg = 0.52f, cb = 0.50f;        /* grey */
        else if (pick < 0.6f)
            cr = 0.62f, cg = 0.55f, cb = 0.42f;        /* buff */
        else if (pick < 0.8f)
            cr = 0.38f, cg = 0.37f, cb = 0.36f;        /* dark */
        else if (pick < 0.92f)
            cr = 0.40f, cg = 0.42f, cb = 0.30f;        /* green-brown */
        else
            cr = 0.66f, cg = 0.48f, cb = 0.36f;        /* rusty */
        for (rep = 0; rep < 4; rep++) {         /* (drawn at the wrapped places too) */
            float ox = (rep & 1) ? (x0 < 256 ? 512.0f : -512.0f) : 0, oy = (rep & 2) ? (y0 < 256 ? 512.0f : -512.0f) : 0;
            if ((rep & 1) && x0 > rx + 2 && x0 < 512 - rx - 2)
                continue;
            if ((rep & 2) && y0 > ry + 2 && y0 < 512 - ry - 2)
                continue;
            cv_ellipse(c, x0 + ox + 1.2f, y0 + oy + 1.2f, rx * 1.12f, ry * 1.12f, a, col4(k4, 0.18f, 0.15f, 0.11f, 0.8f), 0, 0);
            cv_ellipse(c, x0 + ox, y0 + oy, rx, ry, a, col4(k4, cr * t, cg * t, cb * t, 1), 2.0f, 1);
            cv_ellipse(c, x0 + ox - rx * 0.28f, y0 + oy - ry * 0.3f, rx * 0.5f, ry * 0.42f, a,
                       col4(k4, fminf(1, cr * t * 1.3f), fminf(1, cg * t * 1.3f), fminf(1, cb * t * 1.3f), 0.55f), 0, 0);
        }
    }
    to_image(GF_T_PEBBLE, c, 3, GF_IMG_MIPMAP | GF_IMG_DXT);
    cv_free(c);
}

/* lacy foam: a web of bright bubbles along cell edges, holes between, alpha 0 in them (tiling) */
static void paint_foam(void)
{
    cv *c = cv_new(128, 128, 1, 1, 1, 1, 0);
    int x, y;
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            float u = x / 128.0f, v = y / 128.0f;
            float blot = fbm(u * 4 + (fbm(u * 8, v * 8, 2, 8, 744) - 0.5f) * 0.8f, v * 4, 4, 4, 741);
            float fine = fbm(u * 32, v * 32, 2, 32, 742), b1, b2;
            float a = smoothstepf(0.46f, 0.66f, blot) * (0.55f + 0.6f * fine);
            worley(u * 24, v * 24, 24, 743, &b1, &b2, NULL);   /* bubbles: holes in it */
            a *= 0.55f + 0.45f * smoothstepf(0.15f, 0.35f, b1);
            c->c[(y * 128 + x) * 4 + 3] = clampf(a, 0, 1);
        }
    to_image(GF_T_FOAM, c, 4, GF_IMG_MIPMAP);
    cv_free(c);
}

void paint_textures(void)
{
    cv *lit;
    int x, y;
    paint_grass();
    paint_litter(&lit);
    /* the ground's normal map: the litter's height, with the grass's blades over it at half */
    {
        cv *h = lit;
        for (y = 0; y < 512; y++)
            for (x = 0; x < 512; x++)
                h->ht[y * 512 + x] += 0.4f * fbm(x * 51 / 512.0f, y * 51 / 512.0f, 3, 51, 141);
        to_normals_as(GF_T_GROUND_N, h, 1.2f, 1);
        cv_free(h);
    }
    paint_moss();
    paint_rock();
    paint_bark();
    paint_stone();
    paint_foliage();
    paint_ripple();
    paint_skymap();
    paint_canopy();
    paint_mote();
    paint_streak();
    paint_cloud();
    paint_pebble();
    paint_foam();
}
