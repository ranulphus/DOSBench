/* hbdxt.c - harbgen's mipmap levels and S3TC blocks (hb.h): a range-fit encoder. Each 4x4 block's colours are
 * fitted by their principal axis (the covariance's, by power iteration), the end points the extremes of their
 * projections on it, rounded to RGB565, every texel the nearest of the four colours; DXT5's alpha by its own
 * extremes over eight levels. Always four-colour blocks (the first end point the greater), which DXT1 and DXT5
 * decode alike. Integer and float arithmetic in a fixed order: the same bytes on every host. */
#include "hb.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static unsigned to565(const float c[3])
{
    int r = (int)(clampf(c[0], 0, 255) * 31.0f / 255.0f + 0.5f), g = (int)(clampf(c[1], 0, 255) * 63.0f / 255.0f + 0.5f);
    int b = (int)(clampf(c[2], 0, 255) * 31.0f / 255.0f + 0.5f);
    return (unsigned)(r << 11 | g << 5 | b);
}

static void from565(unsigned v, int c[3])
{
    int r = (int)(v >> 11) & 31, g = (int)(v >> 5) & 63, b = (int)v & 31;
    c[0] = r << 3 | r >> 2;
    c[1] = g << 2 | g >> 4;
    c[2] = b << 3 | b >> 2;
}

/* the colour half of a block: 8 bytes */
static void colour_block(const uint8_t px[16][4], uint8_t out[8])
{
    float mean[3] = { 0, 0, 0 }, cov[6] = { 0, 0, 0, 0, 0, 0 }, ax[3] = { 1, 1, 1 }, lo = 1e9f, hi = -1e9f, e0[3], e1[3];
    int k, i, pal[4][3];
    unsigned c0, c1;
    uint32_t bits = 0;
    for (i = 0; i < 16; i++)
        for (k = 0; k < 3; k++)
            mean[k] += px[i][k] / 16.0f;
    for (i = 0; i < 16; i++) {
        float d[3];
        for (k = 0; k < 3; k++)
            d[k] = px[i][k] - mean[k];
        cov[0] += d[0] * d[0], cov[1] += d[0] * d[1], cov[2] += d[0] * d[2];
        cov[3] += d[1] * d[1], cov[4] += d[1] * d[2], cov[5] += d[2] * d[2];
    }
    for (i = 0; i < 8; i++) {           /* power iteration: the principal axis */
        float n[3];
        n[0] = cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2];
        n[1] = cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2];
        n[2] = cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2];
        if (norm3(n) < 1e-6f)
            break;
        memcpy(ax, n, 12);
    }
    norm3(ax);
    for (i = 0; i < 16; i++) {
        float t = (px[i][0] - mean[0]) * ax[0] + (px[i][1] - mean[1]) * ax[1] + (px[i][2] - mean[2]) * ax[2];
        if (t < lo) lo = t;
        if (t > hi) hi = t;
    }
    for (k = 0; k < 3; k++) {
        e0[k] = mean[k] + ax[k] * hi;
        e1[k] = mean[k] + ax[k] * lo;
    }
    c0 = to565(e0);
    c1 = to565(e1);
    if (c0 < c1) {
        unsigned t = c0;
        c0 = c1;
        c1 = t;
    }
    from565(c0, pal[0]);
    from565(c1, pal[1]);
    for (k = 0; k < 3; k++) {
        pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
        pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
    }
    if (c0 != c1)
        for (i = 15; i >= 0; i--) {
            int best = 0, bd = 1 << 30, j;
            for (j = 0; j < 4; j++) {
                int dr = px[i][0] - pal[j][0], dg = px[i][1] - pal[j][1], db = px[i][2] - pal[j][2];
                int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                if (d < bd) {
                    bd = d;
                    best = j;
                }
            }
            bits = bits << 2 | (uint32_t)best;
        }
    out[0] = (uint8_t)c0;
    out[1] = (uint8_t)(c0 >> 8);
    out[2] = (uint8_t)c1;
    out[3] = (uint8_t)(c1 >> 8);
    for (k = 0; k < 4; k++)
        out[4 + k] = (uint8_t)(bits >> (8 * k));
}

void dxt1_block(const uint8_t rgba[16][4], uint8_t out[8])
{
    colour_block(rgba, out);
}

void dxt5_block(const uint8_t rgba[16][4], uint8_t out[16])
{
    int lo = 255, hi = 0, i, pal[8];
    uint64_t bits = 0;
    for (i = 0; i < 16; i++) {
        if (rgba[i][3] < lo) lo = rgba[i][3];
        if (rgba[i][3] > hi) hi = rgba[i][3];
    }
    out[0] = (uint8_t)hi;
    out[1] = (uint8_t)lo;
    pal[0] = hi;
    pal[1] = lo;
    for (i = 1; i < 7; i++)             /* eight levels (hi > lo); hi == lo: every index 0 */
        pal[i + 1] = ((7 - i) * hi + i * lo) / 7;
    if (hi > lo)
        for (i = 15; i >= 0; i--) {
            int best = 0, bd = 1 << 30, j;
            for (j = 0; j < 8; j++) {
                int d = abs(rgba[i][3] - pal[j]);
                if (d < bd) {
                    bd = d;
                    best = j;
                }
            }
            bits = bits << 3 | (uint64_t)best;
        }
    for (i = 0; i < 6; i++)
        out[2 + i] = (uint8_t)(bits >> (8 * i));
    colour_block(rgba, out + 8);
}

/* the next level down: a 2x2 box filter (a cut-out's alpha kept 0 or 255; a normal map's texels renormalised) */
static uint8_t *half(const uint8_t *src, int w, int h, int bpp, int flags)
{
    int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1, x, y, k;
    uint8_t *dst = (uint8_t *)malloc((size_t)nw * nh * bpp);
    for (y = 0; y < nh; y++)
        for (x = 0; x < nw; x++) {
            int sx = x * 2, sy = y * 2, sx1 = sx + 1 < w ? sx + 1 : sx, sy1 = sy + 1 < h ? sy + 1 : sy;
            uint8_t *o = dst + ((size_t)y * nw + x) * bpp;
            for (k = 0; k < bpp; k++) {
                int a = src[((size_t)sy * w + sx) * bpp + k], b = src[((size_t)sy * w + sx1) * bpp + k],
                    c = src[((size_t)sy1 * w + sx) * bpp + k], d = src[((size_t)sy1 * w + sx1) * bpp + k];
                if (flags & IMG_MINMIP) {       /* (half way to the least: the sparkle's seeds kept far off) */
                    int m = a < b ? a : b;
                    m = m < c ? m : c;
                    m = m < d ? m : d;
                    o[k] = (uint8_t)((m + (a + b + c + d + 2) / 4 + 1) / 2);
                } else
                    o[k] = (uint8_t)((a + b + c + d + 2) / 4);
            }
            if ((flags & HB_IMG_CUTOUT) && bpp == 4)
                o[3] = o[3] >= 128 ? 255 : 0;
            if (flags & IMG_NORMAL) {
                float n[3];
                for (k = 0; k < 3; k++)
                    n[k] = (o[k] - 128) / 127.0f;
                if (norm3(n) > 0)
                    for (k = 0; k < 3; k++)
                        o[k] = (uint8_t)clampf(128.0f + 127.0f * n[k] + 0.5f, 0, 255);
            }
        }
    return dst;
}

static void encode_level(const uint8_t *px, int w, int h, int bpp, int fmt, uint8_t *out)
{
    int bx, by, x, y;
    for (by = 0; by < h; by += 4)
        for (bx = 0; bx < w; bx += 4) {
            uint8_t blk[16][4];
            for (y = 0; y < 4; y++)
                for (x = 0; x < 4; x++) {
                    const uint8_t *s = px + ((size_t)(by + y < h ? by + y : h - 1) * w + (bx + x < w ? bx + x : w - 1)) * bpp;
                    blk[y * 4 + x][0] = s[0];
                    blk[y * 4 + x][1] = s[1];
                    blk[y * 4 + x][2] = s[2];
                    blk[y * 4 + x][3] = bpp == 4 ? s[3] : 255;
                }
            if (fmt == HB_FMT_DXT1) {
                dxt1_block(blk, out);
                out += 8;
            } else {
                dxt5_block(blk, out);
                out += 16;
            }
        }
}

static size_t level_bytes(int w, int h, int fmt)
{
    if (fmt == HB_FMT_RGB)
        return (size_t)w * h * 3;
    return (size_t)((w + 3) / 4) * ((h + 3) / 4) * (fmt == HB_FMT_DXT1 ? 8 : 16);
}

uint8_t *encode_levels(const gimage *im, int fmt, int mip, uint32_t *size, int *levels)
{
    size_t total = 0, off = 0;
    int w = im->w, h = im->h, n = 0, k;
    uint8_t *out, *cur = im->px, *next;
    for (;;) {                          /* the bytes first */
        total += level_bytes(w, h, fmt);
        n++;
        if (!mip || (w == 1 && h == 1))
            break;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    out = (uint8_t *)calloc(total, 1);
    w = im->w, h = im->h;
    for (k = 0; k < n; k++) {
        if (fmt == HB_FMT_RGB) {
            size_t i;
            for (i = 0; i < (size_t)w * h; i++)
                memcpy(out + off + i * 3, cur + i * im->bpp, 3);
        } else
            encode_level(cur, w, h, im->bpp, fmt, out + off);
        off += level_bytes(w, h, fmt);
        if (k + 1 < n) {
            next = half(cur, w, h, im->bpp, im->flags);
            if (cur != im->px)
                free(cur);
            cur = next;
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
    }
    if (cur != im->px)
        free(cur);
    *size = (uint32_t)total;
    *levels = n;
    return out;
}
