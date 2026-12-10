/* cgpaint.c - GCANY's textures, painted by code (cg.h): every one square and at most 256 x 256, bold and bright
 * enough to keep through 16-bit colour (and RGB555), the repeating ones tiling, the cut-outs one bit of alpha
 * with their edge colours spread under the transparent texels (no dark fringes when filtered). */
#include "cg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cimage images[GC_T_COUNT];

/* ---- A float canvas ---------------------------------------------------------------------------------------- */
typedef struct canvas { int w, h; float *c; } canvas;

static canvas cv_new(int w, int h, float r, float g, float b, float a)
{
    canvas c;
    int i;
    c.w = w, c.h = h;
    c.c = (float *)malloc((size_t)w * h * 4 * sizeof(float));
    for (i = 0; i < w * h; i++)
        c.c[i * 4] = r, c.c[i * 4 + 1] = g, c.c[i * 4 + 2] = b, c.c[i * 4 + 3] = a;
    return c;
}

static float *px(canvas *c, int x, int y)
{
    x = ((x % c->w) + c->w) % c->w;
    y = ((y % c->h) + c->h) % c->h;
    return c->c + ((size_t)y * c->w + x) * 4;
}

static void put(canvas *c, int x, int y, const float *rgb, float a)
{
    float *p = px(c, x, y);
    int k;
    a = clampf(a, 0, 1);
    for (k = 0; k < 3; k++)
        p[k] = lerpf(p[k], rgb[k], a);
}

static void put_a(canvas *c, int x, int y, const float *rgb, float cover)
{
    float *p = px(c, x, y);
    int k;
    cover = clampf(cover, 0, 1);
    if (cover <= 0)
        return;
    for (k = 0; k < 3; k++)
        p[k] = p[3] > 0 ? lerpf(p[k], rgb[k], cover) : rgb[k];
    p[3] = p[3] > cover ? p[3] : cover;
}

static void mul(canvas *c, int x, int y, float k)
{
    float *p = px(c, x, y);
    p[0] *= k, p[1] *= k, p[2] *= k;
}

static void col(uint32_t rgb, float *o) { rgb_f(rgb, o); }

static void rect(canvas *c, float x0, float y0, float x1, float y1, uint32_t rgb)
{
    float cc[3];
    int x, y;
    col(rgb, cc);
    for (y = (int)floorf(y0); y < (int)ceilf(y1); y++)
        for (x = (int)floorf(x0); x < (int)ceilf(x1); x++) {
            float cx = fminf(x + 1, x1) - fmaxf(x, x0), cy = fminf(y + 1, y1) - fmaxf(y, y0);
            put(c, x, y, cc, clampf(cx, 0, 1) * clampf(cy, 0, 1));
        }
}

/* an opaque shape into a cut-out canvas: a disc, an ellipse, a capsule between two points */
static void blob_a(canvas *c, float cx, float cy, float rx, float ry, uint32_t rgb)
{
    float cc[3];
    int x, y;
    col(rgb, cc);
    for (y = (int)(cy - ry - 1); y <= (int)(cy + ry + 1); y++)
        for (x = (int)(cx - rx - 1); x <= (int)(cx + rx + 1); x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry, d = sqrtf(dx * dx + dy * dy);
            float k = clampf((1 - d) * fminf(rx, ry) + 0.5f, 0, 1);
            if (k > 0)
                put_a(c, x, y, cc, k);
        }
}

static void capsule_a(canvas *c, float x0, float y0, float x1, float y1, float r, uint32_t rgb)
{
    float cc[3], ux = x1 - x0, uy = y1 - y0, uu = ux * ux + uy * uy;
    int x, y;
    col(rgb, cc);
    for (y = (int)(fminf(y0, y1) - r - 1); y <= (int)(fmaxf(y0, y1) + r + 1); y++)
        for (x = (int)(fminf(x0, x1) - r - 1); x <= (int)(fmaxf(x0, x1) + r + 1); x++) {
            float px_ = x + 0.5f - x0, py_ = y + 0.5f - y0, t = uu > 0 ? clampf((px_ * ux + py_ * uy) / uu, 0, 1) : 0;
            float dx = px_ - ux * t, dy = py_ - uy * t, d = sqrtf(dx * dx + dy * dy);
            float k = clampf(r - d + 0.5f, 0, 1);
            if (k > 0)
                put_a(c, x, y, cc, k);
        }
}

/* a line (opaque colour over what's there), width w */
static void line(canvas *c, float x0, float y0, float x1, float y1, float w, uint32_t rgb, float a)
{
    float cc[3], ux = x1 - x0, uy = y1 - y0, uu = ux * ux + uy * uy;
    int x, y;
    col(rgb, cc);
    for (y = (int)(fminf(y0, y1) - w - 1); y <= (int)(fmaxf(y0, y1) + w + 1); y++)
        for (x = (int)(fminf(x0, x1) - w - 1); x <= (int)(fmaxf(x0, x1) + w + 1); x++) {
            float px_ = x + 0.5f - x0, py_ = y + 0.5f - y0, t = uu > 0 ? clampf((px_ * ux + py_ * uy) / uu, 0, 1) : 0;
            float dx = px_ - ux * t, dy = py_ - uy * t, d = sqrtf(dx * dx + dy * dy);
            float k = clampf(w * 0.5f - d + 0.5f, 0, 1);
            if (k > 0)
                put(c, x, y, cc, k * a);
        }
}

/* Cut-outs: alpha to one bit, and the colours of opaque texels spread into the transparent ones round them (so
 * filtering and mipmaps never pull in black). */
static void cutout_finish(canvas *c, int x0, int y0, int x1, int y1)
{
    int x, y, pass;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float *p = px(c, x, y);
            p[3] = p[3] >= 0.5f ? 1.0f : 0.0f;
        }
    for (pass = 0; pass < 8; pass++) {
        float *tmp = (float *)malloc((size_t)(x1 - x0) * (y1 - y0) * 4 * sizeof(float));
        for (y = y0; y < y1; y++)
            for (x = x0; x < x1; x++) {
                float *p = px(c, x, y), *o = tmp + ((size_t)(y - y0) * (x1 - x0) + (x - x0)) * 4, s[3] = { 0, 0, 0 }, n = 0;
                int dx, dy, k;
                memcpy(o, p, 16);
                if (p[3] > 0 || (pass > 0 && p[3] < 0))
                    continue;
                for (dy = -1; dy <= 1; dy++)
                    for (dx = -1; dx <= 1; dx++) {
                        int xx = x + dx, yy = y + dy;
                        float *q;
                        if (xx < x0 || yy < y0 || xx >= x1 || yy >= y1)
                            continue;
                        q = px(c, xx, yy);
                        if (q[3] != 0) {
                            for (k = 0; k < 3; k++)
                                s[k] += q[k];
                            n++;
                        }
                    }
                if (n > 0) {
                    for (k = 0; k < 3; k++)
                        o[k] = s[k] / n;
                    o[3] = -1;          /* (filled: transparent, its colour set) */
                }
            }
        for (y = y0; y < y1; y++)
            for (x = x0; x < x1; x++)
                memcpy(px(c, x, y), tmp + ((size_t)(y - y0) * (x1 - x0) + (x - x0)) * 4, 16);
        free(tmp);
    }
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float *p = px(c, x, y);
            if (p[3] < 0)
                p[3] = 0;
        }
}

static void to_image(int slot, canvas *c, int bpp, int flags)
{
    cimage *im = &images[slot];
    int i, k;
    im->w = c->w, im->h = c->h, im->bpp = bpp, im->flags = flags;
    im->px = (uint8_t *)malloc((size_t)c->w * c->h * bpp);
    for (i = 0; i < c->w * c->h; i++)
        for (k = 0; k < bpp; k++)
            im->px[(size_t)i * bpp + k] = (uint8_t)(clampf(c->c[i * 4 + k], 0, 1) * 255 + 0.5f);
    free(c->c);
}

/* ---- A small font for the signs (5 x 7) ------------------------------------------------------------------- */
static const struct { char ch; uint8_t rows[7]; } font[] = {
    { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } }, { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } }, { 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } }, { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } }, { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } },
    { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } }, { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } },
    { 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } }, { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
    { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } }, { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } }, { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'Y', { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 } },
    { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 } }, { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { ' ', { 0, 0, 0, 0, 0, 0, 0 } },
};

static void text(canvas *c, const char *s, float x, float y, float scale, uint32_t rgb)
{
    for (; *s; s++, x += 6 * scale) {
        int f, r, b;
        for (f = 0; f < (int)(sizeof font / sizeof font[0]); f++)
            if (font[f].ch == *s)
                break;
        if (f == (int)(sizeof font / sizeof font[0]))
            continue;
        for (r = 0; r < 7; r++)
            for (b = 0; b < 5; b++)
                if (font[f].rows[r] & (0x10 >> b))
                    rect(c, x + b * scale, y + r * scale, x + (b + 1) * scale, y + (r + 1) * scale, rgb);
    }
}

static float tile_noise(float x, float y, int period, int oct, uint32_t seed)
{
    float s = 0, a = 0.5f, n = 0;
    int k, p = period;
    for (k = 0; k < oct; k++) {
        s += a * vnoise(x * p, y * p, p, seed + (uint32_t)k * 31u);
        n += a;
        a *= 0.5f;
        p *= 2;
    }
    return s / n;
}

/* ---- The strata ---------------------------------------------------------------------------------------------- */
static void paint_rock(void)
{
    const int W = 256, H = 256;
    canvas c = cv_new(W, H, 0.9f, 0.7f, 0.5f, 1);
    /* bands from the top down: thickness (texels) and colour; cliff-formers pale and massive, slope-formers red
     * and thin-bedded */
    static const struct { int t; uint32_t rgb; int kind; } bands[] = {
        { 14, 0xF6E2C4u, 0 }, { 4, 0xE8B488u, 1 }, { 22, 0xF2CFA2u, 2 }, { 3, 0xC8705Au, 1 }, { 8, 0xE89C6Cu, 1 },
        { 5, 0xD47E5Cu, 1 }, { 18, 0xEEB282u, 2 }, { 3, 0xB0645Au, 1 }, { 26, 0xE49466u, 0 }, { 6, 0xF4D2AEu, 1 },
        { 4, 0xC86A50u, 1 }, { 9, 0xDC8A60u, 1 }, { 3, 0xA65C54u, 1 }, { 20, 0xF0C090u, 2 }, { 5, 0xD07254u, 1 },
        { 12, 0xE2905Eu, 0 }, { 4, 0xF6DCB8u, 1 }, { 30, 0xDE8660u, 0 }, { 7, 0xC66A52u, 1 }, { 13, 0xEAA676u, 2 },
    };
    int nb = (int)(sizeof bands / sizeof bands[0]), x, y, b, tot = 0;
    int start[32];
    for (b = 0; b < nb; b++)
        start[b] = tot, tot += bands[b].t;
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            /* the band at this row, its boundary wandering a texel or two along the wall */
            float wob = (tile_noise(x / (float)W, 0.3f, 5, 2, 701u) - 0.5f) * 4.0f;
            float yy = (y + wob) * tot / (float)H, rgb[3], k;
            int bi = 0, j;
            while (bi + 1 < nb && start[bi + 1] <= yy)
                bi++;
            col(bands[bi].rgb, rgb);
            /* each band's own mottling, long along the wall */
            k = 0.90f + 0.16f * tile_noise(x / (float)W, (y + bi * 40) / (float)H, 4, 3, 711u + (uint32_t)bi);
            /* thin beds inside the slope-formers, cross-bedding in the massive ones */
            if (bands[bi].kind == 1)
                k *= 0.94f + 0.08f * sinf((yy - start[bi]) * 2.6f + x * 0.03f);
            else if (bands[bi].kind == 2) {
                float cb = fmodf((x * 0.55f + (yy - start[bi]) * 2.2f) + 400, 9.0f);
                if (cb < 0.9f)
                    k *= 0.90f;
            }
            /* the ledge: lit lip at a band's top, a dark line under it */
            if (yy - start[bi] < 0.9f)
                k *= 1.10f;
            if (bi + 1 < nb && start[bi + 1] - yy < 1.0f)
                k *= 0.70f;
            for (j = 0; j < 3; j++)
                rgb[j] *= k;
            {
                float *p = px(&c, x, y);
                memcpy(p, rgb, 12);
            }
        }
    /* desert varnish: dark streaks running down from the ledges, tiling across */
    for (b = 0; b < 26; b++) {
        float sx = hashf(731u, (uint32_t)b) * W, sy = hashf(732u, (uint32_t)b) * H, len = 20 + hashf(733u, (uint32_t)b) * 80;
        float wdt = 2 + hashf(734u, (uint32_t)b) * 6, dark = 0.70f + 0.15f * hashf(735u, (uint32_t)b);
        for (y = 0; y < (int)len; y++)
            for (x = (int)(-wdt); x <= (int)wdt; x++) {
                float t = (float)y / len, edge = 1 - fabsf((float)x) / (wdt * (1 - 0.5f * t) + 0.5f);
                float wav = 1.5f * sinf((sy + y) * 0.21f + b);
                if (edge <= 0)
                    continue;
                mul(&c, (int)(sx + x + wav), (int)(sy + y), lerpf(1.0f, dark, edge * (1 - t) * (1 - t)));
            }
    }
    /* joints: vertical cracks through a band or two */
    for (b = 0; b < 30; b++) {
        float sx = hashf(741u, (uint32_t)b) * W, sy = hashf(742u, (uint32_t)b) * H, len = 6 + hashf(743u, (uint32_t)b) * 26;
        for (y = 0; y < (int)len; y++) {
            int xx = (int)(sx + 1.2f * sinf(y * 0.4f + b));
            mul(&c, xx, (int)(sy + y), 0.62f);
            mul(&c, xx + 1, (int)(sy + y), 1.08f);
        }
    }
    /* grain */
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            mul(&c, x, y, 0.95f + 0.10f * hashf(751u, (uint32_t)(y * W + x)));
    to_image(GC_T_ROCK, &c, 3, GC_IMG_MIPMAP);
}

/* ---- The ground: sand and grit, pebbles, a few tufts (tinted by the vertex colours: green on the floodplain) --- */
static void paint_ground(void)
{
    const int W = 256;
    canvas c = cv_new(W, W, 0.92f, 0.86f, 0.78f, 1);
    int x, y, k;
    for (y = 0; y < W; y++)
        for (x = 0; x < W; x++) {
            float u = x / (float)W, v = y / (float)W, n = tile_noise(u, v, 4, 4, 801u), r = tile_noise(u, v, 16, 2, 802u);
            float rip = 0.5f + 0.5f * sinf((v * 26 + 0.6f * tile_noise(u, v, 3, 2, 803u)) * 2 * CG_PI);
            float k2 = 0.88f + 0.12f * n + 0.05f * (r - 0.5f) + 0.025f * rip;
            float rgb[3] = { 0.95f * k2, 0.88f * k2, 0.78f * k2 };
            memcpy(px(&c, x, y), rgb, 12);
        }
    /* pebbles: small rounded stones, lit from the top, darker and lighter than the sand */
    for (k = 0; k < 520; k++) {
        float cx = hashf(811u, (uint32_t)k) * W, cy = hashf(812u, (uint32_t)k) * W, r = 0.7f + 1.8f * hashf(813u, (uint32_t)k) * hashf(814u, (uint32_t)k);
        float tone = hashf(815u, (uint32_t)k), base = tone < 0.5f ? 0.62f + 0.2f * tone : 1.0f + 0.06f * tone;
        int dx, dy;
        for (dy = (int)(-r - 1); dy <= (int)(r + 1); dy++)
            for (dx = (int)(-r - 1); dx <= (int)(r + 1); dx++) {
                float d = sqrtf((float)(dx * dx + dy * dy)) / r;
                if (d > 1)
                    continue;
                mul(&c, (int)cx + dx, (int)cy + dy, base * (1.0f - 0.18f * (dy / r)) / 1.0f);
            }
        mul(&c, (int)cx + 1, (int)(cy + r + 1), 0.82f);   /* its shadow below */
    }
    /* tufts and twigs: small dark-olive clumps */
    for (k = 0; k < 60; k++) {
        float cx = hashf(821u, (uint32_t)k) * W, cy = hashf(822u, (uint32_t)k) * W;
        int j;
        for (j = 0; j < 9; j++) {
            float a = -CG_PI / 2 + (j - 4) * 0.28f, l = 3 + 3 * hashf(823u, (uint32_t)(k * 9 + j));
            line(&c, cx, cy, cx + cosf(a) * l, cy + sinf(a) * l, 1.0f, 0x7A7A4Au, 0.75f);
        }
        mul(&c, (int)cx, (int)cy + 1, 0.7f);
        mul(&c, (int)cx + 1, (int)cy + 1, 0.75f);
    }
    to_image(GC_T_GROUND, &c, 3, GC_IMG_MIPMAP);
}

static void paint_water(void)
{
    /* ripples in three crossing sets (the strongest across the flow, v), bent by noise, with soft glints on their
     * crests and darker troughs: moving water, not stripes */
    const int W = 128;
    canvas c = cv_new(W, W, 0.8f, 0.9f, 0.9f, 1);
    int x, y;
    for (y = 0; y < W; y++)
        for (x = 0; x < W; x++) {
            float u = x / (float)W, v = y / (float)W, n = tile_noise(u, v, 4, 3, 901u), n2_ = tile_noise(u, v, 8, 2, 903u);
            float w1 = sinf((v * 7 + 0.9f * n) * 2 * CG_PI), w2 = sinf((v * 5 + u * 3 + 0.7f * n2_) * 2 * CG_PI);
            float w3 = sinf((v * 4 - u * 5 + 0.6f * n) * 2 * CG_PI), w = 0.5f * w1 + 0.3f * w2 + 0.2f * w3;
            float k = 0.86f + 0.08f * n + 0.07f * w, rgb[3];
            if (w > 0.62f && n2_ > 0.45f)
                k += 0.12f * smooth01((w - 0.62f) / 0.25f);
            rgb[0] = 0.88f * k, rgb[1] = 0.95f * k, rgb[2] = 0.93f * k;
            memcpy(px(&c, x, y), rgb, 12);
        }
    to_image(GC_T_WATER, &c, 3, GC_IMG_MIPMAP);
}

/* ---- Wood: boards, tin, the town's fronts, the track, the trestle's deck -------------------------------------- */
static const int wood_cells[WD_COUNT][4] = {    /* x y w h in texels of 256 */
    { 0, 0, 64, 64 }, { 64, 0, 64, 64 }, { 128, 0, 64, 64 }, { 192, 0, 64, 64 },
    { 0, 64, 64, 64 }, { 64, 64, 64, 64 }, { 128, 64, 64, 64 }, { 192, 64, 32, 32 }, { 224, 64, 32, 64 },
    { 0, 128, 64, 64 }, { 64, 128, 64, 32 }, { 64, 160, 64, 32 }, { 128, 128, 64, 64 }, { 192, 128, 64, 64 },
    { 0, 192, 128, 64 }, { 128, 192, 128, 64 },
};

void wood_uv(int what, float *uv)
{
    const int *r = wood_cells[what];
    uv[0] = (r[0] + 0.5f) / 256.0f, uv[1] = (r[1] + 0.5f) / 256.0f;
    uv[2] = (r[0] + r[2] - 0.5f) / 256.0f, uv[3] = (r[1] + r[3] - 0.5f) / 256.0f;
}

static void boards(canvas *c, const int *r, uint32_t base, uint32_t dark, int vertical, int bw, uint32_t seed)
{
    int x, y;
    float b0[3], d0[3];
    col(base, b0);
    col(dark, d0);
    for (y = r[1]; y < r[1] + r[3]; y++)
        for (x = r[0]; x < r[0] + r[2]; x++) {
            int along = vertical ? y - r[1] : x - r[0], across = vertical ? x - r[0] : y - r[1], board = across / bw;
            float g = tile_noise((along + board * 17) / 64.0f, board / 8.0f + across * 0.02f, 4, 2, seed + (uint32_t)board);
            float k = 0.82f + 0.22f * g + 0.08f * (hashf(seed, (uint32_t)board) - 0.5f), rgb[3];
            int j;
            for (j = 0; j < 3; j++)
                rgb[j] = b0[j] * k;
            if (across % bw == 0)
                memcpy(rgb, d0, 12);
            else if (across % bw == 1)
                for (j = 0; j < 3; j++)
                    rgb[j] *= 1.08f;
            if (((along + board * 13) % 23) == 0 && (across % bw) == bw / 2)
                for (j = 0; j < 3; j++)
                    rgb[j] *= 0.5f;     /* (a nail) */
            memcpy(px(c, x, y), rgb, 12);
        }
}

static void front(canvas *c, const int *r, uint32_t paint, uint32_t trim, const char *sign, float scale)
{
    int x0 = r[0], y0 = r[1], w = r[2], h = r[3], k;
    int rr[4] = { x0, y0, w, h };
    boards(c, rr, paint, rgb_mix(paint, 0x302018u, 0.6f), 0, 4, (uint32_t)paint);
    /* the sign board high up, a window each side of the door, a porch's shade over them */
    rect(c, x0 + 3, y0 + 3, x0 + w - 3, y0 + 18, 0xF2E8D0u);
    rect(c, x0 + 3, y0 + 3, x0 + w - 3, y0 + 4, trim);
    rect(c, x0 + 3, y0 + 17, x0 + w - 3, y0 + 18, trim);
    text(c, sign, x0 + w * 0.5f - strlen(sign) * 3.0f * scale + 0.5f * scale, y0 + 10.5f - 3.5f * scale, scale, 0x5A2418u);
    for (k = 0; k < 2; k++) {
        float wx = x0 + (k ? w - 20 : 6);
        rect(c, wx - 1, y0 + 31, wx + 15, y0 + 49, trim);
        rect(c, wx, y0 + 32, wx + 14, y0 + 48, 0x2E3A44u);
        rect(c, wx, y0 + 32, wx + 14, y0 + 36, 0x5A6A78u);
        rect(c, wx + 6.5f, y0 + 32, wx + 7.5f, y0 + 48, trim);
        rect(c, wx, y0 + 39.5f, wx + 14, y0 + 40.5f, trim);
    }
    rect(c, x0 + w * 0.5f - 7, y0 + 30, x0 + w * 0.5f + 7, y0 + h, trim);
    rect(c, x0 + w * 0.5f - 6, y0 + 31, x0 + w * 0.5f + 6, y0 + h, 0x4A2E20u);
    rect(c, x0 + 2, y0 + 24, x0 + w - 2, y0 + 27, 0x3A2A22u);   /* the porch roof's shadow line */
}

static void paint_wood(void)
{
    canvas c = cv_new(256, 256, 0.6f, 0.5f, 0.4f, 1);
    int x, y, k;
    boards(&c, wood_cells[WD_PLANK_RED], 0xB84A34u, 0x5A2018u, 1, 6, 1001u);
    boards(&c, wood_cells[WD_PLANK_GREY], 0xB8AA96u, 0x5A5046u, 1, 7, 1002u);
    {   /* tin: corrugations, rust */
        const int *r = wood_cells[WD_TIN];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float k2 = 0.80f + 0.20f * sinf((x - r[0]) * 0.8f), rust = tile_noise(x / 64.0f, y / 64.0f, 4, 3, 1011u);
                float rgb[3] = { 0.72f * k2, 0.72f * k2, 0.74f * k2 };
                if (rust > 0.55f) {
                    float t = smooth01((rust - 0.55f) / 0.2f);
                    rgb[0] = lerpf(rgb[0], 0.66f * k2, t), rgb[1] = lerpf(rgb[1], 0.36f * k2, t), rgb[2] = lerpf(rgb[2], 0.22f * k2, t);
                }
                memcpy(px(&c, x, y), rgb, 12);
            }
    }
    front(&c, wood_cells[WD_FRONT0], 0xD8C090u, 0x8A3A26u, "SALOON", 1.4f);
    front(&c, wood_cells[WD_FRONT1], 0x9AB4B0u, 0xF0E6D0u, "HOTEL", 1.6f);
    front(&c, wood_cells[WD_FRONT2], 0xC8826Au, 0xF0E6D0u, "STORE", 1.6f);
    front(&c, wood_cells[WD_FRONT3], 0xB8A070u, 0x50402Au, "ASSAY", 1.6f);
    {   /* a window and a door */
        const int *r = wood_cells[WD_WINDOW];
        rect(&c, r[0], r[1], r[0] + r[2], r[1] + r[3], 0xE8DCC4u);
        rect(&c, r[0] + 4, r[1] + 4, r[0] + r[2] - 4, r[1] + r[3] - 4, 0x2E3A44u);
        rect(&c, r[0] + 4, r[1] + 4, r[0] + r[2] - 4, r[1] + 9, 0x60707Eu);
        rect(&c, r[0] + 15.5f, r[1] + 4, r[0] + 16.5f, r[1] + r[3] - 4, 0xE8DCC4u);
        r = wood_cells[WD_DOOR];
        boards(&c, r, 0x7A4A2Eu, 0x3A2216u, 1, 5, 1021u);
        rect(&c, r[0] + 3, r[1] + 3, r[0] + r[2] - 3, r[1] + 4, 0x3A2216u);
        rect(&c, r[0] + r[2] - 8, r[1] + 34, r[0] + r[2] - 6, r[1] + 36, 0xD8B860u);
    }
    {   /* the track: ties across, ballast between, two rails along (v down the track) */
        const int *r = wood_cells[WD_TIES];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float g = 0.75f + 0.3f * hashf(1031u, (uint32_t)(y * 256 + x)), rgb[3] = { 0.62f * g, 0.56f * g, 0.50f * g };
                memcpy(px(&c, x, y), rgb, 12);
            }
        for (k = 0; k < 6; k++) {
            int ty = r[1] + 2 + k * 10 + (k % 2);
            rect(&c, r[0] + 4, ty, r[0] + 60, ty + 6, 0x6A4A34u);
            rect(&c, r[0] + 4, ty + 5, r[0] + 60, ty + 6, 0x3A281Eu);
        }
        rect(&c, r[0] + 16, r[1], r[0] + 20, r[1] + r[3], 0x6E6A66u);
        rect(&c, r[0] + 17, r[1], r[0] + 18, r[1] + r[3], 0xD8D4CCu);
        rect(&c, r[0] + 44, r[1], r[0] + 48, r[1] + r[3], 0x6E6A66u);
        rect(&c, r[0] + 45, r[1], r[0] + 46, r[1] + r[3], 0xD8D4CCu);
    }
    {   /* the trestle's deck: dark timber stringers, a lighter cap */
        int rr[4];
        memcpy(rr, wood_cells[WD_DECK], sizeof rr);
        boards(&c, rr, 0x7A5E44u, 0x3A2A1Eu, 0, 8, 1041u);
        rect(&c, rr[0], rr[1], rr[0] + rr[2], rr[1] + 3, 0xA88A66u);
    }
    {   /* the water tank's staves and hoops */
        int rr[4];
        memcpy(rr, wood_cells[WD_TANK], sizeof rr);
        boards(&c, rr, 0x9A7A56u, 0x4A3826u, 1, 5, 1051u);
        for (k = 0; k < 4; k++)
            rect(&c, rr[0], rr[1] + 5 + k * 8, rr[0] + rr[2], rr[1] + 6.5f + k * 8, 0x3A3634u);
    }
    {   /* shingles */
        const int *r = wood_cells[WD_SHINGLE];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                int row = (y - r[1]) / 6, off = (row & 1) * 4, sh = (x - r[0] + off) / 8;
                float k2 = 0.78f + 0.25f * hashf(1061u, (uint32_t)(row * 64 + sh)) - 0.25f * ((y - r[1]) % 6 == 5);
                float rgb[3] = { 0.62f * k2, 0.50f * k2, 0.40f * k2 };
                memcpy(px(&c, x, y), rgb, 12);
            }
        r = wood_cells[WD_ROOF];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float k2 = 0.86f + 0.14f * sinf((x - r[0]) * 0.8f) + 0.06f * tile_noise(x / 64.0f, y / 64.0f, 4, 2, 1071u);
                float rgb[3] = { 0.80f * k2, 0.40f * k2, 0.30f * k2 };
                memcpy(px(&c, x, y), rgb, 12);
            }
    }
    boards(&c, wood_cells[WD_BARN], 0xC04A30u, 0x601E14u, 1, 8, 1081u);
    {   /* the barn's white trim: an X on its doors */
        const int *r = wood_cells[WD_BARN];
        float x0 = r[0] + 40, y0 = r[1] + 14, x1 = r[0] + 88, y1 = r[1] + 64;
        rect(&c, x0, y0, x1, y0 + 3, 0xF0E8DCu);
        rect(&c, x0, y0, x0 + 3, y1, 0xF0E8DCu);
        rect(&c, x1 - 3, y0, x1, y1, 0xF0E8DCu);
        rect(&c, (x0 + x1) / 2 - 1.5f, y0, (x0 + x1) / 2 + 1.5f, y1, 0xF0E8DCu);
        line(&c, x0, y0, (x0 + x1) / 2, y1, 3, 0xF0E8DCu, 1);
        line(&c, (x0 + x1) / 2, y0, x0, y1, 3, 0xF0E8DCu, 1);
        line(&c, (x0 + x1) / 2, y0, x1, y1, 3, 0xF0E8DCu, 1);
        line(&c, x1, y0, (x0 + x1) / 2, y1, 3, 0xF0E8DCu, 1);
    }
    {   /* adobe: smooth, warm, a few cracks */
        const int *r = wood_cells[WD_ADOBE];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                float k2 = 0.88f + 0.12f * tile_noise(x / 128.0f, y / 64.0f, 4, 3, 1091u);
                float rgb[3] = { 0.92f * k2, 0.74f * k2, 0.58f * k2 };
                memcpy(px(&c, x, y), rgb, 12);
            }
        rect(&c, r[0] + 20, r[1] + 18, r[0] + 38, r[1] + 40, 0x3A2E2Au);
        rect(&c, r[0] + 70, r[1] + 22, r[0] + 90, r[1] + r[3], 0x5A3A26u);
        rect(&c, r[0], r[1], r[0] + r[2], r[1] + 4, 0x8A5A3Au);
    }
    to_image(GC_T_WOOD, &c, 3, GC_IMG_MIPMAP);
}

/* ---- The plants and the windmill's wheel (cut-outs) --------------------------------------------------------- */
static const int prop_cells[PR_COUNT][4] = {
    { 0, 0, 64, 128 }, { 0, 128, 64, 64 }, { 64, 128, 64, 64 }, { 128, 0, 128, 128 }, { 64, 0, 64, 128 },
    { 128, 128, 64, 64 }, { 192, 128, 64, 32 }, { 192, 160, 64, 32 }, { 0, 192, 64, 64 }, { 64, 192, 64, 64 },
    { 128, 192, 64, 64 }, { 192, 192, 64, 64 },
};

void props_uv(int what, float *uv)
{
    const int *r = prop_cells[what];
    uv[0] = (r[0] + 1.0f) / 256.0f, uv[1] = (r[1] + 1.0f) / 256.0f;
    uv[2] = (r[0] + r[2] - 1.0f) / 256.0f, uv[3] = (r[1] + r[3] - 0.5f) / 256.0f;
}

void sprites_get(gc_sprite *out)
{
    static const int kind_cell[GC_IN_KINDS] = { PR_SAGUARO, PR_SAGE, PR_PEAR, PR_COTTONWOOD, PR_JOSHUA, PR_SAGE2, PR_BARREL,
                                                PR_SAGUARO2, PR_CLUMP };
    int k;
    for (k = 0; k < GC_IN_KINDS; k++) {
        const int *r = prop_cells[kind_cell[k]];
        props_uv(kind_cell[k], out[k].uv);
        out[k].aspect = (float)r[2] / r[3];
    }
}

static void saguaro(canvas *c, const int *r)
{
    float x0 = r[0], y0 = r[1], w = r[2], h = r[3], cx = x0 + w * 0.5f, base = y0 + h - 2;
    uint32_t g = 0x4E9A48u, gl = 0x86C266u, gd = 0x2E6A34u;
    /* the trunk and two arms, each a capsule with its ribs */
    capsule_a(c, cx, base, cx, y0 + 10, 8.5f, g);
    capsule_a(c, cx - 7, y0 + 70, cx - 20, y0 + 70, 5.5f, g);
    capsule_a(c, cx - 20, y0 + 72, cx - 20, y0 + 36, 5.5f, g);
    capsule_a(c, cx + 7, y0 + 56, cx + 19, y0 + 56, 5.0f, g);
    capsule_a(c, cx + 19, y0 + 58, cx + 19, y0 + 28, 5.0f, g);
    {
        int x, y;
        for (y = (int)y0; y < (int)(y0 + h); y++)
            for (x = (int)x0; x < (int)(x0 + w); x++) {
                float *p = px(c, x, y), dx;
                if (p[3] < 0.5f)
                    continue;
                /* ribs: stripes along each limb (by x here: the limbs are upright) */
                dx = fmodf(x - cx + 64, 3.4f);
                if (dx < 0.9f) {
                    float d[3];
                    col(gd, d);
                    put(c, x, y, d, 0.45f);
                } else if (dx > 2.6f) {
                    float l[3];
                    col(gl, l);
                    put(c, x, y, l, 0.30f);
                }
            }
    }
}

static void sage(canvas *c, const int *r)
{
    int k;
    for (k = 0; k < 26; k++) {
        float a = hashf(1101u, (uint32_t)k) * CG_PI, rr = 6 + 10 * hashf(1102u, (uint32_t)k);
        float cx = r[0] + 32 + cosf(a) * rr * 1.1f, cy = r[1] + 46 - sinf(a) * rr * 0.9f;
        uint32_t tone = rgb_mix(0x8A9A72u, 0xB4C098u, hashf(1103u, (uint32_t)k));
        blob_a(c, cx, cy, 6.5f, 5.5f, tone);
    }
    capsule_a(c, r[0] + 30, r[1] + 61, r[0] + 32, r[1] + 50, 1.5f, 0x6A5A44u);
}

static void pear(canvas *c, const int *r)
{
    static const float pads[][5] = { { 32, 52, 11, 9, 0 }, { 20, 40, 9, 8, -0.4f }, { 44, 38, 9, 8, 0.4f },
                                     { 30, 28, 8, 7, 0.1f }, { 14, 28, 6, 6, -0.6f }, { 47, 24, 6, 6, 0.6f } };
    int k;
    for (k = 0; k < 6; k++)
        blob_a(c, r[0] + pads[k][0], r[1] + pads[k][1], pads[k][2], pads[k][3], k & 1 ? 0x6AAA58u : 0x5A9A4Eu);
    for (k = 0; k < 7; k++)     /* the fruit: red-purple knobs */
        blob_a(c, r[0] + 14 + k * 6.0f, r[1] + 18 + 6 * hashf(1111u, (uint32_t)k), 2.2f, 2.6f, 0xC8384Au);
}

static void cottonwood(canvas *c, const int *r)
{
    int k;
    float cx = r[0] + 64, base = r[1] + 126;
    capsule_a(c, cx, base, cx - 2, r[1] + 70, 5, 0x6A5444u);
    capsule_a(c, cx - 2, r[1] + 80, cx - 22, r[1] + 52, 3, 0x6A5444u);
    capsule_a(c, cx, r[1] + 78, cx + 20, r[1] + 48, 3, 0x6A5444u);
    for (k = 0; k < 70; k++) {
        float a = hashf(1121u, (uint32_t)k) * 2 * CG_PI, rr = sqrtf(hashf(1122u, (uint32_t)k)) * 44;
        float bx = cx + cosf(a) * rr * 1.15f, by = r[1] + 46 + sinf(a) * rr * 0.72f, s = 9 + 7 * hashf(1123u, (uint32_t)k);
        /* lit from the top: lighter leaves above, darker below */
        float lt = clampf(0.5f - (by - (r[1] + 46)) / 70.0f + 0.25f * hashf(1124u, (uint32_t)k), 0, 1);
        blob_a(c, bx, by, s, s * 0.85f, rgb_mix(0x3E8A36u, 0x9AD45Au, lt));
    }
}

static void juniper(canvas *c, const int *r)
{
    int k;
    float cx = r[0] + 32, base = r[1] + 126;
    capsule_a(c, cx, base, cx + 3, r[1] + 80, 4, 0x5A4434u);
    capsule_a(c, cx + 2, r[1] + 96, cx - 12, r[1] + 70, 2.5f, 0x5A4434u);
    for (k = 0; k < 44; k++) {
        float a = hashf(1131u, (uint32_t)k) * 2 * CG_PI, rr = sqrtf(hashf(1132u, (uint32_t)k));
        float bx = cx + cosf(a) * rr * 22, by = r[1] + 62 + sinf(a) * rr * 34, s = 6 + 5 * hashf(1133u, (uint32_t)k);
        float lt = clampf(0.5f - (by - (r[1] + 62)) / 60.0f + 0.3f * hashf(1134u, (uint32_t)k), 0, 1);
        blob_a(c, bx, by, s, s, rgb_mix(0x2E5A36u, 0x6A9A5Au, lt));
    }
}

static void wheel(canvas *c, const int *r)
{
    float cx = r[0] + 32, cy = r[1] + 32;
    int k;
    for (k = 0; k < 18; k++) {          /* the vanes: blades from the hub out to the rim, a little twisted */
        float a = k * 2 * CG_PI / 18, b = a + 0.12f;
        int j;
        for (j = 0; j < 9; j++) {
            float t = 9 + j * 2.5f;
            capsule_a(c, cx + cosf(a) * t, cy + sinf(a) * t, cx + cosf(b) * t, cy + sinf(b) * t, 1.4f, 0xB8B8B4u);
        }
    }
    for (k = 0; k < 64; k++) {          /* the rims */
        float a = k * 2 * CG_PI / 64, b = (k + 1) * 2 * CG_PI / 64;
        capsule_a(c, cx + cosf(a) * 29, cy + sinf(a) * 29, cx + cosf(b) * 29, cy + sinf(b) * 29, 1.2f, 0x8A8A86u);
        capsule_a(c, cx + cosf(a) * 9, cy + sinf(a) * 9, cx + cosf(b) * 9, cy + sinf(b) * 9, 1.0f, 0x8A8A86u);
    }
    blob_a(c, cx, cy, 4, 4, 0x5A5A58u);
}

static void fence(canvas *c, const int *r)
{
    capsule_a(c, r[0] + 3, r[1] + 31, r[0] + 3, r[1] + 3, 2.2f, 0x8A7254u);
    capsule_a(c, r[0] + 61, r[1] + 31, r[0] + 61, r[1] + 3, 2.2f, 0x8A7254u);
    capsule_a(c, r[0] + 2, r[1] + 8, r[0] + 62, r[1] + 8, 1.6f, 0xA48A66u);
    capsule_a(c, r[0] + 2, r[1] + 18, r[0] + 62, r[1] + 18, 1.6f, 0xA48A66u);
}

static void vane(canvas *c, const int *r)
{
    rect(c, r[0] + 4, r[1] + 14, r[0] + 30, r[1] + 17, 0x8A8A86u);
    {
        int x, y;
        for (y = r[1] + 4; y < r[1] + 28; y++)
            for (x = r[0] + 28; x < r[0] + 62; x++) {
                float t = (x - (r[0] + 28)) / 34.0f, half = 6 + 6 * t;
                if (fabsf((float)(y - (r[1] + 16))) < half) {
                    float cc[3];
                    col(0xD8D4CCu, cc);
                    put_a(c, x, y, cc, 1);
                }
            }
    }
    text(c, "W", r[0] + 40, r[1] + 12, 1.0f, 0x8A2A22u);
}

/* a cottonwood's clump of leaves: light and dark greens, lit from the top, ragged at its edge */
static void clump(canvas *c, const int *r)
{
    int k;
    for (k = 0; k < 34; k++) {
        float a = hashf(1141u, (uint32_t)k) * 2 * CG_PI, rr = sqrtf(hashf(1142u, (uint32_t)k)) * 20;
        float bx = r[0] + 32 + cosf(a) * rr * 1.1f, by = r[1] + 33 + sinf(a) * rr * 0.85f, sz = 6 + 5 * hashf(1143u, (uint32_t)k);
        float lt = clampf(0.55f - (by - (r[1] + 33)) / 40.0f + 0.3f * hashf(1144u, (uint32_t)k), 0, 1);
        blob_a(c, bx, by, sz, sz * 0.85f, rgb_mix(0x3A7E30u, 0xA6D85Eu, lt));
    }
}

/* rabbitbrush: a round grey-green shrub with yellow flowers on top */
static void sage2(canvas *c, const int *r)
{
    int k;
    for (k = 0; k < 24; k++) {
        float a = hashf(1151u, (uint32_t)k) * CG_PI, rr = 5 + 12 * hashf(1152u, (uint32_t)k);
        float cx = r[0] + 32 + cosf(a) * rr * 1.05f, cy = r[1] + 46 - sinf(a) * rr * 0.85f;
        blob_a(c, cx, cy, 6, 5, rgb_mix(0x8C9C70u, 0xA8B48Cu, hashf(1153u, (uint32_t)k)));
    }
    for (k = 0; k < 30; k++) {
        float a = hashf(1154u, (uint32_t)k) * CG_PI, rr = 6 + 12 * hashf(1155u, (uint32_t)k);
        blob_a(c, r[0] + 32 + cosf(a) * rr * 1.05f, r[1] + 44 - sinf(a) * rr * 0.9f, 2.4f, 2.0f,
               rgb_mix(0xE8C030u, 0xF8E070u, hashf(1156u, (uint32_t)k)));
    }
    capsule_a(c, r[0] + 31, r[1] + 61, r[0] + 32, r[1] + 52, 1.5f, 0x6A5A44u);
}

/* a barrel cactus: a ribbed green barrel, a crown of red and yellow flowers */
static void barrel(canvas *c, const int *r)
{
    int x, y, k;
    blob_a(c, r[0] + 32, r[1] + 44, 15, 17, 0x4E9244u);
    for (y = r[1] + 26; y < r[1] + 62; y++)
        for (x = r[0] + 16; x < r[0] + 48; x++) {
            float *p = px(c, x, y), dx = (x - (r[0] + 32)) / 15.0f, t;
            if (p[3] < 0.5f)
                continue;
            t = fmodf(asinf(clampf(dx, -1, 1)) * 5.0f + 20, 1.0f);
            {
                float d[3];
                col(t < 0.2f ? 0x2E6A34u : t > 0.8f ? 0x8AC86Au : 0x4E9244u, d);
                put(c, x, y, d, 0.5f);
            }
        }
    for (k = 0; k < 7; k++)
        blob_a(c, r[0] + 22 + k * 3.3f, r[1] + 28 - 2.5f * sinf(k * 0.45f), 2.4f, 2.4f, k & 1 ? 0xE8C030u : 0xD83A3Au);
}

/* a young saguaro: one column, one small arm */
static void saguaro2(canvas *c, const int *r)
{
    float cx = r[0] + 30, base = r[1] + 62;
    int x, y;
    capsule_a(c, cx, base, cx, r[1] + 10, 7, 0x4E9A48u);
    capsule_a(c, cx + 6, r[1] + 40, cx + 15, r[1] + 40, 4, 0x4E9A48u);
    capsule_a(c, cx + 15, r[1] + 42, cx + 15, r[1] + 24, 4, 0x4E9A48u);
    for (y = r[1]; y < r[1] + 64; y++)
        for (x = r[0]; x < r[0] + 64; x++) {
            float *p = px(c, x, y), dx;
            if (p[3] < 0.5f)
                continue;
            dx = fmodf(x - cx + 64, 3.2f);
            if (dx < 0.9f) {
                float d[3];
                col(0x2E6A34u, d);
                put(c, x, y, d, 0.45f);
            } else if (dx > 2.4f) {
                float l[3];
                col(0x86C266u, l);
                put(c, x, y, l, 0.3f);
            }
        }
}

static void paint_props(void)
{
    canvas c = cv_new(256, 256, 0.5f, 0.5f, 0.4f, 0);
    saguaro(&c, prop_cells[PR_SAGUARO]);
    sage(&c, prop_cells[PR_SAGE]);
    pear(&c, prop_cells[PR_PEAR]);
    cottonwood(&c, prop_cells[PR_COTTONWOOD]);
    juniper(&c, prop_cells[PR_JOSHUA]);
    wheel(&c, prop_cells[PR_WHEEL]);
    fence(&c, prop_cells[PR_FENCE]);
    vane(&c, prop_cells[PR_VANE]);
    clump(&c, prop_cells[PR_CLUMP]);
    sage2(&c, prop_cells[PR_SAGE2]);
    barrel(&c, prop_cells[PR_BARREL]);
    saguaro2(&c, prop_cells[PR_SAGUARO2]);
    cutout_finish(&c, 0, 0, 256, 256);
    to_image(GC_T_PROPS, &c, 4, GC_IMG_MIPMAP | GC_IMG_CUTOUT);
}

/* ---- The trestle's lattice: one bay of one storey, repeating: posts at its sides, an X of braces, a girt --- */
static void paint_lattice(void)
{
    const int W = 128;
    canvas c = cv_new(W, W, 0.5f, 0.42f, 0.34f, 0);
    int k;
    /* the posts (half of one at each side: they join when it repeats) */
    for (k = 0; k < 2; k++) {
        float x = k ? W : 0;
        int y;
        for (y = 0; y < W; y++) {
            int dx;
            for (dx = -7; dx <= 7; dx++) {
                float cc[3], g = 0.86f + 0.16f * hashf(1201u, (uint32_t)(y * 3 + (dx + 8) / 5));
                col(rgb_mix(0x8A6E52u, 0x5E4836u, fabsf((float)dx) / 7.0f), cc);
                cc[0] *= g, cc[1] *= g, cc[2] *= g;
                put_a(&c, (int)x + dx, y, cc, 1);
            }
        }
    }
    capsule_a(&c, 6, 10, W - 6, W - 6, 3.6f, 0x7A6048u);
    capsule_a(&c, W - 6, 10, 6, W - 6, 3.6f, 0x806650u);
    {   /* the girt across the top (it joins the next storey's bottom) */
        int x, y;
        for (y = 0; y < 9; y++)
            for (x = 0; x < W; x++) {
                float cc[3];
                col(y < 2 ? 0xA88A6Au : y > 6 ? 0x4A3A2Cu : 0x7E644Au, cc);
                put_a(&c, x, y, cc, 1);
            }
    }
    cutout_finish(&c, 0, 0, W, W);
    to_image(GC_T_LATTICE, &c, 4, GC_IMG_MIPMAP | GC_IMG_CUTOUT);
}

/* ---- The craft, the train, the hawks ------------------------------------------------------------------------- */
static const int craft_cells[CR_COUNT][4] = {
    { 0, 0, 64, 64 }, { 64, 0, 64, 64 }, { 128, 0, 64, 64 }, { 192, 0, 32, 32 }, { 224, 0, 32, 64 },
    { 192, 32, 32, 32 }, { 192, 64, 16, 16 }, { 208, 64, 16, 16 }, { 0, 64, 64, 32 }, { 64, 64, 64, 64 },
    { 128, 64, 64, 64 }, { 0, 128, 64, 64 }, { 64, 128, 32, 32 }, { 96, 128, 64, 32 }, { 224, 64, 16, 16 },
    { 240, 64, 16, 16 }, { 0, 96, 64, 32 }, { 160, 128, 32, 64 }, { 192, 128, 16, 16 },
};

void craft_uv(int what, float *uv)
{
    const int *r = craft_cells[what];
    uv[0] = (r[0] + 0.5f) / 256.0f, uv[1] = (r[1] + 0.5f) / 256.0f;
    uv[2] = (r[0] + r[2] - 0.5f) / 256.0f, uv[3] = (r[1] + r[3] - 0.5f) / 256.0f;
}

static void paint_craft(void)
{
    canvas c = cv_new(256, 256, 1, 1, 1, 1);
    int x, y, k;
    const int *r;
    /* doped fabric: red, ribs as lighter lines, stitching */
    for (k = 0; k < 2; k++) {
        r = craft_cells[k ? CR_FABRIC_WING : CR_FABRIC];
        for (y = r[1]; y < r[1] + r[3]; y++)
            for (x = r[0]; x < r[0] + r[2]; x++) {
                int along = k ? y - r[1] : x - r[0];
                float g = 0.92f + 0.08f * tile_noise(x / 64.0f, y / 64.0f, 4, 2, 1301u), rgb[3] = { 0.94f * g, 0.16f * g, 0.12f * g };
                if (along % 10 == 0)
                    rgb[0] = 1.0f, rgb[1] = 0.42f, rgb[2] = 0.34f;
                else if (along % 10 == 1 || along % 10 == 9)
                    rgb[0] *= 1.06f, rgb[1] *= 1.3f, rgb[2] *= 1.3f;
                memcpy(px(&c, x, y), rgb, 12);
            }
    }
    r = craft_cells[CR_ROUNDEL];        /* red with a white disc and a black 7 */
    rect(&c, r[0], r[1], r[0] + r[2], r[1] + r[3], 0xEE2A1Eu);
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float d = sqrtf((x - 31.5f) * (x - 31.5f) + (y - 31.5f) * (y - 31.5f)), wc[3];
            col(0xF8F4EAu, wc);
            put(&c, r[0] + x, r[1] + y, wc, clampf(27.5f - d, 0, 1));
        }
    text(&c, "7", r[0] + 17, r[1] + 11, 6.0f, 0x161616u);
    r = craft_cells[CR_PILOT];          /* leather helmet all round; the face, goggles and scarf at u = 0 (forward) */
    rect(&c, r[0], r[1], r[0] + 32, r[1] + 32, 0x6A3E22u);
    for (k = 0; k < 2; k++) {           /* (the face's two halves: at the cell's left and right, meeting round) */
        float a = k ? r[0] + 24.0f : r[0], b = k ? r[0] + 32.0f : r[0] + 8.0f, g0 = k ? r[0] + 25.0f : r[0] + 2.0f;
        rect(&c, a, r[1] + 13, b, r[1] + 26, 0xE0A882u);
        rect(&c, a, r[1] + 11, b, r[1] + 16, 0x2A2A2Eu);
        rect(&c, g0, r[1] + 12, g0 + 5, r[1] + 15, 0x9AC0D8u);
    }
    rect(&c, r[0], r[1] + 26, r[0] + 32, r[1] + 32, 0xF2F0E8u);      /* the scarf */
    r = craft_cells[CR_PROP];
    for (y = r[1]; y < r[1] + r[3]; y++)
        for (x = r[0]; x < r[0] + r[2]; x++) {
            float g = 0.75f + 0.25f * sinf((y - r[1]) * 0.35f + (x - r[0]) * 0.1f), rgb[3] = { 0.62f * g, 0.38f * g, 0.20f * g };
            memcpy(px(&c, x, y), rgb, 12);
        }
    rect(&c, r[0], r[1], r[0] + r[2], r[1] + 5, 0xE8C040u);              /* the tips painted yellow */
    rect(&c, r[0], r[1] + r[3] - 5, r[0] + r[2], r[1] + r[3], 0xE8C040u);
    r = craft_cells[CR_METAL];
    for (y = r[1]; y < r[1] + r[3]; y++)
        for (x = r[0]; x < r[0] + r[2]; x++) {
            float g = 0.80f + 0.2f * (y - r[1]) / 32.0f, rgb[3] = { 0.78f * g, 0.78f * g, 0.80f * g };
            memcpy(px(&c, x, y), rgb, 12);
        }
    rect(&c, craft_cells[CR_TYRE][0], craft_cells[CR_TYRE][1], craft_cells[CR_TYRE][0] + 16, craft_cells[CR_TYRE][1] + 16, 0x262626u);
    r = craft_cells[CR_WOOD];
    rect(&c, r[0], r[1], r[0] + 16, r[1] + 16, 0xB08458u);
    rect(&c, r[0], r[1] + 7, r[0] + 16, r[1] + 8, 0x8A6440u);
    r = craft_cells[CR_BOILER];         /* a green boiler, polished brass bands */
    for (y = r[1]; y < r[1] + r[3]; y++)
        for (x = r[0]; x < r[0] + r[2]; x++) {
            float g = 0.85f + 0.3f * (1.0f - fabsf((y - r[1]) / 16.0f - 1.0f)), rgb[3] = { 0.14f * g, 0.52f * g, 0.26f * g };
            if ((x - r[0]) % 16 < 3)
                rgb[0] = 1.0f, rgb[1] = 0.80f, rgb[2] = 0.34f;
            memcpy(px(&c, x, y), rgb, 12);
        }
    r = craft_cells[CR_CAB];            /* the cab: bright red, brass lining, a window */
    rect(&c, r[0], r[1], r[0] + 64, r[1] + 64, 0xD42A1Eu);
    rect(&c, r[0] + 3, r[1] + 3, r[0] + 61, r[1] + 6, 0xF0C850u);
    rect(&c, r[0] + 3, r[1] + 56, r[0] + 61, r[1] + 59, 0xF0C850u);
    rect(&c, r[0] + 10, r[1] + 12, r[0] + 40, r[1] + 32, 0x2A3640u);
    rect(&c, r[0] + 10, r[1] + 12, r[0] + 40, r[1] + 16, 0x7A90A0u);
    r = craft_cells[CR_COACH];          /* a car: bright yellow, a red belt, windows */
    rect(&c, r[0], r[1], r[0] + 64, r[1] + 64, 0xF2C030u);
    rect(&c, r[0], r[1] + 40, r[0] + 64, r[1] + 46, 0xC8281Eu);
    rect(&c, r[0], r[1] + 58, r[0] + 64, r[1] + 64, 0x7A2A1Eu);
    for (k = 0; k < 5; k++) {
        rect(&c, r[0] + 3 + k * 12.5f, r[1] + 12, r[0] + 12 + k * 12.5f, r[1] + 30, 0x2A3640u);
        rect(&c, r[0] + 3 + k * 12.5f, r[1] + 12, r[0] + 12 + k * 12.5f, r[1] + 16, 0x8AA0B0u);
    }
    rect(&c, r[0], r[1] + 4, r[0] + 64, r[1] + 7, 0xFFE8A0u);
    {
        int rr[4];
        memcpy(rr, craft_cells[CR_FREIGHT], sizeof rr);
        boards(&c, rr, 0x2E8A46u, 0x164A24u, 1, 6, 1311u);   /* (the tender: green boards) */
    }
    {
        int rr[4];
        memcpy(rr, craft_cells[CR_BARK], sizeof rr);
        for (y = rr[1]; y < rr[1] + rr[3]; y++)
            for (x = rr[0]; x < rr[0] + rr[2]; x++) {
                float g = 0.72f + 0.3f * tile_noise((x - rr[0]) / 32.0f, (y - rr[1]) / 128.0f, 4, 2, 1321u);
                float rgb[3] = { 0.52f * g, 0.46f * g, 0.38f * g };
                if (((x - rr[0]) + (int)(3 * sinf(y * 0.3f))) % 6 == 0)
                    rgb[0] *= 0.6f, rgb[1] *= 0.6f, rgb[2] *= 0.6f;
                memcpy(px(&c, x, y), rgb, 12);
            }
        memcpy(rr, craft_cells[CR_BRASS], sizeof rr);
        rect(&c, rr[0], rr[1], rr[0] + 16, rr[1] + 16, 0xF0C850u);
    }
    r = craft_cells[CR_WHEEL];          /* spoked, red, a black tyre */
    rect(&c, r[0], r[1], r[0] + 32, r[1] + 32, 0x1E1E1Eu);
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            float d = sqrtf((x - 15.5f) * (x - 15.5f) + (y - 15.5f) * (y - 15.5f)), a = atan2f(y - 15.5f, x - 15.5f), rc[3];
            col(0xB82A22u, rc);
            if (d < 13 && (d < 4 || fmodf(a + 10 * CG_PI, CG_PI / 4) < 0.25f || d > 11))
                put(&c, r[0] + x, r[1] + y, rc, 1);
        }
    r = craft_cells[CR_FEATHER];        /* a hawk's: brown, barred, pale edges */
    for (y = r[1]; y < r[1] + r[3]; y++)
        for (x = r[0]; x < r[0] + r[2]; x++) {
            float t = (x - r[0]) / 64.0f, rgb[3] = { 0.52f, 0.34f, 0.20f };
            if (((x - r[0]) / 5) % 2)
                rgb[0] *= 0.8f, rgb[1] *= 0.8f, rgb[2] *= 0.8f;
            if (t > 0.85f)
                rgb[0] = 0.28f, rgb[1] = 0.20f, rgb[2] = 0.14f;
            if ((y - r[1]) > 26)
                rgb[0] = 0.86f, rgb[1] = 0.72f, rgb[2] = 0.56f;
            memcpy(px(&c, x, y), rgb, 12);
        }
    rect(&c, craft_cells[CR_WHITE][0], craft_cells[CR_WHITE][1], craft_cells[CR_WHITE][0] + 16, craft_cells[CR_WHITE][1] + 16, 0xF6F2E8u);
    rect(&c, craft_cells[CR_DARK][0], craft_cells[CR_DARK][1], craft_cells[CR_DARK][0] + 16, craft_cells[CR_DARK][1] + 16, 0x2A2A2Cu);
    r = craft_cells[CR_RED_STRIPE];     /* the fuselage's cream flash */
    rect(&c, r[0], r[1], r[0] + 64, r[1] + 32, 0xEE2A1Eu);
    rect(&c, r[0], r[1] + 12, r[0] + 64, r[1] + 20, 0xF8EED6u);
    to_image(GC_T_CRAFT, &c, 3, GC_IMG_MIPMAP);
}

/* ---- Soft things: a cumulus, a puff ---------------------------------------------------------------------------- */
static void paint_cloud(void)
{
    /* billows heaped on a flat base, all well inside the picture; the alpha falls to exactly 0 more than 12 texels
     * from every side (no rectangle may show round it at any angle, at any mipmap level the sky uses) */
    const int W = 128;
    canvas c = cv_new(W, W, 1, 1, 1, 0);
    int x, y, k;
    float *dens = (float *)calloc((size_t)W * W, sizeof *dens);
    for (k = 0; k < 22; k++) {
        float bx = 64 + (hashf(1401u, (uint32_t)k) - 0.5f) * 56, rr = 10 + 11 * hashf(1402u, (uint32_t)k);
        float by = 80 - rr * (0.4f + 0.6f * hashf(1403u, (uint32_t)k)) * (1 - fabsf(bx - 64) / 60.0f);
        for (y = 0; y < W; y++)
            for (x = 0; x < W; x++) {
                float d = sqrtf((x - bx) * (x - bx) + (y - by) * (y - by)) / rr;
                if (d < 1 && y < 84)
                    dens[y * W + x] = fmaxf(dens[y * W + x], 1 - d * d);
            }
    }
    for (y = 0; y < W; y++)
        for (x = 0; x < W; x++) {
            float d = dens[y * W + x], n = tile_noise(x / (float)W, y / (float)W, 8, 3, 1411u), a, sh, *p = px(&c, x, y);
            float win = smooth01((x - 12.0f) / 14.0f) * smooth01((W - 12.0f - x) / 14.0f) * smooth01((y - 12.0f) / 14.0f) *
                        smooth01((84.0f - y) / 6.0f);
            a = d > 0 ? clampf(d * 1.8f - 0.12f + (n - 0.5f) * 0.4f * d, 0, 1) : 0;
            a = smooth01(a) * win * 0.96f;
            if (a < 0.07f)              /* (no faint film: 4444 would keep it) */
                a = 0;
            /* lit from above: white tops, blue-grey undersides */
            sh = clampf((y - 36) / 48.0f, 0, 1);
            p[0] = lerpf(1.0f, 0.72f, sh), p[1] = lerpf(1.0f, 0.78f, sh), p[2] = lerpf(1.0f, 0.90f, sh);
            p[3] = a;
        }
    for (y = 0; y < W; y++)             /* (checked: the border band is empty) */
        for (x = 0; x < W; x++)
            if ((x < 12 || y < 12 || x >= W - 12 || y >= W - 12) && px(&c, x, y)[3] != 0) {
                fprintf(stderr, "canyongen: the cloud's alpha reaches its border at %d %d\n", x, y);
                exit(1);
            }
    free(dens);
    to_image(GC_T_CLOUD, &c, 4, GC_IMG_MIPMAP | GC_IMG_CLAMP);
}

/* four cells of a soft round puff at four opacities (1, 0.7, 0.45, 0.25): the vertex alpha stays 1 */
static void paint_puff(void)
{
    const int W = 128;
    static const float op[4] = { 1.0f, 0.7f, 0.45f, 0.25f };
    canvas c = cv_new(W, W, 1, 1, 1, 0);
    int x, y, k;
    for (k = 0; k < 4; k++)
        for (y = 0; y < 64; y++)
            for (x = 0; x < 64; x++) {
                float d = sqrtf((x - 31.5f) * (x - 31.5f) + (y - 31.5f) * (y - 31.5f)) / 29.0f;
                float n = tile_noise(x / 64.0f, y / 64.0f, 4, 2, 1501u + (uint32_t)k), a, *p = px(&c, (k & 1) * 64 + x, (k >> 1) * 64 + y);
                a = clampf((1 - d) * (1.25f + 0.5f * (n - 0.5f)), 0, 1);
                p[3] = a * a * (3 - 2 * a) * op[k];
            }
    to_image(GC_T_PUFF, &c, 4, GC_IMG_MIPMAP | GC_IMG_CLAMP);
}

void paint_textures(void)
{
    paint_rock();
    paint_ground();
    paint_water();
    paint_wood();
    paint_props();
    paint_lattice();
    paint_craft();
    paint_cloud();
    paint_puff();
}
