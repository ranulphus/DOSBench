/* hbpaint.c - GHARB's textures, painted by code (hb.h): dressed stone and rubble with their normal maps, the
 * containers' liveries with their corrugation, setts, asphalt, the hillside's grass, the town's facades and
 * terracotta roofs, the sheds and their signs, the props atlas (the boats', the cranes', the trees', the gulls'),
 * a cumulus sheet, the sun's glow, the water's waves and the sparkle's threshold. Deterministic: every texel from
 * hashes of where it is. */
#include "hb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gimage images[64];
int nimages;

static gimage *img(int idx, int w, int h, int bpp, int flags, int fmt)
{
    gimage *im = &images[idx];
    im->w = w;
    im->h = h;
    im->bpp = bpp;
    im->flags = flags;
    im->fmt = fmt;
    im->px = (uint8_t *)calloc((size_t)w * h * bpp, 1);
    if (idx >= nimages)
        nimages = idx + 1;
    return im;
}

static uint8_t c8(float v) { return (uint8_t)clampf(v * 255.0f + 0.5f, 0, 255); }

static void put(gimage *im, int x, int y, const float *c, float a)
{
    uint8_t *p;
    x = ((x % im->w) + im->w) % im->w;
    y = ((y % im->h) + im->h) % im->h;
    p = im->px + ((size_t)y * im->w + x) * im->bpp;
    p[0] = c8(c[0]);
    p[1] = c8(c[1]);
    p[2] = c8(c[2]);
    if (im->bpp == 4)
        p[3] = c8(a);
}

static void get(const gimage *im, int x, int y, float *c)
{
    const uint8_t *p;
    x = ((x % im->w) + im->w) % im->w;
    y = ((y % im->h) + im->h) % im->h;
    p = im->px + ((size_t)y * im->w + x) * im->bpp;
    c[0] = p[0] / 255.0f;
    c[1] = p[1] / 255.0f;
    c[2] = p[2] / 255.0f;
}

static void rgbf(uint32_t c, float *o)
{
    o[0] = ((c >> 16) & 255) / 255.0f;
    o[1] = ((c >> 8) & 255) / 255.0f;
    o[2] = (c & 255) / 255.0f;
}

/* A normal map from a height field (h[w*h], tiling), strength k: the slope a texel's step makes. */
static void normals_from(gimage *im, const float *h, float k)
{
    int x, y, W = im->w, H = im->h;
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            float dx = h[y * W + (x + 1) % W] - h[y * W + (x + W - 1) % W];
            float dy = h[((y + 1) % H) * W + x] - h[((y + H - 1) % H) * W + x], n[3], c[3];
            v3(n, -dx * k * 0.5f, -dy * k * 0.5f, 1.0f);
            norm3(n);
            v3(c, 0.5f + 0.5f * n[0], 0.5f + 0.5f * n[1], 0.5f + 0.5f * n[2]);
            put(im, x, y, c, 1);
        }
}

/* ---- A 5x7 font for the signs and the containers' names ------------------------------------------------- */
static const uint8_t font[36][7] = {
    { 14, 17, 17, 31, 17, 17, 17 }, { 30, 17, 17, 30, 17, 17, 30 }, { 14, 17, 16, 16, 16, 17, 14 },
    { 30, 17, 17, 17, 17, 17, 30 }, { 31, 16, 16, 30, 16, 16, 31 }, { 31, 16, 16, 30, 16, 16, 16 },
    { 14, 17, 16, 23, 17, 17, 15 }, { 17, 17, 17, 31, 17, 17, 17 }, { 14, 4, 4, 4, 4, 4, 14 },
    { 7, 2, 2, 2, 2, 18, 12 }, { 17, 18, 20, 24, 20, 18, 17 }, { 16, 16, 16, 16, 16, 16, 31 },
    { 17, 27, 21, 21, 17, 17, 17 }, { 17, 17, 25, 21, 19, 17, 17 }, { 14, 17, 17, 17, 17, 17, 14 },
    { 30, 17, 17, 30, 16, 16, 16 }, { 14, 17, 17, 17, 21, 18, 13 }, { 30, 17, 17, 30, 20, 18, 17 },
    { 15, 16, 16, 14, 1, 1, 30 }, { 31, 4, 4, 4, 4, 4, 4 }, { 17, 17, 17, 17, 17, 17, 14 },
    { 17, 17, 17, 17, 17, 10, 4 }, { 17, 17, 17, 21, 21, 21, 10 }, { 17, 17, 10, 4, 10, 17, 17 },
    { 17, 17, 10, 4, 4, 4, 4 }, { 31, 1, 2, 4, 8, 16, 31 },
    /* 0 to 9 */
    { 14, 17, 19, 21, 25, 17, 14 }, { 4, 12, 4, 4, 4, 4, 14 }, { 14, 17, 1, 2, 4, 8, 31 }, { 31, 2, 4, 2, 1, 17, 14 },
    { 2, 6, 10, 18, 31, 2, 2 }, { 31, 16, 30, 1, 1, 17, 14 }, { 6, 8, 16, 30, 17, 17, 14 }, { 31, 1, 2, 4, 8, 8, 8 },
    { 14, 17, 17, 14, 17, 17, 14 }, { 14, 17, 17, 15, 1, 2, 12 },
};

/* text centred at (cx, cy), each font pixel s x s texels */
static void text(gimage *im, const char *s, int cx, int cy, int sc, const float *col)
{
    int n = (int)strlen(s), w = n * 6 * sc - sc, x0 = cx - w / 2, y0 = cy - 7 * sc / 2, i, r, b, dx, dy;
    for (i = 0; i < n; i++) {
        int ch = s[i] >= '0' && s[i] <= '9' ? 26 + s[i] - '0' : s[i] - 'A';
        if (ch < 0 || ch >= 36)
            continue;
        for (r = 0; r < 7; r++)
            for (b = 0; b < 5; b++)
                if (font[ch][r] & (16 >> b))
                    for (dy = 0; dy < sc; dy++)
                        for (dx = 0; dx < sc; dx++)
                            put(im, x0 + (i * 6 + b) * sc + dx, y0 + r * sc + dy, col, 1);
    }
}

static void rect(gimage *im, int x0, int y0, int x1, int y1, const float *c, float a)
{
    int x, y;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            put(im, x, y, c, a);
}

static void shade_rect(gimage *im, int x0, int y0, int x1, int y1, float k)
{
    int x, y;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float c[3];
            get(im, x, y, c);
            c[0] *= k, c[1] *= k, c[2] *= k;
            put(im, x, y, c, 1);
        }
}

/* ---- Stone ------------------------------------------------------------------------------------------------ */
/* Ashlar: four courses of dressed granite a tile (4 m; 1.6 cm a texel), the courses of their own heights, the
 * blocks 1.1 to 2.4 m long and staggered. Each block: its arrises rounded off, a chisel-drafted margin round its
 * face (fine strokes along the edge), the face inside either rock-faced (pitched lumps: a harbour wall's
 * rustication) or point-tooled (pits and diagonal chisel marks); recessed mortar joints 7 cm wide between. The
 * normal map from the height: strong at the arrises and joints, so the raking sun picks out the courses. */
static void paint_ashlar(void)
{
    const int N = 256;
    static const int course_h[4] = { 60, 70, 58, 68 };
    gimage *im = img(HB_T_ASHLAR, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1), *nm = img(HB_N_ASHLAR, N, N, 3, HB_IMG_MIPMAP | IMG_NORMAL, HB_FMT_RGB);
    float *h = (float *)malloc(sizeof(float) * N * N);
    int x, y;
    for (y = 0; y < N; y++) {
        int course = 0, y0 = 0, cuts[8], nc = 0, k, ch;
        uint32_t cs;
        float off;
        while (y >= y0 + course_h[course])
            y0 += course_h[course++];
        ch = course_h[course];
        cs = 77u + (uint32_t)course * 13u;
        off = hashf(cs, 1) * N;
        {   /* the course's joints: blocks 70 to 150 texels long, round the tile */
            float px = off;
            while (nc < 8) {
                cuts[nc++] = (int)fmodf(px, (float)N);
                px += 70 + 80 * hashf(cs, (uint32_t)nc + 3);
                if (px - off > N - 60)
                    break;
            }
        }
        for (x = 0; x < N; x++) {
            int blk = 0, dl = 1 << 30, dr = 1 << 30, yy = y - y0;
            float d, e, hh, c[3], tone, g, rock, jw = 2.3f;
            uint32_t bs;
            for (k = 0; k < nc; k++) {
                int dx = (x - cuts[k] + N) % N, dxr = (cuts[k] - x + N) % N;
                if (dx < dl)
                    dl = dx, blk = k;
                if (dxr < dr)
                    dr = dxr;
            }
            d = (float)(dl < dr ? dl : dr);
            if (yy < d) d = (float)yy;
            if (ch - 1 - yy < d) d = (float)(ch - 1 - yy);
            bs = hash32(cs * 31u + (uint32_t)blk);
            rock = hashf(bs, 3) < 0.55f ? 1.0f : 0.0f;          /* (rock-faced, else tooled) */
            g = fbm(x / 9.0f, y / 9.0f, 28, 11u + bs % 7u, 4);
            e = d - jw;
            if (e < 0) {                /* the mortar, recessed, a little sandy */
                hh = 0.02f + 0.05f * hashf((uint32_t)(y * N + x), 5) + 0.04f * g;
                v3(c, 0.56f, 0.53f, 0.47f);
                c[0] *= 0.9f + 0.15f * g, c[1] *= 0.9f + 0.15f * g, c[2] *= 0.9f + 0.15f * g;
            } else {
                float arris = smooth01(e / 5.0f), margin = e < 9.0f ? 1.0f : 0.0f, face;
                if (margin > 0)         /* the drafted margin: chisel strokes across the edge */
                    face = 0.88f + 0.025f * sinf((dl < dr ? (float)yy : (float)x) * 2.1f + (float)blk) * smooth01((9.0f - e) / 3.0f);
                else if (rock > 0)      /* rock-faced: pitched lumps standing proud */
                    face = 0.90f + 0.30f * (fbm(x / 22.0f, y / 16.0f, 12, 13u + bs % 11u, 3) - 0.35f) + 0.06f * (g - 0.5f);
                else                    /* point-tooled: pits, diagonal chisel marks */
                    face = 0.90f + 0.012f * sinf((x * 0.8f + y * (0.5f + 0.4f * hashf(bs, 4))) * 1.9f) +
                           (hashf((uint32_t)(y * N + x), 6) < 0.05f ? -0.05f : 0.0f) + 0.03f * (g - 0.5f);
                hh = 0.25f + (face - 0.25f) * arris;
                tone = 0.84f + 0.26f * hashf(bs, 7);
                v3(c, 0.74f * tone, 0.70f * tone, 0.63f * tone);
                {   /* granite's speckle; a warm or a cool block now and then; the arris catching the dust */
                    float sp = hashf((uint32_t)(y * N + x), 9), w = hashf(bs, 8), k2 = sp < 0.07f ? 0.74f : sp > 0.94f ? 1.12f : 1.0f;
                    k2 *= 0.92f + 0.16f * g;
                    if (rock > 0 && margin == 0)
                        k2 *= 0.95f + 0.25f * (face - 0.9f);
                    if (e < 2.0f)
                        k2 *= 0.86f;
                    c[0] *= k2 * (w > 0.8f ? 1.07f : 1.0f);
                    c[1] *= k2;
                    c[2] *= k2 * (w < 0.2f ? 1.07f : 1.0f);
                }
            }
            h[y * N + x] = hh;
            put(im, x, y, c, 1);
        }
    }
    normals_from(nm, h, 7.0f);
    free(h);
}

/* Rubble: rounded stones of a few kinds in lime mortar (Voronoi cells over a tiling jittered grid), 3 m a tile. */
static void paint_rubble(void)
{
    const int N = 256, G = 9;
    gimage *im = img(HB_T_RUBBLE, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1), *nm = img(HB_N_RUBBLE, N, N, 3, HB_IMG_MIPMAP | IMG_NORMAL, HB_FMT_RGB);
    float *h = (float *)malloc(sizeof(float) * N * N), cs = (float)N / G;
    static const uint32_t kinds[5] = { 0xC8B89Au, 0xA8A49Cu, 0xC4A070u, 0xD8D0BCu, 0xB49478u };
    int x, y;
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            float f1 = 1e9f, f2 = 1e9f, c[3], g;
            int id = 0, i, j;
            for (j = -1; j <= 1; j++)
                for (i = -1; i <= 1; i++) {
                    int gx = (int)(x / cs) + i, gy = (int)(y / cs) + j, wx = (gx + G) % G, wy = (gy + G) % G;
                    float px = (gx + 0.15f + 0.7f * hashf((uint32_t)(wy * G + wx), 21)) * cs;
                    float py = (gy + 0.15f + 0.7f * hashf((uint32_t)(wy * G + wx), 22)) * cs;
                    float dx = (x - px) * 0.8f, dy = y - py, dd = sqrtf(dx * dx + dy * dy);     /* (wider stones) */
                    if (dd < f1) {
                        f2 = f1;
                        f1 = dd;
                        id = wy * G + wx;
                    } else if (dd < f2)
                        f2 = dd;
                }
            g = fbm(x / 12.0f, y / 12.0f, 21, 31u, 3);
            {
                float e = (f2 - f1) * 0.5f;     /* the distance to the stone's edge */
                if (e < 2.2f) {
                    h[y * N + x] = 0.03f * g;
                    v3(c, 0.80f, 0.77f, 0.70f);
                    c[0] *= 0.88f + 0.2f * g, c[1] *= 0.88f + 0.2f * g, c[2] *= 0.88f + 0.2f * g;
                } else {
                    float t = hashf((uint32_t)id, 23), k;
                    h[y * N + x] = 0.2f + 0.8f * sqrtf(clampf((e - 2.2f) / 9.0f, 0, 1)) + 0.12f * (g - 0.5f);
                    rgbf(kinds[(int)(t * 5) % 5], c);
                    k = (0.86f + 0.22f * hashf((uint32_t)id, 24)) * (0.90f + 0.2f * g);
                    if (e < 4)
                        k *= 0.86f + 0.035f * e;
                    c[0] *= k, c[1] *= k, c[2] *= k;
                }
            }
            put(im, x, y, c, 1);
        }
    normals_from(nm, h, 4.0f);
    free(h);
}

/* ---- Containers ------------------------------------------------------------------------------------------- */
/* The atlas: 2 x 4 cells of 256 x 64, each a 40-foot box's side (12.2 x 2.6 m): corrugated panels between a top
 * and a bottom rail and the corner posts, a name along it. The normal map holds the corrugation in the same place. */
static const uint32_t liveries[CONTAINER_LIVERIES] = { 0xB22A22u, 0x1E54A0u, 0x24804Eu, 0xE07A1Cu, 0xD8D8D2u,
                                                       0x18848Cu, 0x7A2230u, 0xE0B42Au };
static const char *const names[CONTAINER_LIVERIES] = { "MERIDIAN", "TIDELINE", "NORTHSTAR", "ORCA", "ALBA",
                                                       "GULFWAY", "KESTREL", "PELICAN" };

void container_uv(int livery, float uv[4])
{
    int cx = livery & 1, cy = livery >> 1;
    uv[0] = (cx * 256 + 1.5f) / 512.0f;
    uv[1] = (cy * 64 + 1.5f) / 256.0f;
    uv[2] = (cx * 256 + 254.5f) / 512.0f;
    uv[3] = (cy * 64 + 62.5f) / 256.0f;
}

static float corrugation(int x)         /* 0..1, a trapezoid every 6 texels */
{
    static const float prof[6] = { 0.0f, 0.5f, 1.0f, 1.0f, 0.5f, 0.0f };
    return prof[((x % 6) + 6) % 6];
}

static void paint_containers(void)
{
    gimage *im = img(HB_T_CONTAINER, 512, 256, 3, HB_IMG_MIPMAP, HB_FMT_DXT1), *nm = img(HB_N_CORR, 512, 256, 3, HB_IMG_MIPMAP | IMG_NORMAL, HB_FMT_RGB);
    float *h = (float *)malloc(sizeof(float) * 512 * 256);
    int l, x, y;
    for (l = 0; l < CONTAINER_LIVERIES; l++) {
        int ox = (l & 1) * 256, oy = (l >> 1) * 64;
        float base[3], white[3] = { 0.95f, 0.95f, 0.93f };
        rgbf(liveries[l], base);
        for (y = 0; y < 64; y++)
            for (x = 0; x < 256; x++) {
                int rail = y < 4 || y >= 60, post = x < 5 || x >= 251;
                float cr = corrugation(x), c[3], k, g = fbm((ox + x) / 20.0f, (oy + y) / 6.0f, 26, 51u, 3);
                h[(oy + y) * 512 + ox + x] = rail || post ? 1.0f : 0.3f + 0.5f * cr;
                k = rail || post ? 0.80f : 0.88f + 0.16f * cr;
                k *= 0.92f + 0.12f * g;
                /* weathering: a darker grime toward the bottom, a few rust runs */
                k *= 1.0f - 0.10f * (y / 64.0f);
                c[0] = base[0] * k, c[1] = base[1] * k, c[2] = base[2] * k;
                if (!rail && hashf((uint32_t)(ox + x) / 3, (uint32_t)l + 90) > 0.985f && y > 10) {
                    c[0] = lerpf(c[0], 0.45f, 0.4f), c[1] = lerpf(c[1], 0.25f, 0.4f), c[2] = lerpf(c[2], 0.15f, 0.4f);
                }
                put(im, ox + x, oy + y, c, 1);
            }
        /* the name, white (dark on the pale ones), on the panels' middle */
        {
            float ink[3];
            if (base[0] + base[1] + base[2] > 2.0f)
                v3(ink, 0.15f, 0.25f, 0.45f);
            else
                memcpy(ink, white, 12);
            text(im, names[l], ox + 128, oy + 30, 3, ink);
            /* a small panel of numbers by the end */
            rect(im, ox + 214, oy + 9, ox + 244, oy + 17, ink, 1);
            shade_rect(im, ox + 216, oy + 11, ox + 242, oy + 15, 0.55f);
        }
    }
    normals_from(nm, h, 1.3f);
    free(h);
}

/* ---- Ground ----------------------------------------------------------------------------------------------- */
/* Granite setts, 4 m a tile: rows of 16 texels (25 cm), each stone 22-38 long, the joints dark, a little relief
 * painted (lit from above). */
static void paint_paving(void)
{
    const int N = 256, R = 16;
    gimage *im = img(HB_T_PAVING, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    int x, y;
    for (y = 0; y < N; y++) {
        int row = y / R, yy = y % R;
        for (x = 0; x < N; x++) {
            /* the stone: its row's cuts every 22-38 texels from a shifted start, the last one to the tile's end */
            int s0 = (int)(hashf((uint32_t)row, 61) * 30), k = 0, start = 0, len, xx, xr = (x - s0 + N) % N;
            float c[3], tone, g;
            for (;;) {
                len = 22 + (int)(16 * hashf((uint32_t)(row * 64 + k), 62));
                if (start + len + 22 > N) {
                    len = N - start;
                    break;
                }
                if (xr < start + len)
                    break;
                start += len;
                k++;
            }
            xx = xr - start;
            tone = 0.80f + 0.26f * hashf((uint32_t)(row * 64 + k), 63);
            g = fbm(x / 8.0f, y / 8.0f, 32, 64u, 2);
            v3(c, 0.62f * tone, 0.61f * tone, 0.60f * tone);
            if (hashf((uint32_t)(row * 64 + k), 65) > 0.8f)
                c[0] *= 1.08f, c[2] *= 0.94f;   /* a pinker stone */
            c[0] *= 0.9f + 0.2f * g, c[1] *= 0.9f + 0.2f * g, c[2] *= 0.9f + 0.2f * g;
            if (yy < 2 || xx < 2)
                v3(c, 0.36f, 0.35f, 0.33f);
            else if (yy < 4 || xx < 4)
                c[0] *= 1.08f, c[1] *= 1.08f, c[2] *= 1.08f;
            else if (yy > R - 3 || xx > len - 3)
                c[0] *= 0.86f, c[1] *= 0.86f, c[2] *= 0.86f;
            put(im, x, y, c, 1);
        }
    }
}

/* Asphalt, 16 m a tile: grain and patches; a yellow lane line along u at its top, white slot ticks. */
static void paint_asphalt(void)
{
    const int N = 256;
    gimage *im = img(HB_T_ASPHALT, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    int x, y;
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            float g = fbm(x / 32.0f, y / 32.0f, 8, 71u, 4), sp = hashf((uint32_t)(y * N + x), 72), c[3];
            float k = 0.86f + 0.22f * g + (sp > 0.9f ? 0.10f : sp < 0.08f ? -0.08f : 0);
            v3(c, 0.36f * k, 0.37f * k, 0.39f * k);
            if (y >= 3 && y < 9)
                v3(c, 0.92f * (0.9f + 0.1f * g), 0.74f * (0.9f + 0.1f * g), 0.16f);
            if ((x % 64) < 3 && y >= 9 && y < 40)
                v3(c, 0.88f, 0.88f, 0.84f);
            put(im, x, y, c, 1);
        }
}

/* The hillside: dry grass, olive scrub (maquis) in clumps, ochre earth and grey rock, speckled; the town's ground
 * at 20 m a tile and the far land's at 60. */
static void paint_grass(void)
{
    const int N = 256;
    gimage *im = img(HB_T_GRASS, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    int x, y;
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            float g = fbm(x / 64.0f, y / 64.0f, 4, 81u, 4), sc = fbm(x / 20.0f, y / 20.0f, 13, 82u, 3);
            float rk = fbm(x / 40.0f + 3, y / 40.0f + 5, 6, 84u, 3), sp = hashf((uint32_t)(y * N + x), 83), c[3];
            float dry[3] = { 0.68f, 0.64f, 0.40f }, grn[3] = { 0.46f, 0.56f, 0.28f }, k;
            int i;
            for (i = 0; i < 3; i++)
                c[i] = lerpf(grn[i], dry[i], smooth01((g - 0.38f) * 3.0f));
            if (sc > 0.55f) {               /* scrub: dark olive clumps */
                float t = smooth01((sc - 0.55f) * 7);
                c[0] = lerpf(c[0], 0.25f, t), c[1] = lerpf(c[1], 0.34f, t), c[2] = lerpf(c[2], 0.19f, t);
            }
            if (rk > 0.68f) {               /* rock */
                float t = smooth01((rk - 0.68f) * 9);
                c[0] = lerpf(c[0], 0.70f, t), c[1] = lerpf(c[1], 0.67f, t), c[2] = lerpf(c[2], 0.60f, t);
            } else if (sc < 0.26f) {        /* earth */
                float t = smooth01((0.26f - sc) * 8);
                c[0] = lerpf(c[0], 0.72f, t), c[1] = lerpf(c[1], 0.58f, t), c[2] = lerpf(c[2], 0.40f, t);
            }
            k = 0.84f + 0.30f * sp;
            c[0] *= k, c[1] *= k, c[2] *= k;
            put(im, x, y, c, 1);
        }
}

/* ---- The town --------------------------------------------------------------------------------------------- */
/* Facades: four strips of 8 bays (64 x 128 texels each: a bay 3 m wide, two storeys of 3 m), a wall's width
 * wrapping round its strip: whitewash with blue shutters, with green, stone with wooden shutters, the plain sides.
 * Each strip's doors and shop fronts in its own bays, so a house's place along it chooses its door. */
void facade_uv(int strip, float uv[4])
{
    uv[0] = 0.0f;
    uv[1] = (strip * 128 + 1.5f) / 512.0f;
    uv[2] = 1.0f;                       /* (u wraps: a whole strip is 8 bays, 24 m) */
    uv[3] = (strip * 128 + 126.5f) / 512.0f;
}

static void window(gimage *im, int cx, int top, int w, int h, const float *shutter, int arched)
{
    float frame[3] = { 0.97f, 0.97f, 0.95f }, sill[3] = { 0.80f, 0.78f, 0.74f };
    int x, y, x0 = cx - w / 2, x1 = cx + w / 2;
    rect(im, x0 - 2, top - 2, x1 + 2, top + h + 2, frame, 1);
    for (y = top; y < top + h; y++)
        for (x = x0; x < x1; x++) {
            float t = (float)(y - top) / h, c[3];
            if (arched) {
                float r = w * 0.5f, dy = top + r - y, dx = x - cx + 0.5f;
                if (dy > 0 && dx * dx + dy * dy > r * r)
                    continue;
            }
            v3(c, lerpf(0.40f, 0.14f, t), lerpf(0.48f, 0.19f, t), lerpf(0.56f, 0.25f, t));
            if (x == cx || (y - top) == h / 2)
                memcpy(c, frame, 12);
            put(im, x, y, c, 1);
        }
    rect(im, x0 - 4, top + h + 2, x1 + 4, top + h + 4, sill, 1);
    if (shutter) {
        int sdx;
        for (sdx = 0; sdx < 2; sdx++) {
            int sx0 = sdx ? x1 + 3 : x0 - 3 - w / 2, sx1 = sdx ? x1 + 3 + w / 2 : x0 - 3;
            for (y = top - 1; y < top + h + 1; y++)
                for (x = sx0; x < sx1; x++) {
                    float c[3], k = ((y - top) % 3 == 0) ? 0.74f : 1.0f;
                    if (x == sx0 || x == sx1 - 1)
                        k = 0.8f;
                    v3(c, shutter[0] * k, shutter[1] * k, shutter[2] * k);
                    put(im, x, y, c, 1);
                }
        }
    }
}

static void door(gimage *im, int cx, int bottom, int w, int h, const float *col)
{
    float frame[3] = { 0.96f, 0.96f, 0.94f }, step[3] = { 0.70f, 0.68f, 0.64f };
    int x, y;
    rect(im, cx - w / 2 - 2, bottom - h - 2, cx + w / 2 + 2, bottom, frame, 1);
    for (y = bottom - h; y < bottom; y++)
        for (x = cx - w / 2; x < cx + w / 2; x++) {
            float c[3], k = 1.0f;
            int px = x - (cx - w / 2), py = y - (bottom - h);
            if (py < 8) {
                v3(c, 0.30f, 0.38f, 0.46f);
                put(im, x, y, c, 1);
                continue;
            }
            if (px == w / 2 || px < 2 || px >= w - 2 || (py - 8) % 12 == 0)
                k = 0.74f;
            v3(c, col[0] * k, col[1] * k, col[2] * k);
            put(im, x, y, c, 1);
        }
    rect(im, cx - w / 2 - 4, bottom - 2, cx + w / 2 + 4, bottom, step, 1);
}

static void paint_facades(void)
{
    gimage *im = img(HB_T_FACADE, 512, 512, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    const gimage *rb = &images[HB_T_RUBBLE];
    static const float shut[4][3] = { { 0.16f, 0.42f, 0.74f }, { 0.18f, 0.54f, 0.40f }, { 0.50f, 0.33f, 0.20f }, { 0, 0, 0 } };
    static const float doors[4][3] = { { 0.14f, 0.36f, 0.66f }, { 0.62f, 0.22f, 0.16f }, { 0.46f, 0.30f, 0.18f }, { 0, 0, 0 } };
    /* each strip's ground storey, bay by bay: w window, d door, s shop, - none, o a small window */
    static const char *const ground[4] = { "wdwwswdw", "dwwswdww", "wwdwwwdw", "---o--o-" };
    static const char *const upper[4] = { "wwwwwwww", "wwwwwwww", "wwwwwwww", "-o--o-o-" };
    int strip, bay, x, y;
    for (strip = 0; strip < 4; strip++) {
        int oy = strip * 128, stone = strip == 2;
        for (y = 0; y < 128; y++)
            for (x = 0; x < 512; x++) {
                float c[3], g = fbm(x / 24.0f, (oy + y) / 24.0f, 21, 110u + (uint32_t)strip, 3);
                if (stone)
                    get(rb, x, (oy + y) * 2, c);
                else {
                    float k = 0.95f + 0.06f * g;
                    v3(c, 0.97f * k, 0.96f * k, 0.92f * k);
                    if (y > 121)
                        v3(c, 0.66f, 0.66f, 0.64f);     /* the plinth */
                    if (y < 3 || (y > 62 && y < 65))
                        c[0] *= 0.9f, c[1] *= 0.9f, c[2] *= 0.9f;   /* the eaves' and a string course's line */
                }
                put(im, x, oy + y, c, 1);
            }
        for (bay = 0; bay < 8; bay++) {
            int cx = bay * 64 + 32;
            const float *sh = strip < 3 ? shut[strip] : NULL;
            switch (upper[strip][bay]) {
            case 'w': window(im, cx, oy + 14, 18, 30, sh, 0); break;
            case 'o': window(im, cx, oy + 20, 10, 14, NULL, 0); break;
            }
            switch (ground[strip][bay]) {
            case 'w': window(im, cx, oy + 76, 18, 30, sh, 0); break;
            case 'o': window(im, cx, oy + 84, 10, 14, NULL, 0); break;
            case 'd': door(im, cx, oy + 122, 22, 46, doors[strip]); break;
            case 's': {
                float glass[3] = { 0.24f, 0.30f, 0.36f }, frame[3] = { 0.20f, 0.36f, 0.30f };
                rect(im, cx - 28, oy + 82, cx + 28, oy + 122, frame, 1);
                rect(im, cx - 25, oy + 86, cx + 25, oy + 119, glass, 1);
                for (y = oy + 74; y < oy + 82; y++)
                    for (x = cx - 31; x < cx + 31; x++) {
                        float c[3];
                        if (((x - cx + 64) / 6) & 1) v3(c, 0.95f, 0.95f, 0.92f);
                        else v3(c, 0.12f, 0.50f, 0.58f);
                        put(im, x, y, c, 1);
                    }
                break;
            }
            }
        }
    }
}

/* Terracotta barrel tiles, 3 m a tile: columns of caps (convex) and channels (concave) by turns, each tile's lower
 * end over the next one's top (its shadow), every tile its own tone. */
static void paint_roof(void)
{
    const int N = 256, CW = 16, RH = 32;
    gimage *im = img(HB_T_ROOF, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    int x, y;
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            int col = x / CW, cap = col & 1, yo = (y + (cap ? RH / 2 : 0)) % N, row = yo / RH, yy = yo % RH;
            float u = ((x % CW) + 0.5f) / CW * 2 - 1, curve = sqrtf(clampf(1 - u * u, 0, 1)), k, tone, c[3];
            float g = fbm(x / 32.0f, y / 32.0f, 8, 91u, 3), h = hashf((uint32_t)(row * 32 + col), 92);
            tone = 0.90f + 0.18f * h;
            if (cap)
                k = 0.64f + 0.40f * curve - 0.10f * u;
            else
                k = 0.50f + 0.20f * (1.0f - curve) + 0.05f * u;
            if (cap && fabsf(u) > 0.9f)
                k *= 0.7f;
            if (yy < 5)                     /* the tile above overlaps: its shadow */
                k *= 0.62f + 0.07f * yy;
            if (cap && yy > RH - 3)         /* the cap's lip */
                k *= 1.08f;
            k *= tone * (0.94f + 0.10f * g);
            v3(c, 0.84f * k, 0.45f * k, 0.28f * k);
            if (h > 0.92f)                  /* an old, darker or yellower tile */
                c[0] *= 0.88f, c[1] *= h > 0.96f ? 1.05f : 0.9f, c[2] *= 0.88f;
            put(im, x, y, c, 1);
        }
}

/* Sheds: 4 x 2 cells of 128 x 128, each a wall 8 m square: corrugated sheet, doors, signs; a roof panel. */
void shed_uv(int cell, float uv[4])
{
    int cx = cell & 3, cy = cell >> 2;
    uv[0] = (cx * 128 + 1.5f) / 512.0f;
    uv[1] = (cy * 128 + 1.5f) / 256.0f;
    uv[2] = (cx * 128 + 126.5f) / 512.0f;
    uv[3] = (cy * 128 + 126.5f) / 256.0f;
}

static void paint_sheds(void)
{
    gimage *im = img(HB_T_SHED, 512, 256, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    static const uint32_t cols[8] = { 0x9CB4C4u, 0xE8E6DEu, 0xC4D8C8u, 0xE8E2D2u, 0xB8CCB4u, 0xD4C8A8u, 0x9A9EA4u,
                                      0xD8DCDCu };
    static const char *const sign[8] = { NULL, "FISH MARKET", "HARBOUR STORES", "FERRY", NULL, "CARGO", NULL, NULL };
    int cell, x, y;
    for (cell = 0; cell < 8; cell++) {
        int ox = (cell & 3) * 128, oy = (cell >> 2) * 128;
        float base[3];
        rgbf(cols[cell], base);
        for (y = 0; y < 128; y++)
            for (x = 0; x < 128; x++) {
                float rib = corrugation(x), g = fbm((ox + x) / 16.0f, (oy + y) / 16.0f, 32, 95u + cell, 3), c[3];
                float k = (0.88f + 0.14f * rib) * (0.94f + 0.1f * g);
                if (cell == SH_ROOF)
                    k = (0.80f + 0.22f * corrugation(y)) * (0.94f + 0.1f * g);
                v3(c, base[0] * k, base[1] * k, base[2] * k);
                if (cell == SH_ROOF) {
                    if ((x % 64) >= 36 && (x % 64) < 52 && y > 14 && y < 114) {    /* skylights in the sheet */
                        float t = 0.80f + 0.12f * rib;
                        v3(c, 0.86f * t + 0.1f, 0.90f * t + 0.1f, 0.94f * t + 0.1f);
                    }
                } else {
                    if (y < 6)
                        c[0] *= 0.72f, c[1] *= 0.72f, c[2] *= 0.74f;   /* the fascia */
                    else if (y >= 62 && y < 66 && cell != SH_GLASS)
                        c[0] *= 0.86f, c[1] *= 0.86f, c[2] *= 0.88f;   /* a rail along the middle */
                    if (hashf((uint32_t)((ox + x) / 3), 96u + cell) > 0.95f && y > 6 && y < 6 + 50.0f * hashf((uint32_t)((ox + x) / 3), 97))
                        c[0] = lerpf(c[0], 0.52f, 0.30f), c[1] = lerpf(c[1], 0.36f, 0.30f), c[2] = lerpf(c[2], 0.26f, 0.30f);
                    if (y > 122)
                        v3(c, 0.55f, 0.55f, 0.53f);     /* a concrete footing */
                }
                put(im, ox + x, oy + y, c, 1);
            }
        if (cell != SH_ROOF && cell != SH_GLASS) {     /* high windows under the fascia; a downpipe */
            int wx;
            for (wx = 6; wx + 26 <= 122; wx += 30) {
                float frame[3] = { 0.30f, 0.32f, 0.34f };
                if (sign[cell] && wx > 4 && wx < 120)
                    break;
                rect(im, ox + wx, oy + 12, ox + wx + 26, oy + 28, frame, 1);
                for (y = oy + 14; y < oy + 26; y++)
                    for (x = ox + wx + 2; x < ox + wx + 24; x++) {
                        float t = (float)(y - oy - 14) / 12, c[3];
                        v3(c, lerpf(0.58f, 0.30f, t), lerpf(0.68f, 0.36f, t), lerpf(0.76f, 0.42f, t));
                        if ((x - ox - wx) % 11 == 2)
                            memcpy(c, frame, 12);
                        put(im, x, y, c, 1);
                    }
            }
            {
                float pipe[3] = { base[0] * 0.62f, base[1] * 0.62f, base[2] * 0.62f };
                rect(im, ox + 123, oy + 6, ox + 126, oy + 122, pipe, 1);
            }
        }
        if (cell == SH_PLAIN || cell == SH_SIGN_FISH) {  /* a door to walk through */
            float frame[3] = { 0.86f, 0.86f, 0.84f }, dc[3] = { 0.24f, 0.40f, 0.52f };
            rect(im, ox + 92, oy + 76, ox + 114, oy + 122, frame, 1);
            rect(im, ox + 95, oy + 79, ox + 111, oy + 122, dc, 1);
            shade_rect(im, ox + 95, oy + 98, ox + 111, oy + 99, 0.7f);
        }
        if (cell == SH_DOORS || cell == SH_SIGN_CARGO || cell == SH_SIGN_HARBOUR) {    /* a roller door, framed */
            float fr[3] = { 0.85f, 0.62f, 0.14f };
            rect(im, ox + 18, oy + 42, ox + 110, oy + 122, fr, 1);
            for (y = oy + 46; y < oy + 122; y++)
                for (x = ox + 22; x < ox + 106; x++) {
                    float c[3], k = ((y - oy) % 4 == 0) ? 0.78f : 0.96f;
                    v3(c, 0.62f * k, 0.64f * k, 0.66f * k);
                    put(im, x, y, c, 1);
                }
        }
        if (cell == SH_GLASS) {
            float frame[3] = { 0.30f, 0.32f, 0.34f };
            rect(im, ox + 4, oy + 30, ox + 124, oy + 122, frame, 1);
            for (y = oy + 34; y < oy + 118; y++)
                for (x = ox + 8; x < ox + 120; x++) {
                    float t = (float)(y - oy - 34) / 84, c[3];
                    v3(c, lerpf(0.55f, 0.24f, t), lerpf(0.66f, 0.30f, t), lerpf(0.74f, 0.36f, t));
                    if ((x - ox - 8) % 28 < 2)
                        memcpy(c, frame, 12);
                    put(im, x, y, c, 1);
                }
        }
        if (sign[cell]) {
            float board[3] = { 0.97f, 0.96f, 0.92f }, ink[3] = { 0.10f, 0.26f, 0.52f };
            int n = (int)strlen(sign[cell]), sc = n > 9 ? 1 : 2, h = 7 * sc + 8;
            if (cell == SH_SIGN_FERRY || cell == SH_SIGN_CARGO)
                sc = 3, h = 7 * 3 + 10;
            if (cell == SH_SIGN_FISH)
                v3(ink, 0.70f, 0.14f, 0.12f);
            rect(im, ox + 8, oy + 10, ox + 120, oy + 10 + h, board, 1);
            text(im, sign[cell], ox + 64, oy + 10 + h / 2, sc, ink);
        }
    }
}

/* ---- Props atlas: 8 x 8 cells of 64 x 64 (some wider) ---------------------------------------------------- */
static const int prop_rect[PR_COUNT][4] = {    /* x, y, w, h in texels */
    [PR_WHITE] = { 0, 0, 64, 64 }, [PR_METAL] = { 64, 0, 64, 64 }, [PR_RUST] = { 128, 0, 64, 64 },
    [PR_RUBBER] = { 192, 0, 64, 64 }, [PR_WOOD] = { 256, 0, 64, 64 }, [PR_ROPE] = { 320, 0, 64, 64 },
    [PR_DECK] = { 384, 0, 64, 64 }, [PR_CRANE] = { 448, 0, 64, 64 },
    [PR_LEAVES] = { 0, 64, 64, 64 }, [PR_BARK] = { 64, 64, 64, 64 }, [PR_PINE] = { 128, 64, 64, 64 },
    [PR_GLASS] = { 192, 64, 64, 64 }, [PR_LANTERN] = { 256, 64, 64, 64 }, [PR_SAIL] = { 320, 64, 64, 64 },
    [PR_FUNNEL] = { 384, 64, 64, 64 }, [PR_HAZARD] = { 448, 64, 64, 64 },
    [PR_WINDOWS] = { 0, 128, 256, 64 }, [PR_PORTHOLES] = { 256, 128, 128, 64 }, [PR_RAIL] = { 384, 128, 128, 64 },
    [PR_AWNING0] = { 0, 192, 128, 64 }, [PR_AWNING1] = { 128, 192, 128, 64 }, [PR_AWNING2] = { 256, 192, 128, 64 },
    [PR_PLATE] = { 384, 192, 128, 64 }, [PR_SHIPNAME] = { 0, 256, 512, 32 }, [PR_FERRYNAME] = { 0, 288, 256, 32 },
    [PR_STERNNAME] = { 256, 288, 256, 32 }, [PR_NAME0] = { 0, 320, 128, 16 }, [PR_NAME1] = { 128, 320, 128, 16 },
    [PR_NAME2] = { 256, 320, 128, 16 }, [PR_DRAUGHT] = { 448, 320, 64, 128 }, [PR_WHEEL] = { 0, 336, 128, 32 },
    [PR_DOOR] = { 128, 336, 32, 64 }, [PR_BRIDGE] = { 160, 336, 128, 32 }, [PR_HATCH] = { 288, 336, 128, 64 },
    [PR_NET] = { 0, 368, 64, 64 }, [PR_FUNNEL2] = { 64, 368, 64, 64 },
    [PR_TREE] = { 128, 400, 48, 48 }, [PR_OLIVE] = { 176, 400, 48, 48 }, [PR_STONE] = { 224, 400, 64, 48 },
    [PR_CLOCK] = { 288, 400, 32, 32 },
};

void props_uv(int what, float uv[4])
{
    const int *r = prop_rect[what];
    uv[0] = (r[0] + 2.0f) / 512.0f;
    uv[1] = (r[1] + 2.0f) / 512.0f;
    uv[2] = (r[0] + r[2] - 2.0f) / 512.0f;
    uv[3] = (r[1] + r[3] - 2.0f) / 512.0f;
}

static void prop_fill(gimage *im, int what, const float *c0, float grain, uint32_t seed)
{
    const int *r = prop_rect[what];
    int x, y;
    for (y = r[1]; y < r[1] + r[3]; y++)
        for (x = r[0]; x < r[0] + r[2]; x++) {
            float g = fbm(x / 8.0f, y / 8.0f, 64, seed, 2), c[3], k = 1.0f - grain + 2 * grain * g;
            v3(c, c0[0] * k, c0[1] * k, c0[2] * k);
            put(im, x, y, c, 1);
        }
}

/* a gull, wings at beat (0 up, 1 level, 2 down), in a 64 x 64 cell at (ox, oy), seen from below and the side */
static void gull(gimage *im, int ox, int oy, int beat)
{
    int x, y;
    float lift = beat == 0 ? -14.0f : beat == 1 ? 0.0f : 9.0f;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float fx = x - 31.5f, fy = y - 31.5f, c[3], a = 0;
            float ax = fabsf(fx);
            /* the body: an ellipse; the wings: a curve out from it, their tips black */
            float wing_y = lift * powf(ax / 30.0f, 1.3f) - 2.0f * sinf(ax / 30.0f * HB_PI) * (beat == 1 ? 1.0f : 0.4f);
            float thick = 6.0f * (1.0f - ax / 32.0f) + 1.6f;
            if ((fx * fx) / 64.0f + (fy * fy) / 9.0f < 1.0f) {
                v3(c, 0.97f, 0.97f, 0.96f);
                a = 1;
            } else if (ax < 31 && fabsf(fy - wing_y) < thick) {
                if (ax > 23)
                    v3(c, 0.10f, 0.10f, 0.11f);
                else
                    v3(c, 0.62f, 0.65f, 0.70f);
                a = 1;
            } else
                v3(c, 0.8f, 0.8f, 0.8f);
            if (fx > 7 && fx < 11 && fabsf(fy) < 1.5f) {     /* the beak */
                v3(c, 0.95f, 0.78f, 0.20f);
                a = 1;
            }
            put(im, ox + x, oy + y, c, a);
        }
}

/* The boats' regions of the atlas (hbmodel.c). */
static void cut_text(gimage *im, int what, const char *txt, int sc, const float *ink)
{
    const int *r = prop_rect[what];
    float c[3] = { 1, 1, 1 };
    rect(im, r[0], r[1], r[0] + r[2], r[1] + r[3], c, 0);
    text(im, txt, r[0] + r[2] / 2, r[1] + r[3] / 2, sc, ink);
}

static void paint_boat_regions(gimage *im)
{
    static const float white[3] = { 0.97f, 0.97f, 0.96f }, black[3] = { 0.08f, 0.08f, 0.09f };
    float c[3];
    int x, y, k;
    /* the ship's plating: light grey (the paint's colour multiplies it), plates' seams and butts, weld beads, a
       little mottling, rust weeping from a few of the seams */
    {
        const int *r = prop_rect[PR_PLATE];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                float g = fbm((r[0] + x) / 10.0f, (r[1] + y) / 10.0f, 51, 231u, 3), k2 = 0.86f + 0.10f * g;
                int seam = (y % 21) == 0 || ((x + (y / 21) * 37) % 43) == 0;
                if (seam)
                    k2 *= 0.80f;
                else if ((y % 21) == 1)
                    k2 *= 1.05f;
                v3(c, k2, k2, k2);
                if (!seam && hashf((uint32_t)((x + (y / 21) * 37) / 5), 232) > 0.93f && (y % 21) < 15) {
                    float rr = 1.0f - (y % 21) / 15.0f;
                    c[0] = lerpf(c[0], 0.62f, 0.35f * rr), c[1] = lerpf(c[1], 0.42f, 0.35f * rr), c[2] = lerpf(c[2], 0.30f, 0.35f * rr);
                }
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    /* names, cut out: white on the hulls */
    cut_text(im, PR_SHIPNAME, "MERIDIAN STAR", 3, white);
    cut_text(im, PR_STERNNAME, "MERIDIAN STAR", 2, white);
    cut_text(im, PR_FERRYNAME, "STELLA MARIS", 3, black);
    cut_text(im, PR_NAME0, "ANNA PA 21", 2, white);
    cut_text(im, PR_NAME1, "SAN PIETRO", 2, white);
    cut_text(im, PR_NAME2, "MARIA PA 7", 2, black);
    /* draught marks: metres up the stem, each numbered, ticks between (cut out) */
    {
        const int *r = prop_rect[PR_DRAUGHT];
        static const char *const m[4] = { "14M", "12M", "10M", "8M" };
        c[0] = c[1] = c[2] = 1;
        rect(im, r[0], r[1], r[0] + r[2], r[1] + r[3], c, 0);
        for (k = 0; k < 4; k++) {
            int y0 = r[1] + k * 32;
            text(im, m[k], r[0] + 32, y0 + 9, 2, white);
            rect(im, r[0] + 22, y0 + 22, r[0] + 42, y0 + 24, white, 1);
        }
    }
    /* a small wheelhouse's windows: four panes in white frames, a little rake to the light */
    {
        const int *r = prop_rect[PR_WHEEL];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                int xx = x % 32, yy = y;
                if (yy > 6 && yy < 27 && xx > 3 && xx < 29) {
                    float t = (yy - 6) / 21.0f;
                    v3(c, lerpf(0.38f, 0.10f, t), lerpf(0.48f, 0.15f, t), lerpf(0.56f, 0.20f, t));
                    if (xx == 4 + (yy - 7) / 3 || xx == 5 + (yy - 7) / 3)
                        v3(c, 0.62f, 0.70f, 0.74f);     /* (a sky glint across the glass) */
                } else
                    memcpy(c, white, 12);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    /* a door: white, a porthole, its frame and handle */
    {
        const int *r = prop_rect[PR_DOOR];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                float dx = x - 16.0f, dy = y - 18.0f;
                if (x < 3 || x > 28 || y < 3)
                    v3(c, 0.55f, 0.57f, 0.58f);
                else if (dx * dx + dy * dy < 36)
                    v3(c, 0.16f, 0.22f, 0.28f);
                else if (dx * dx + dy * dy < 56)
                    v3(c, 0.45f, 0.46f, 0.48f);
                else if (x > 22 && x < 26 && y > 34 && y < 38)
                    v3(c, 0.25f, 0.25f, 0.27f);
                else
                    v3(c, 0.90f, 0.90f, 0.88f);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    /* a bridge's glass: one dark band with mullions, white over and under */
    {
        const int *r = prop_rect[PR_BRIDGE];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                if (y > 7 && y < 25 && x % 16 > 1) {
                    float t = (y - 7) / 18.0f;
                    v3(c, lerpf(0.30f, 0.08f, t), lerpf(0.38f, 0.12f, t), lerpf(0.46f, 0.17f, t));
                } else
                    memcpy(c, white, 12);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    /* hatch covers: steel panels with raised stiffeners across, painted (the vertex colour) */
    {
        const int *r = prop_rect[PR_HATCH];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                float g = fbm(x / 8.0f, y / 8.0f, 16, 233u, 2), k2 = 0.84f + 0.08f * g;
                if (x % 16 < 2)
                    k2 = 0.98f;
                else if (x % 16 == 2)
                    k2 *= 0.75f;
                if (y < 2 || y > r[3] - 3)
                    k2 = 0.62f;
                v3(c, k2, k2, k2);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    /* a net: a dark mesh with lighter knots, floats of orange here and there along its top */
    {
        const int *r = prop_rect[PR_NET];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                float g = fbm(x / 6.0f, y / 6.0f, 11, 234u, 3);
                int knot = (x % 6 == 0) || ((y + x / 3) % 6 == 0);
                v3(c, 0.16f + 0.10f * g, 0.30f + 0.12f * g, 0.32f + 0.10f * g);
                if (knot)
                    c[0] *= 1.5f, c[1] *= 1.4f, c[2] *= 1.3f;
                if (y < 6 && (x % 16) < 5)
                    v3(c, 0.95f, 0.45f, 0.12f);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    /* the ship's funnel: black top, a white band with a blue star line, the rest the line's red */
    {
        const int *r = prop_rect[PR_FUNNEL2];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                if (y < 8) v3(c, 0.10f, 0.10f, 0.11f);
                else if (y < 22) v3(c, 0.95f, 0.95f, 0.94f);
                else if (y < 28) v3(c, 0.12f, 0.24f, 0.55f);
                else v3(c, 0.74f, 0.16f, 0.13f);
                if (y >= 10 && y < 20 && abs(x % 16 - 8) + abs(y - 15) < 4)
                    v3(c, 0.12f, 0.24f, 0.55f);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
}

/* The land's regions of the atlas (harbgen.c): a pine (a tall trunk, its crown in layers) and an olive (a short
 * trunk, a round grey-green crown) as cut-outs, a rubble stone, a clock's face. */
static void paint_land_regions(gimage *im)
{
    float c[3];
    int x, y, k;
    for (k = 0; k < 2; k++) {
        const int *r = prop_rect[k ? PR_OLIVE : PR_TREE];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                float fx = (x + 0.5f) / r[2] * 2 - 1, fy = (y + 0.5f) / r[3], a = 0, g = fbm((r[0] + x) / 5.0f, (r[1] + y) / 5.0f, 103, 241u + k, 3);
                if (!k) {               /* the pine: the crown's tiers over a bare trunk */
                    float tier = fy * 4.0f - floorf(fy * 4.0f), wdt = (0.25f + 0.75f * fy) * (0.55f + 0.45f * tier) * 0.85f;
                    if (fy < 0.78f && fabsf(fx) < wdt * (0.85f + 0.3f * g))
                        a = 1, v3(c, lerpf(0.12f, 0.24f, g), lerpf(0.24f, 0.38f, g), lerpf(0.14f, 0.20f, g));
                    else if (fabsf(fx) < 0.07f && fy >= 0.6f)
                        a = 1, v3(c, 0.36f, 0.27f, 0.20f);
                } else {                /* the olive */
                    float dx = fx, dy = (fy - 0.40f) / 0.36f;
                    if (dx * dx + dy * dy < 0.80f + 0.45f * (g - 0.5f))
                        a = 1, v3(c, lerpf(0.36f, 0.56f, g), lerpf(0.42f, 0.60f, g), lerpf(0.32f, 0.44f, g));
                    else if (fabsf(fx + 0.05f * sinf(fy * 9)) < 0.08f && fy > 0.6f)
                        a = 1, v3(c, 0.40f, 0.34f, 0.26f);
                }
                if (!a)
                    v3(c, 0.3f, 0.4f, 0.3f);
                put(im, r[0] + x, r[1] + y, c, a);
            }
    }
    {   /* rubble stone: from the rubble texture */
        const int *r = prop_rect[PR_STONE];
        const gimage *rb = &images[HB_T_RUBBLE];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                get(rb, x * 3, y * 3, c);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
    {   /* a clock's face: white, its ring and hands dark */
        const int *r = prop_rect[PR_CLOCK];
        for (y = 0; y < r[3]; y++)
            for (x = 0; x < r[2]; x++) {
                float dx = x - 15.5f, dy = y - 15.5f, d = sqrtf(dx * dx + dy * dy);
                if (d > 14.5f) v3(c, 0.70f, 0.62f, 0.45f);
                else if (d > 12.5f) v3(c, 0.15f, 0.15f, 0.16f);
                else if ((fabsf(dx) < 1.0f && dy < 0 && dy > -10) || (fabsf(dy) < 1.0f && dx > 0 && dx < 7)) v3(c, 0.1f, 0.1f, 0.12f);
                else v3(c, 0.95f, 0.94f, 0.90f);
                put(im, r[0] + x, r[1] + y, c, 1);
            }
    }
}

static void paint_props(void)
{
    gimage *im = img(HB_T_PROPS, 512, 512, 4, HB_IMG_MIPMAP | HB_IMG_CUTOUT, HB_FMT_DXT5);
    float c[3];
    int x, y, k;
    for (y = 0; y < 512; y++)               /* opaque white everywhere first */
        for (x = 0; x < 512; x++) {
            v3(c, 0.95f, 0.95f, 0.94f);
            put(im, x, y, c, 1);
        }
    v3(c, 0.96f, 0.96f, 0.95f), prop_fill(im, PR_WHITE, c, 0.02f, 1);
    v3(c, 0.58f, 0.60f, 0.62f), prop_fill(im, PR_METAL, c, 0.08f, 2);
    v3(c, 0.55f, 0.32f, 0.20f), prop_fill(im, PR_RUST, c, 0.20f, 3);
    v3(c, 0.13f, 0.13f, 0.14f), prop_fill(im, PR_RUBBER, c, 0.10f, 4);
    v3(c, 0.66f, 0.50f, 0.34f), prop_fill(im, PR_WOOD, c, 0.12f, 5);
    v3(c, 0.80f, 0.72f, 0.52f), prop_fill(im, PR_ROPE, c, 0.18f, 6);
    v3(c, 0.62f, 0.66f, 0.62f), prop_fill(im, PR_DECK, c, 0.06f, 7);
    v3(c, 0.92f, 0.94f, 0.95f), prop_fill(im, PR_CRANE, c, 0.04f, 8);
    v3(c, 0.36f, 0.27f, 0.20f), prop_fill(im, PR_BARK, c, 0.25f, 9);
    v3(c, 0.98f, 0.97f, 0.93f), prop_fill(im, PR_SAIL, c, 0.03f, 10);
    v3(c, 0.98f, 0.96f, 0.86f), prop_fill(im, PR_LANTERN, c, 0.02f, 11);
    /* wood: planks */
    for (y = prop_rect[PR_WOOD][1]; y < prop_rect[PR_WOOD][1] + 64; y += 8)
        shade_rect(im, prop_rect[PR_WOOD][0], y, prop_rect[PR_WOOD][0] + 64, y + 1, 0.7f);
    /* leaves and pine: clumps over a darker shade, a cut-out edge never needed (closed crowns) */
    for (k = 0; k < 2; k++) {
        int what = k ? PR_PINE : PR_LEAVES;
        const int *r = prop_rect[what];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float g = fbm(x / 6.0f, y / 6.0f, 86, 120u + k, 3), t = smooth01((g - 0.3f) * 2.5f);
                if (k)
                    v3(c, lerpf(0.10f, 0.22f, t), lerpf(0.22f, 0.40f, t), lerpf(0.12f, 0.20f, t));
                else
                    v3(c, lerpf(0.20f, 0.44f, t), lerpf(0.34f, 0.62f, t), lerpf(0.14f, 0.26f, t));
                put(im, x, y, c, 1);
            }
    }
    /* glass: a dark blue-green with a highlight */
    {
        const int *r = prop_rect[PR_GLASS];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float t = (float)(y - r[1]) / r[3];
                v3(c, lerpf(0.50f, 0.18f, t), lerpf(0.62f, 0.26f, t), lerpf(0.70f, 0.32f, t));
                put(im, x, y, c, 1);
            }
    }
    /* the funnel: a red band and a white one over black */
    {
        const int *r = prop_rect[PR_FUNNEL];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                int yy = y - r[1];
                if (yy < 10) v3(c, 0.10f, 0.10f, 0.11f);
                else if (yy < 22) v3(c, 0.80f, 0.16f, 0.12f);
                else if (yy < 30) v3(c, 0.96f, 0.96f, 0.95f);
                else v3(c, 0.10f, 0.30f, 0.62f);
                put(im, x, y, c, 1);
            }
    }
    /* hazard stripes */
    {
        const int *r = prop_rect[PR_HAZARD];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                if (((x + y) / 8) & 1) v3(c, 0.12f, 0.12f, 0.12f);
                else v3(c, 0.95f, 0.78f, 0.12f);
                put(im, x, y, c, 1);
            }
    }
    /* a row of windows on white (the ferry's decks, wheelhouses) */
    {
        const int *r = prop_rect[PR_WINDOWS];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                int xx = (x - r[0]) % 32, yy = y - r[1];
                if (yy > 14 && yy < 46 && xx > 3 && xx < 29) {
                    float t = (yy - 14) / 32.0f;
                    v3(c, lerpf(0.46f, 0.14f, t), lerpf(0.56f, 0.20f, t), lerpf(0.66f, 0.28f, t));
                } else
                    v3(c, 0.96f, 0.96f, 0.95f);
                put(im, x, y, c, 1);
            }
    }
    /* portholes on white */
    {
        const int *r = prop_rect[PR_PORTHOLES];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float dx = (float)((x - r[0]) % 32) - 15.5f, dy = (float)(y - r[1]) - 31.5f, d = sqrtf(dx * dx + dy * dy);
                if (d < 8) v3(c, 0.18f, 0.24f, 0.30f);
                else if (d < 10) v3(c, 0.40f, 0.40f, 0.42f);
                else v3(c, 0.96f, 0.96f, 0.95f);
                put(im, x, y, c, 1);
            }
    }
    /* a railing: three bars and stanchions, the rest cut away */
    {
        const int *r = prop_rect[PR_RAIL];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                int yy = y - r[1], xx = (x - r[0]) % 32, bar = yy < 6 || (yy > 28 && yy < 33) || (yy > 56) || xx < 3;
                v3(c, 0.94f, 0.94f, 0.93f);
                put(im, x, y, c, bar ? 1.0f : 0.0f);
            }
    }
    /* awnings: stripes, red, blue and green on white, a scalloped edge at the bottom */
    for (k = 0; k < 3; k++) {
        static const float stripe[3][3] = { { 0.82f, 0.18f, 0.16f }, { 0.14f, 0.38f, 0.72f }, { 0.16f, 0.56f, 0.36f } };
        const int *r = prop_rect[PR_AWNING0 + k];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                int xx = x - r[0], yy = y - r[1], on = (xx / 16) & 1;
                float a = 1;
                if (on)
                    memcpy(c, stripe[k], 12);
                else
                    v3(c, 0.97f, 0.96f, 0.93f);
                if (yy > 52) {
                    float sc = 52 + 10 * sinf((xx % 16) / 16.0f * HB_PI);
                    if (yy > sc)
                        a = 0;
                }
                put(im, x, y, c, a);
            }
    }
    for (k = 0; k < 3; k++)
        gull(im, 320 + 64 * k, 448, k);
    paint_boat_regions(im);
    paint_land_regions(im);
}

/* ---- Sky, sun, water ---------------------------------------------------------------------------------------- */
/* Fair-weather cumulus: 2 x 2 sheets of 256 x 128, each a heap of puffs on a flat base, white tops to a cool grey
 * base, alpha their cover with a soft edge. */
static void paint_clouds(void)
{
    gimage *im = img(HB_T_CLOUD, 512, 256, 4, HB_IMG_MIPMAP | HB_IMG_CLAMP, HB_FMT_DXT5);
    int v, x, y, k;
    for (v = 0; v < 4; v++) {
        int ox = (v & 1) * 256, oy = (v >> 1) * 128;
        float px[14], py[14], pr[14];
        int np = 8 + (int)(hashf((uint32_t)v, 130) * 5);
        for (k = 0; k < np; k++) {
            float t = (k + 0.5f) / np;
            px[k] = 30 + 196 * t + 14 * (hashf((uint32_t)v, 131 + k) - 0.5f);
            pr[k] = (18 + 26 * sinf(t * HB_PI) * (0.7f + 0.6f * hashf((uint32_t)v, 150 + k)));
            py[k] = 100 - pr[k] * (0.5f + 0.5f * hashf((uint32_t)v, 170 + k));
        }
        for (y = 0; y < 128; y++)
            for (x = 0; x < 256; x++) {
                float cover = 0, top = 1e9f, c[3], a, shade;
                for (k = 0; k < np; k++) {
                    float dx = x - px[k], dy = y - py[k], d = sqrtf(dx * dx + dy * dy) / pr[k];
                    float m = clampf((1.08f - d) * 5.0f, 0, 1);
                    if (m > cover)
                        cover = m;
                    if (d < 1.0f) {
                        float t = (dy / pr[k] + 1) * 0.5f;     /* 0 at the puff's top */
                        if (t < top) top = t;
                    }
                }
                if (y > 102)                    /* the flat base */
                    cover *= clampf((110 - y) / 8.0f, 0, 1);
                cover *= 0.85f + 0.15f * fbm((ox + x) / 12.0f, (oy + y) / 12.0f, 43, 180u + v, 3);
                shade = clampf((float)(y - 20) / 90.0f, 0, 1);
                shade = shade * shade;
                v3(c, lerpf(1.0f, 0.72f, shade), lerpf(1.0f, 0.76f, shade), lerpf(1.0f, 0.84f, shade));
                a = clampf(cover, 0, 1);
                if (x < 6 || x > 249 || y < 6 || y > 121)      /* (clear borders: no bleeding between the sheets) */
                    a = 0;
                put(im, ox + x, oy + y, c, a);
            }
    }
}

static void paint_glow(void)
{
    gimage *im = img(HB_T_GLOW, 64, 64, 3, HB_IMG_MIPMAP | HB_IMG_CLAMP, HB_FMT_DXT1);
    int x, y;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float dx = (x - 31.5f) / 32, dy = (y - 31.5f) / 32, d = sqrtf(dx * dx + dy * dy), k, c[3];
            k = expf(-d * d * 7.0f) + 0.6f * clampf(1 - d * 6, 0, 1);
            k *= clampf((1 - d) * 4, 0, 1);
            v3(c, k, k * 0.97f, k * 0.90f);
            put(im, x, y, c, 1);
        }
}

/* The ripples: a tiling height of wavelets (whole periods across the tile) in many directions, most running with a
 * light breeze, their crests sharper than their troughs, over a ridged noise (the crossing chop's crests), and a
 * little fine roughness; the normal map scaled to a slope of about 0.22 (the facets that move the Fresnel term per
 * pixel and catch the sun). The sparkle's threshold: 1 (never) but at sparse seeds, each its own (a glint where
 * the facet there turns to the half-way vector), its levels keeping the seeds (IMG_MINMIP): far off they gather. */
static void paint_water(void)
{
    const int N = 256, NW = 28;
    gimage *nm = img(HB_N_WATER, N, N, 3, HB_IMG_MIPMAP | IMG_NORMAL, HB_FMT_RGB);
    gimage *sp = img(HB_T_SPARK, 128, 128, 3, HB_IMG_MIPMAP | IMG_MINMIP, HB_FMT_RGB);
    float *h = (float *)malloc(sizeof(float) * N * N);
    int wv[28][2];
    float wa[28], wp[28];
    double ss = 0;
    int x, y, k;
    for (k = 0; k < NW; k++) {          /* each wavelet: a whole wave vector 3 to 18 across, mostly up the tile */
        float ang = (hashf((uint32_t)k, 221) - 0.5f) * (k % 4 == 3 ? 5.6f : 2.2f) + 1.35f;
        float mag = 3.0f + 15.0f * powf(hashf((uint32_t)k, 222), 1.4f);
        wv[k][0] = (int)lrintf(mag * cosf(ang));
        wv[k][1] = (int)lrintf(mag * sinf(ang));
        if (!wv[k][0] && !wv[k][1])
            wv[k][1] = 3;
        wa[k] = (0.6f + 0.8f * hashf((uint32_t)k, 223)) / sqrtf((float)(wv[k][0] * wv[k][0] + wv[k][1] * wv[k][1]));
        wp[k] = 6.2832f * hashf((uint32_t)k, 224);
    }
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            float v = 0, u = (float)x / N, w = (float)y / N, r;
            for (k = 0; k < NW; k++) {
                float ph = 2 * HB_PI * (wv[k][0] * u + wv[k][1] * w) + wp[k];
                v += wa[k] * (expf(0.9f * sinf(ph)) - 1.2f);    /* (crests sharper than troughs) */
            }
            r = 1.0f - fabsf(2.0f * fbm(u * 8, w * 8, 8, 191u, 3) - 1.0f);       /* the ridges */
            v += 0.11f * r * r;
            v += 0.012f * (fbm(u * 32, w * 32, 32, 190u, 2) - 0.5f);
            h[y * N + x] = v;
        }
    for (y = 0; y < N; y++)                 /* (the slopes' spread, to scale the map to the one wanted) */
        for (x = 0; x < N; x++) {
            float dx = 0.5f * (h[y * N + (x + 1) % N] - h[y * N + (x + N - 1) % N]);
            float dy = 0.5f * (h[((y + 1) % N) * N + x] - h[((y + N - 1) % N) * N + x]);
            ss += dx * dx + dy * dy;
        }
    normals_from(nm, h, 0.22f / (float)sqrt(ss / (N * N)));
    free(h);
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            float c[3], t = 1.0f;
            uint32_t q = (uint32_t)((y >> 1) * 64 + (x >> 1));      /* (seeds of 2 x 2 texels, about one in 11) */
            if (hashf(q, 202) < 0.09f)
                t = 0.80f + 0.14f * hashf(q, 203);
            v3(c, t, t, t);
            put(sp, x, y, c, 1);
        }
}

/* Foam: a lace of bubbles' edges (a tiling Voronoi's borders) over drifting patches, white, alpha its cover (about
 * half); tiles both ways (the bands' vertices fade it out from the wall). */
static void paint_foam(void)
{
    const int N = 128, G = 9;
    gimage *im = img(HB_T_FOAM, N, N, 4, HB_IMG_MIPMAP, HB_FMT_DXT5);
    int x, y;
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            float f1 = 1e9f, f2 = 1e9f, cs = (float)N / G, lace, patch, a, c[3];
            int i, j;
            for (j = -1; j <= 1; j++)
                for (i = -1; i <= 1; i++) {
                    int gx = (int)(x / cs) + i, gy = (int)(y / cs) + j, wx = (gx + G) % G, wy = (gy + G) % G;
                    float px = (gx + 0.1f + 0.8f * hashf((uint32_t)(wy * G + wx), 211)) * cs;
                    float py = (gy + 0.1f + 0.8f * hashf((uint32_t)(wy * G + wx), 212)) * cs;
                    float d = sqrtf((x - px) * (x - px) + (y - py) * (y - py));
                    if (d < f1)
                        f2 = f1, f1 = d;
                    else if (d < f2)
                        f2 = d;
                }
            lace = 1.0f - smooth01((f2 - f1) / 4.5f);
            patch = fbm((float)x / N * 4, (float)y / N * 4, 4, 213u, 3);
            a = clampf(0.30f + 0.75f * lace + 1.5f * (patch - 0.5f), 0, 1);
            v3(c, 0.97f, 0.985f, 0.99f);
            put(im, x, y, c, a);
        }
}

/* The far land's detail: fine grain only (grass, scrub and stones a few texels across), mid grey-green, no broad
 * patches to repeat (the macro texture has those), 40 m a tile. */
static void paint_land(void)
{
    const int N = 256;
    gimage *im = img(HB_T_LAND, N, N, 3, HB_IMG_MIPMAP, HB_FMT_DXT1);
    int x, y;
    for (y = 0; y < N; y++)
        for (x = 0; x < N; x++) {
            float g = fbm(x / 6.0f, y / 6.0f, 43, 251u, 3), sp = hashf((uint32_t)(y * N + x), 252), c[3], k;
            k = 0.86f + 0.20f * g + (sp > 0.93f ? 0.12f : sp < 0.06f ? -0.12f : 0);
            v3(c, 0.62f * k, 0.62f * k, 0.44f * k);
            if (g < 0.36f)
                c[0] *= 0.82f, c[1] *= 0.92f, c[2] *= 0.86f;        /* (a scrubby tuft) */
            put(im, x, y, c, 1);
        }
}

void paint_textures(void)
{
    nimages = HB_T_COUNT;
    paint_ashlar();
    paint_rubble();
    paint_containers();
    paint_paving();
    paint_asphalt();
    paint_grass();
    paint_facades();
    paint_roof();
    paint_sheds();
    paint_props();
    paint_clouds();
    paint_glow();
    paint_water();
    paint_foam();
    paint_land();
}

float tex_albedo(int tex, float *rgb)
{
    const gimage *im = &images[tex];
    double s[3] = { 0, 0, 0 };
    long n = (long)im->w * im->h, i;
    for (i = 0; i < n; i++) {
        s[0] += im->px[i * im->bpp];
        s[1] += im->px[i * im->bpp + 1];
        s[2] += im->px[i * im->bpp + 2];
    }
    rgb[0] = (float)(s[0] / n / 255.0);
    rgb[1] = (float)(s[1] / n / 255.0);
    rgb[2] = (float)(s[2] / n / 255.0);
    return (rgb[0] + rgb[1] + rgb[2]) / 3;
}
