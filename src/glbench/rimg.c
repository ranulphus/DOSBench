/* rimg.c - textures made on the host (rimg.h). */
#include "rimg.h"
#include <string.h>

static uint32_t hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

void ri_checker(uint8_t *p, int w, int h, int cells, uint32_t a, uint32_t b, int seed)
{
    int x, y, k;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++, p += 4) {
            uint32_t c = (((x * cells / w) + (y * cells / h)) & 1) ? b : a;
            int shade = 200 + (x * 55) / w;                     /* 200..255: a gradient across */
            int grain = (int)(hash((uint32_t)(y * w + x) ^ (uint32_t)seed * 0x9E3779B9u) & 15) - 8;
            for (k = 0; k < 3; k++) {
                int v = (int)((c >> (16 - 8 * k)) & 255) * shade / 255 + grain;
                p[k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
            }
            p[3] = 255;
        }
}

void ri_noise(uint8_t *p, int w, int h, int cells, int lo, int hi, int seed)
{
    int x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++, p += 4) {
            /* lattice point (i, j), fraction (fx, fy) in 1/256ths; the lattice wraps so the image tiles */
            int gx = x * cells * 256 / w, gy = y * cells * 256 / h;
            int i = gx >> 8, j = gy >> 8, fx = gx & 255, fy = gy & 255;
            int i1 = (i + 1) % cells, j1 = (j + 1) % cells, s = seed * 977;
            int v00 = (int)(hash((uint32_t)(j * cells + i + s)) & 255);
            int v10 = (int)(hash((uint32_t)(j * cells + i1 + s)) & 255);
            int v01 = (int)(hash((uint32_t)(j1 * cells + i + s)) & 255);
            int v11 = (int)(hash((uint32_t)(j1 * cells + i1 + s)) & 255);
            int top = v00 * (256 - fx) + v10 * fx, bot = v01 * (256 - fx) + v11 * fx;
            int v = (top * (256 - fy) + bot * fy) >> 16;        /* 0..255 */
            p[0] = p[1] = p[2] = (uint8_t)(lo + (hi - lo) * v / 255);
            p[3] = 255;
        }
}

static int isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

void ri_bumps(uint8_t *p, int w, int h, int cells)
{
    int cw = w / cells > 0 ? w / cells : 1, ch = h / cells > 0 ? h / cells : 1;
    int r2 = (cw < ch ? cw : ch) * 7 / 8;          /* twice the radius, in texels */
    int x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++, p += 4) {
            /* twice the offset from the cell's centre (texel centres: odd numbers) */
            int u = 2 * (x % cw) + 1 - cw, v = 2 * (y % ch) + 1 - ch, nx = 0, ny = 0, nz = 127;
            if (r2 > 0 && u * u + v * v < r2 * r2) {
                nx = u * 127 / r2;
                ny = v * 127 / r2;                  /* (row y is the texture's t: tangent space's y) */
                nz = isqrt(127 * 127 - nx * nx - ny * ny);
            }
            p[0] = (uint8_t)(128 + nx);
            p[1] = (uint8_t)(128 + ny);
            p[2] = (uint8_t)(128 + nz);
            p[3] = 255;
        }
}

size_t ri_dxt1_size(int w, int h)
{
    return (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4) * 8;
}

static unsigned to565(const int c[3])
{
    return (unsigned)(((c[0] * 31 + 127) / 255) << 11 | ((c[1] * 63 + 127) / 255) << 5 | (c[2] * 31 + 127) / 255);
}

static void from565(unsigned v, int c[3])
{
    int r = (int)(v >> 11) & 31, g = (int)(v >> 5) & 63, b = (int)v & 31;
    c[0] = r << 3 | r >> 2;
    c[1] = g << 2 | g >> 4;
    c[2] = b << 3 | b >> 2;
}

void ri_dxt1(const uint8_t *rgba, int w, int h, uint8_t *out)
{
    int bx, by, x, y, k;
    for (by = 0; by < h; by += 4)
        for (bx = 0; bx < w; bx += 4) {
            int px[16][3], lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 }, pal[4][3];
            unsigned c0, c1, t;
            uint32_t bits = 0;
            for (y = 0; y < 4; y++)
                for (x = 0; x < 4; x++) {
                    const uint8_t *s = rgba + ((size_t)(by + y < h ? by + y : h - 1) * w +
                                               (size_t)(bx + x < w ? bx + x : w - 1)) * 4;
                    for (k = 0; k < 3; k++) {
                        px[y * 4 + x][k] = s[k];
                        if (s[k] < lo[k]) lo[k] = s[k];
                        if (s[k] > hi[k]) hi[k] = s[k];
                    }
                }
            c0 = to565(hi);
            c1 = to565(lo);
            if (c0 < c1) {                      /* four-colour blocks need c0 > c1 */
                t = c0; c0 = c1; c1 = t;
            }
            from565(c0, pal[0]);
            from565(c1, pal[1]);
            for (k = 0; k < 3; k++) {
                pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3;
                pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
            }
            if (c0 != c1)                       /* (equal: one colour, every index 0) */
                for (x = 15; x >= 0; x--) {
                    int best = 0, bd = 1 << 30, i;
                    for (i = 0; i < 4; i++) {
                        int dr = px[x][0] - pal[i][0], dg = px[x][1] - pal[i][1], db = px[x][2] - pal[i][2];
                        int d = dr * dr + dg * dg + db * db;
                        if (d < bd) {
                            bd = d;
                            best = i;
                        }
                    }
                    bits = bits << 2 | (uint32_t)best;       /* texel 0 ends in the lowest bits */
                }
            out[0] = (uint8_t)c0;
            out[1] = (uint8_t)(c0 >> 8);
            out[2] = (uint8_t)c1;
            out[3] = (uint8_t)(c1 >> 8);
            for (k = 0; k < 4; k++)
                out[4 + k] = (uint8_t)(bits >> (8 * k));
            out += 8;
        }
}
