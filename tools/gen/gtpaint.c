/* gtpaint.c - GTOWN's base textures, painted by code (gt.h): clean, bold, toy-like patterns in colours that keep
 * through RGB565, every repeating one tiling. The atlases' cells are bays of a facade two storeys tall. */
#include "gt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

gimage images[64];
int nimages;

/* ---- A float canvas --------------------------------------------------------------------------------------- */
typedef struct canvas {
    int w, h;
    float *c;                   /* r g b a, 0..1 */
} canvas;

static canvas cv_new(int w, int h, float r, float g, float b, float a)
{
    canvas c;
    int i;
    c.w = w;
    c.h = h;
    c.c = (float *)malloc((size_t)w * h * 4 * sizeof(float));
    for (i = 0; i < w * h; i++) {
        c.c[i * 4] = r;
        c.c[i * 4 + 1] = g;
        c.c[i * 4 + 2] = b;
        c.c[i * 4 + 3] = a;
    }
    return c;
}

static float *px(canvas *c, int x, int y)
{
    x = ((x % c->w) + c->w) % c->w;
    y = ((y % c->h) + c->h) % c->h;
    return c->c + ((size_t)y * c->w + x) * 4;
}

static void col3(uint32_t rgb, float *o)
{
    o[0] = ((rgb >> 16) & 255) / 255.0f;
    o[1] = ((rgb >> 8) & 255) / 255.0f;
    o[2] = (rgb & 255) / 255.0f;
}

/* Blend colour rgb at coverage a over a pixel. */
static void over(canvas *c, int x, int y, const float *rgb, float a)
{
    float *p = px(c, x, y);
    int k;
    a = clampf(a, 0, 1);
    for (k = 0; k < 3; k++)
        p[k] = lerpf(p[k], rgb[k], a);
}

static void shade(canvas *c, int x, int y, float k)
{
    float *p = px(c, x, y);
    p[0] *= k;
    p[1] *= k;
    p[2] *= k;
}

/* A rounded rectangle [x0, x1) x [y0, y1), corner radius r, antialiased, in colour rgb over what is there. */
static void rrect(canvas *c, float x0, float y0, float x1, float y1, float r, uint32_t rgb)
{
    float col[3];
    int x, y;
    float cxr = 0.5f * (x0 + x1), cyr = 0.5f * (y0 + y1), hx = 0.5f * (x1 - x0), hy = 0.5f * (y1 - y0);
    col3(rgb, col);
    r = fminf(r, fminf(hx, hy));
    for (y = (int)floorf(y0) - 1; y <= (int)ceilf(y1); y++)
        for (x = (int)floorf(x0) - 1; x <= (int)ceilf(x1); x++) {
            /* the rounded box's signed distance, a pixel's coverage from it */
            float qx = fabsf(x + 0.5f - cxr) - (hx - r), qy = fabsf(y + 0.5f - cyr) - (hy - r);
            float d = sqrtf(fmaxf(qx, 0) * fmaxf(qx, 0) + fmaxf(qy, 0) * fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - r;
            float inside = clampf(0.5f - d, 0, 1);
            if (inside > 0)
                over(c, x, y, col, inside);
        }
}

static void rect(canvas *c, int x0, int y0, int x1, int y1, uint32_t rgb)
{
    float col[3];
    int x, y;
    col3(rgb, col);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            over(c, x, y, col, 1);
}

static void disc(canvas *c, float cx, float cy, float r, uint32_t rgb, float a)
{
    float col[3];
    int x, y;
    col3(rgb, col);
    for (y = (int)(cy - r - 1); y <= (int)(cy + r + 1); y++)
        for (x = (int)(cx - r - 1); x <= (int)(cx + r + 1); x++) {
            float d = sqrtf((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
            float k = clampf(r - d + 0.5f, 0, 1);
            if (k > 0)
                over(c, x, y, col, k * a);
        }
}

static int to_image(canvas *c, int bpp, int flags)
{
    gimage *im = &images[nimages];
    int i, k;
    im->w = c->w;
    im->h = c->h;
    im->bpp = bpp;
    im->flags = flags;
    im->px = (uint8_t *)malloc((size_t)c->w * c->h * bpp);
    for (i = 0; i < c->w * c->h; i++)
        for (k = 0; k < bpp; k++) {
            float v = clampf(c->c[i * 4 + k], 0, 1);
            im->px[i * bpp + k] = (uint8_t)(v * 255.0f + 0.5f);
        }
    free(c->c);
    return nimages++;
}

/* Soft value noise over the canvas, tiling: octaves from `cells` lattice cells across. */
static float fbm(float x, float y, int w, int cells, int oct, uint32_t seed)
{
    float s = 0, a = 1, n = 0;
    int o;
    for (o = 0; o < oct; o++) {
        int cc = cells << o;
        s += a * vnoise(x * cc / w, y * cc / w, cc, seed + (uint32_t)o * 77);
        n += a;
        a *= 0.5f;
    }
    return s / n;
}

/* ---- Grass: soft patches of yellow- and blue-green, strokes, a few flowers ---------------------------------- */
static void paint_grass(void)
{
    canvas c = cv_new(256, 256, 0, 0, 0, 1);
    int x, y, k;
    float lo[3], hi[3], mid[3];
    col3(0x5FA83Au, mid);
    col3(0x72B43Eu, hi);                /* sunny yellow-green */
    col3(0x58A44Au, lo);                /* cool blue-green: gently, or the tile's repeat shows from afar */
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float n = fbm((float)x, (float)y, 256, 4, 3, 11), m = fbm((float)x, (float)y, 256, 8, 2, 12);
            float *p = px(&c, x, y);
            float t = smooth01((n - 0.30f) / 0.40f);
            for (k = 0; k < 3; k++)
                p[k] = lerpf(lo[k], hi[k], t) * (0.93f + 0.14f * m);
            (void)mid;
        }
    /* short strokes, lighter and darker, leaning */
    for (k = 0; k < 900; k++) {
        float sx = hashf(21, (uint32_t)k) * 256, sy = hashf(22, (uint32_t)k) * 256, len = 3 + 4 * hashf(23, (uint32_t)k);
        float lean = 0.35f * (hashf(24, (uint32_t)k) - 0.5f), dark = hashf(25, (uint32_t)k) < 0.6f ? 0.80f : 1.14f;
        int i;
        for (i = 0; i < (int)len; i++)
            shade(&c, (int)(sx + lean * i), (int)(sy - i), dark);
    }
    /* flowers: a few white, yellow and pink dots */
    for (k = 0; k < 46; k++) {
        static const uint32_t fl[3] = { 0xFFFFF0u, 0xFFE040u, 0xFF9AC8u };
        float fx = hashf(31, (uint32_t)k) * 256, fy = hashf(32, (uint32_t)k) * 256;
        disc(&c, fx, fy, 1.3f, fl[k % 3], 1);
        disc(&c, fx + 0.4f, fy + 0.4f, 0.5f, 0xFFF8B0u, 0.8f);
    }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- Road: asphalt 7 m across (u) and 7 m along (v): edge lines, a dashed centre line -------------------- */
static void paint_road(void)
{
    canvas c = cv_new(256, 256, 0, 0, 0, 1);
    int x, y, k;
    float base[3], line[3];
    col3(0x5C5E68u, base);
    col3(0xF2F0E6u, line);
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float *p = px(&c, x, y), n = fbm((float)x, (float)y, 256, 4, 3, 41), g = hashf(42, (uint32_t)(y * 256 + x));
            float u = (x + 0.5f) / 256.0f, k2 = 0.94f + 0.10f * n + (g < 0.06f ? -0.07f : g > 0.96f ? 0.06f : 0);
            /* the gutters by the kerbs darker, the wheels' tracks a little worn */
            k2 *= 1.0f - 0.10f * smooth01((0.05f - fminf(u, 1 - u)) / 0.05f);
            k2 *= 1.0f + 0.04f * (expf(-powf((fabsf(u - 0.25f) - 0.07f) / 0.03f, 2)) + expf(-powf((fabsf(u - 0.75f) - 0.07f) / 0.03f, 2)));
            for (k = 0; k < 3; k++)
                p[k] = base[k] * k2;
        }
    /* bold white lines: the edges 0.2 m in, the centre's dashes 3.5 m long */
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float u = (x + 0.5f) / 256.0f * 7.0f, a = 0;
            if (fabsf(u - 0.36f) < 0.10f || fabsf(u - 6.64f) < 0.10f)
                a = 1;
            if (fabsf(u - 3.5f) < 0.10f && y >= 16 && y < 144)
                a = 1;
            if (a > 0) {
                float wear = 0.9f + 0.1f * hashf(43, (uint32_t)(y * 256 + x));
                over(&c, x, y, line, a * wear);
            }
        }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- Pavement: half-metre slabs, 2 m a tile ----------------------------------------------------------- */
static void paint_pave(void)
{
    canvas c = cv_new(128, 128, 0, 0, 0, 1);
    int x, y, k;
    float base[3];
    col3(0xCFC4B4u, base);
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            int sx = x / 32, sy = y / 32, ix = x % 32, iy = y % 32;
            float *p = px(&c, x, y), v = 0.94f + 0.10f * hashf(51, (uint32_t)((sy & 3) * 4 + (sx & 3)));
            float n = fbm((float)x, (float)y, 128, 8, 2, 52);
            if (ix == 0 || iy == 0)
                v *= 0.72f;                     /* joints */
            else if (ix == 1 || iy == 1)
                v *= 1.06f;                     /* the slab's lit edge */
            else if (ix == 31 || iy == 31)
                v *= 0.90f;
            v *= 0.96f + 0.06f * n;
            for (k = 0; k < 3; k++)
                p[k] = base[k] * v;
        }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- Cobbles: rounded setts in staggered rows, warm greys and pinks -------------------------------------- */
static void paint_cobble(void)
{
    static const uint32_t stones[5] = { 0xC2A898u, 0xB09A8Cu, 0xCDB49Eu, 0xA89488u, 0xBFA18Fu };
    canvas c = cv_new(256, 256, 0.36f, 0.31f, 0.29f, 1);
    int row, i;
    for (row = 0; row < 16; row++) {
        float y0 = row * 16.0f, off = (row & 1) * 9.0f;
        for (i = -1; i < 15; i++) {
            float x0 = off + i * 18.0f + 1.2f + 1.0f * (hashf(61, (uint32_t)(row * 31 + i)) - 0.5f);
            uint32_t col = stones[hash32((uint32_t)(row * 97 + (i & 15) * 13)) % 5];
            int x, y;
            float base[3];
            col3(col, base);
            for (y = (int)y0; y < (int)y0 + 16; y++)
                for (x = (int)x0 - 1; x < (int)x0 + 18; x++) {
                    /* a rounded rectangle 15.5 x 13.5, lit from the top left */
                    float cx = x + 0.5f - (x0 + 7.8f), cy = y + 0.5f - (y0 + 7.8f);
                    float dx = fmaxf(fabsf(cx) - 3.6f, 0), dy = fmaxf(fabsf(cy) - 2.6f, 0), d = sqrtf(dx * dx + dy * dy);
                    float cover = clampf(4.4f - d, 0, 1), lit = 1.0f + 0.10f * (-cx - cy) / 10.0f - 0.05f * d / 4.4f;
                    float col2[3];
                    int k;
                    if (cover <= 0)
                        continue;
                    for (k = 0; k < 3; k++)
                        col2[k] = base[k] * lit * (0.96f + 0.06f * hashf(62, (uint32_t)(y * 256 + ((x % 256) + 256) % 256)));
                    over(&c, x, y, col2, cover);
                }
        }
    }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- Roof tiles: scalloped rows, light so a tint colours them ------------------------------------------- */
static void paint_roof(void)
{
    canvas c = cv_new(128, 128, 0, 0, 0, 1);
    int x, y, k;
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            int row = y / 16, sy = y % 16, sx = (x + (row & 1) * 8) % 16, tile = ((x + (row & 1) * 8) / 16) & 7;
            float dx = sx + 0.5f - 8.0f, d = sqrtf(dx * dx + (sy + 0.5f - 6.0f) * (sy + 0.5f - 6.0f) * 0.9f);
            float v = 0.98f - 0.22f * (1.0f - sy / 15.0f) * (sy < 6);    /* in the shadow of the row above */
            float *p = px(&c, x, y);
            v *= 0.92f + 0.12f * hashf(71, (uint32_t)(row * 8 + tile));
            if (sy >= 8 && d > 8.2f)
                v *= 0.70f;                     /* between two scallops' rounded ends */
            else if (sy >= 6 && d > 7.2f)
                v *= 0.86f;
            v *= 1.0f + 0.05f * (1 - fabsf(dx) / 8.0f);
            for (k = 0; k < 3; k++)
                p[k] = v * (k == 0 ? 0.92f : k == 1 ? 0.88f : 0.84f);
        }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- Facades ------------------------------------------------------------------------------------------------
 * The atlases are 512 x 512: cells of 128 x 256, a bay 3.3 m across and two storeys (6.6 m) up (2.6 cm a texel);
 * row 0 their top. The house atlas's gables are 256 x 128 each in its lower right quarter. Positions below are
 * in metres from the bay's bottom left (u across, h up), so the painter and the baker's windows agree. */
#define AT 512                          /* the atlases' size */
#define CW 128
#define CH 256
#define BAY_W 3.3f
#define BAY_H 6.6f
#define PXM (CW / BAY_W)                /* pixels a metre: 38.8 */
#define K (PXM / 19.4f)                 /* the old atlas's pixels to these */
#define GW 256                          /* a gable's picture: its base across, its rise up */
#define GH 128

static float cx_of(int cell) { return (float)(cell % 4) * CW; }
static float cy_of(int cell) { return (float)(cell / 4) * CH; }
static float X(int cell, float u) { return cx_of(cell) + u * PXM; }
static float Y(int cell, float h) { return cy_of(cell) + CH - h * PXM; }

typedef struct winspec { float u0, h0, u1, h1; } winspec;
/* the windows of each kind of cell: ground floor first */
static const winspec W_GROUND = { 0.62f, 0.95f, 2.68f, 2.70f }, W_UPPER = { 0.72f, 4.00f, 2.58f, 5.80f };
static const winspec W_DOOR_UP = { 0.85f, 4.00f, 2.45f, 5.80f }, W_SIDE = { 1.05f, 4.10f, 2.25f, 5.60f };
static const winspec W_SIDE_LOW = { 1.05f, 1.10f, 2.25f, 2.55f };
static const winspec W_SHOP = { 0.25f, 0.55f, 3.05f, 2.75f }, W_SHOPDOOR = { 0.85f, 0.0f, 2.45f, 2.45f };
static const winspec W_CHURCH = { 0.95f, 1.30f, 2.35f, 5.30f };
static const winspec W_DOOR = { 0.92f, 0.0f, 2.38f, 2.62f };
#define SHUTTER 0.42f                   /* a shutter's width beside a plaster house's window */

/* a window's record: its glass (the glow) and what keeps its own colours round it (frame, sill, lintel, shutters,
 * a window box) */
static void win_rec(cell_win *o, const winspec *w, int shutters, int lintel, int box, int door)
{
    float side = shutters ? SHUTTER + 0.13f : 0.21f, below = door ? 0 : box ? 0.42f : 0.27f;
    float above = door ? 0.60f : lintel ? 0.34f : 0.16f;
    o->gu0 = w->u0 / BAY_W, o->gu1 = w->u1 / BAY_W, o->gv0 = w->h0 / BAY_H, o->gv1 = w->h1 / BAY_H;
    if (door)
        side = 0.16f;
    o->u0 = (w->u0 - side) / BAY_W, o->u1 = (w->u1 + side) / BAY_W;
    o->v0 = fmaxf(w->h0 - below, 0) / BAY_H, o->v1 = (w->h1 + above) / BAY_H;
    o->ground = w->h0 < 3.0f;
    o->lit_ok = !door;
}

int cell_windows(int atlas, int cell, cell_win *out)
{
    int n = 0;
    if (atlas == GT_T_HOUSE)
        switch (cell) {
        case HC_PLASTER_WIN:
            win_rec(&out[n++], &W_GROUND, 1, 1, 0, 0);
            win_rec(&out[n++], &W_UPPER, 1, 1, 1, 0);
            break;
        case HC_BRICK_WIN:
            win_rec(&out[n++], &W_GROUND, 0, 1, 0, 0);
            win_rec(&out[n++], &W_UPPER, 0, 1, 0, 0);
            break;
        case HC_PLASTER_DOOR: case HC_BRICK_DOOR:
            win_rec(&out[n++], &W_DOOR_UP, 0, 1, cell == HC_PLASTER_DOOR, 0);
            win_rec(&out[n++], &W_DOOR, 0, 1, 0, 1);
            break;
        case HC_PLASTER_SIDE: case HC_BRICK_SIDE:
            win_rec(&out[n++], &W_SIDE, 0, 1, 0, 0);
            win_rec(&out[n++], &W_SIDE_LOW, 0, 1, 0, 0);
            break;
        default: break;
        }
    else
        switch (cell) {
        case CC_SHOP_WIN:
            win_rec(&out[n], &W_SHOP, 0, 0, 0, 0);
            out[n].v0 = 0, out[n].u0 = (W_SHOP.u0 - 0.2f) / BAY_W, out[n].u1 = (W_SHOP.u1 + 0.2f) / BAY_W, n++;
            win_rec(&out[n++], &W_UPPER, 0, 1, 1, 0);
            break;
        case CC_SHOP_DOOR:
            win_rec(&out[n], &W_SHOPDOOR, 0, 0, 0, 0);
            out[n].u0 = (W_SHOPDOOR.u0 - 0.2f) / BAY_W, out[n].u1 = (W_SHOPDOOR.u1 + 0.2f) / BAY_W, n++;
            win_rec(&out[n++], &W_DOOR_UP, 0, 1, 1, 0);
            break;
        case CC_CHURCH_WIN:
            win_rec(&out[n++], &W_CHURCH, 0, 0, 0, 0);
            break;
        case CC_SHOP_SIDE:
            win_rec(&out[n++], &W_SIDE, 0, 1, 0, 0);
            break;
        default: break;
        }
    return n;
}

void gable_window(int cell, cell_win *out)
{
    out->gu0 = 0.5f - 0.072f;
    out->gu1 = 0.5f + 0.072f;
    out->gv0 = 0.10f;
    out->gv1 = cell == HC_BRICK_GABLE ? 0.42f : 0.46f;
    out->u0 = out->gu0 - 0.035f, out->u1 = out->gu1 + 0.035f;
    out->v0 = out->gv0 - 0.06f, out->v1 = out->gv1 + (cell == HC_BRICK_GABLE ? 0.04f : 0.10f);
    out->ground = 0;
    out->lit_ok = 1;
}

void cell_uv(int atlas, int cell, float uv[4])
{
    float x0, y0, x1, y1;
    if (atlas == GT_T_HOUSE && (cell == HC_PLASTER_GABLE || cell == HC_BRICK_GABLE)) {
        x0 = 256, x1 = 512, y0 = cell == HC_PLASTER_GABLE ? 256.0f : 384.0f, y1 = y0 + GH;
    } else {
        x0 = cx_of(cell), x1 = x0 + CW, y0 = cy_of(cell), y1 = y0 + CH;
    }
    /* a half texel in from the cell's edges: no neighbour bleeds in at the full size */
    uv[0] = (x0 + 0.5f) / AT;
    uv[2] = (x1 - 0.5f) / AT;
    uv[1] = (y0 + 0.5f) / AT;
    uv[3] = (y1 - 0.5f) / AT;
}

static void plaster_rect(canvas *c, int x0, int y0, int x1, int y1, uint32_t base_rgb, uint32_t plinth_rgb, int floors)
{
    int x, y, k;
    float b[3], pl[3];
    col3(base_rgb, b);
    col3(plinth_rgb, pl);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float *p = px(c, x, y), h = (y1 - (y + 0.5f)) / PXM;
            float n = fbm((float)x, (float)y, AT, 32, 3, 81), g = hashf(82, (uint32_t)(y * AT + x));
            for (k = 0; k < 3; k++)
                p[k] = (h < 0.45f ? pl[k] : b[k]) * (0.955f + 0.07f * n + (g < 0.04f ? -0.025f : 0));
            if (h < 0.45f && fmodf(x + 0.5f, 0.6f * PXM) < 1.2f)
                shade(c, x, y, 0.86f);          /* the plinth's stones */
            if (h < 0.45f && fabsf(h - 0.22f) < 0.6f / PXM)
                shade(c, x, y, 0.88f);
            if (h >= 0.45f && h < 0.45f + 2.5f / PXM)
                shade(c, x, y, 1.06f);          /* the plinth's top, lit */
            if (h >= 0.45f && h < 0.45f + 4.0f / PXM && h >= 0.45f + 2.5f / PXM)
                shade(c, x, y, 0.92f);
            if (floors && fabsf(h - 3.32f) < 2.5f / PXM)
                shade(c, x, y, 1.07f);          /* a string course between the floors */
            if (floors && fabsf(h - 3.22f) < 1.6f / PXM)
                shade(c, x, y, 0.86f);
        }
}

static void plaster(canvas *c, int cell, uint32_t base_rgb, uint32_t plinth_rgb)
{
    plaster_rect(c, (int)cx_of(cell), (int)cy_of(cell), (int)cx_of(cell) + CW, (int)cy_of(cell) + CH, base_rgb,
                 plinth_rgb, 1);
}

/* bricks 31 x 12 cm in mortar, a few darker, a soldier course over the plinth and between the floors */
static void brick_rect(canvas *c, int x0, int y0, int x1, int y1, int seed)
{
    int x, y, k;
    const float bw = 0.31f * PXM, bh = 0.12f * PXM;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float h = (y1 - (y + 0.5f)) / PXM, ly = (y1 - (y + 0.5f)), lx;
            int row = (int)floorf(ly / bh), id;
            float *p = px(c, x, y), v[3], fx, fy;
            int soldier = (h > 0.45f && h < 0.45f + 0.30f) || fabsf(h - 3.30f) < 0.15f;
            lx = (x - x0 + 0.5f) + ((row & 1) ? bw * 0.5f : 0);
            if (soldier) {              /* bricks on end */
                float sw = bh * 0.9f;
                fx = fmodf(x - x0 + 0.5f, sw);
                fy = 0.5f;
                id = (int)floorf((x - x0) / sw) + (h > 2 ? 5000 : 3000);
                fx = fx / sw, fy = 0.5f;
            } else {
                fx = fmodf(lx, bw) / bw;
                fy = fmodf(ly, bh) / bh;
                id = row * 64 + (int)floorf(lx / bw);
            }
            {
                float r = hashf(91, (uint32_t)(id + seed * 7919)), r2 = hashf(92, (uint32_t)(id + seed * 7919));
                uint32_t bc = r < 0.12f ? 0x9A4634u : r2 < 0.22f ? 0xC8744Eu : r2 > 0.85f ? 0xB05A40u : 0xBC6448u;
                col3(bc, v);
            }
            if ((!soldier && (fx < 0.045f || fy < 0.11f)) || (soldier && (fmodf(x - x0 + 0.5f, bh * 0.9f) < 1.0f))) {
                col3(0xE2D8C8u, v);     /* mortar */
            } else {
                float t = 0.94f + 0.10f * vnoise(x * 0.3f, y * 0.3f, 64, 93);
                if (!soldier && fy > 0.82f)
                    t *= 1.07f;         /* each brick's top edge catches the light */
                for (k = 0; k < 3; k++) v[k] *= t;
            }
            if (h < 0.45f)
                for (k = 0; k < 3; k++) v[k] *= 0.80f;     /* a darker plinth */
            for (k = 0; k < 3; k++)
                p[k] = v[k];
        }
}

static void brick(canvas *c, int cell)
{
    brick_rect(c, (int)cx_of(cell), (int)cy_of(cell), (int)cx_of(cell) + CW, (int)cy_of(cell) + CH, cell);
}

/* A window from (x0, y0) to (x1, y1) in pixels: stone lintel or brick arch, a white frame outlined in dark,
 * glass with the sky in it, glazing bars, curtains, a stone sill and its shadow; shutters, a window box. */
typedef struct winstyle { uint32_t curtain, shutter; int panes_x, panes_y, lintel, box; uint32_t box_flowers; } winstyle;

static void window_px(canvas *c, float x0, float y0, float x1, float y1, const winstyle *st)
{
    int x, y, k;
    float g0[3], g1[3], fr = 4.0f, o = 1.5f;
    if (st->shutter) {                  /* louvred shutters, open */
        float sw = SHUTTER * PXM;
        uint32_t sc = st->shutter;
        rrect(c, x0 - fr - sw, y0 - fr, x0 - fr - 1, y1 + fr, 1.5f, rgb_scale(sc, 0.7f));
        rrect(c, x1 + fr + 1, y0 - fr, x1 + fr + sw, y1 + fr, 1.5f, rgb_scale(sc, 0.7f));
        rrect(c, x0 - fr - sw + 1.5f, y0 - fr + 1.5f, x0 - fr - 2.5f, y1 + fr - 1.5f, 1, sc);
        rrect(c, x1 + fr + 2.5f, y0 - fr + 1.5f, x1 + fr + sw - 1.5f, y1 + fr - 1.5f, 1, sc);
        for (y = (int)(y0 - fr + 4); y < (int)(y1 + fr - 3); y += 4)
            for (x = 0; x < (int)sw - 4; x++) {
                shade(c, (int)(x0 - fr - sw + 2.5f) + x, y, 0.72f);
                shade(c, (int)(x1 + fr + 2.5f) + x, y, 0.72f);
                shade(c, (int)(x0 - fr - sw + 2.5f) + x, y + 1, 1.12f);
                shade(c, (int)(x1 + fr + 2.5f) + x, y + 1, 1.12f);
            }
    }
    if (st->lintel == 1) {              /* a stone lintel with a keystone */
        rrect(c, x0 - fr - 4, y0 - fr - 9, x1 + fr + 4, y0 - fr + 1, 1, 0xE8E0D0u);
        rrect(c, x0 - fr - 4, y0 - fr - 2, x1 + fr + 4, y0 - fr + 1, 0.5f, 0xC8BEAEu);
        rrect(c, 0.5f * (x0 + x1) - 5, y0 - fr - 12, 0.5f * (x0 + x1) + 5, y0 - fr + 1, 1, 0xF2ECE0u);
    } else if (st->lintel == 2) {       /* a brick arch: bricks on end */
        float cxp = 0.5f * (x0 + x1);
        for (x = (int)(x0 - fr - 3); x < (int)(x1 + fr + 3); x++) {
            float t = (x - cxp) / (0.5f * (x1 - x0) + fr + 3), top = y0 - fr - 9 + 4 * t * t;
            for (y = (int)top; y < (int)(y0 - fr + 1); y++) {
                float v[3];
                col3(((int)(x - x0) / 5) & 1 ? 0xA84E38u : 0xB85C42u, v);
                if (((int)(x - x0)) % 5 == 0)
                    col3(0xDCD0BEu, v);
                over(c, x, y, v, 1);
            }
        }
    }
    rrect(c, x0 - fr - o, y0 - fr - o, x1 + fr + o, y1 + fr + o, 2.5f, 0x3A3E4Cu);   /* outline */
    rrect(c, x0 - fr, y0 - fr, x1 + fr, y1 + fr, 2.0f, 0xFAF8F2u);                    /* frame */
    for (y = (int)(y0 - fr); y < (int)(y0 - fr + 1.5f); y++)
        for (x = (int)(x0 - fr); x < (int)(x1 + fr); x++)
            shade(c, x, y, 1.04f);
    col3(0xFFEBB8u, g0);                /* warm glass, lighter at the top: the lightmap makes it glow or not */
    col3(0xF4C078u, g1);
    for (y = (int)y0; y < (int)y1; y++)
        for (x = (int)x0; x < (int)x1; x++) {
            float t = (y - y0) / (y1 - y0), g[3], s = (x - x0) + (y - y0) * 0.7f;
            for (k = 0; k < 3; k++)
                g[k] = lerpf(g0[k], g1[k], t);
            if (fmodf(s, 40.0f) < 5.0f)                  /* a streak of reflection */
                for (k = 0; k < 3; k++) g[k] = lerpf(g[k], 1.0f, 0.35f);
            if (y < y0 + 2)
                for (k = 0; k < 3; k++) g[k] *= 0.8f;    /* the frame's shadow on the glass */
            over(c, x, y, g, 1);
        }
    if (st->curtain) {
        float cc[3];
        col3(st->curtain, cc);
        for (y = (int)y0; y < (int)y1; y++)
            for (x = (int)x0; x < (int)x1; x++) {
                float fx = (x + 0.5f - x0) / (x1 - x0), fy = (y + 0.5f - y0) / (y1 - y0);
                float sway = 0.04f * sinf((y - y0) * 0.5f) + 0.10f * fy * fy, fold = 0.88f + 0.12f * sinf(x * 1.3f);
                if (fx < 0.16f + sway || fx > 0.84f - sway) {
                    float v[3] = { cc[0] * fold, cc[1] * fold, cc[2] * fold };
                    over(c, x, y, v, 0.95f);
                }
                if (fy < 0.10f)
                    over(c, x, y, cc, 0.95f);              /* the pelmet */
            }
    }
    for (k = 1; k < st->panes_x; k++) {     /* glazing bars */
        float bx = x0 + (x1 - x0) * k / st->panes_x;
        rrect(c, bx - 1.3f, y0, bx + 1.3f, y1, 0.5f, 0xFAF8F2u);
    }
    for (k = 1; k < st->panes_y; k++) {
        float by = y0 + (y1 - y0) * k / st->panes_y;
        rrect(c, x0, by - (k == 1 && st->panes_y == 2 ? 2.2f : 1.2f), x1, by + 1.2f, 0.5f, 0xFAF8F2u);
    }
    /* the sill: a stone ledge wider than the frame, lit on top, its shadow under */
    rrect(c, x0 - fr - 5, y1 + fr - 1, x1 + fr + 5, y1 + fr + 6, 1.0f, 0xF6F2E8u);
    for (x = (int)(x0 - fr - 5); x < (int)(x1 + fr + 5); x++) {
        shade(c, x, (int)(y1 + fr - 1), 1.05f);
        for (y = 0; y < 4; y++)
            shade(c, x, (int)(y1 + fr + 6) + y, 0.70f + 0.07f * y);
    }
    if (st->box) {                      /* a window box of flowers */
        rrect(c, x0 - fr, y1 + fr + 6, x1 + fr, y1 + fr + 15, 1, 0x7A5236u);
        for (k = 0; k < (int)(x1 - x0) / 3; k++) {
            static const uint32_t fl[4] = { 0xFF4A64u, 0xFF9AC8u, 0xFFFFFFu, 0xFFD02Au };
            float fx = x0 - fr + 2 + k * 3.2f + 1.5f * hashf(95, (uint32_t)(k + (int)x0)), fy = y1 + fr + 5 - 3 * hashf(96, (uint32_t)k);
            disc(c, fx, fy + 2, 2.6f, 0x3E8A3Au, 1);
            disc(c, fx, fy, 1.6f, st->box_flowers ? st->box_flowers : fl[k % 4], 1);
        }
    }
}

static void window(canvas *c, int cell, const winspec *w, const winstyle *st)
{
    window_px(c, X(cell, w->u0), Y(cell, w->h1), X(cell, w->u1), Y(cell, w->h0), st);
}

static void door(canvas *c, int cell, uint32_t rgb, int lintel)
{
    float x0 = X(cell, W_DOOR.u0 + 0.1f), x1 = X(cell, W_DOOR.u1 - 0.1f), y0 = Y(cell, 2.50f), y1 = Y(cell, 0.0f);
    float mx = 0.5f * (x0 + x1);
    int k;
    if (lintel == 1)
        rrect(c, x0 - 10, y0 - 22, x1 + 10, y0 - 10, 1.5f, 0xE8E0D0u);
    rrect(c, x0 - 7, y0 - 22, x1 + 7, y1, 2, 0x3A3E4Cu);
    rrect(c, x0 - 5.5f, y0 - 20.5f, x1 + 5.5f, y1, 1.5f, 0xFAF8F2u);
    rrect(c, x0, y0 - 16, x1, y0 - 3, 6, 0xFFDC90u);                                  /* the fanlight */
    for (k = -2; k <= 2; k++) {
        float a = k * 0.45f;
        rrect(c, mx + sinf(a) * 1 - 0.8f, y0 - 15 + fabsf(sinf(a)) * 3, mx + sinf(a) * 10 + 0.8f, y0 - 3, 0.3f, 0xFAF8F2u);
    }
    rrect(c, x0, y0, x1, y1, 1, rgb);                                                  /* the door */
    for (k = 0; k < 3; k++) {                                                          /* panels */
        float py0 = y0 + 5 + k * 22, py1 = py0 + (k == 2 ? 26 : 17);
        rrect(c, x0 + 5, py0, mx - 2.5f, py1, 1.5f, rgb_scale(rgb, 0.78f));
        rrect(c, x0 + 6, py0 + 1, mx - 3.5f, py1 - 1, 1.5f, rgb_scale(rgb, 1.15f));
        rrect(c, mx + 2.5f, py0, x1 - 5, py1, 1.5f, rgb_scale(rgb, 0.78f));
        rrect(c, mx + 3.5f, py0 + 1, x1 - 6, py1 - 1, 1.5f, rgb_scale(rgb, 1.15f));
    }
    disc(c, x1 - 7, y0 + 50, 2.4f, 0xFFD24Au, 1);                                     /* the knob */
    rrect(c, mx - 6, y0 + 30, mx + 6, y0 + 33, 1, 0xFFD24Au);                          /* the letterbox */
    rrect(c, x0 - 10, y1 - 4, x1 + 10, y1 + 1, 0.5f, 0xD8D2C8u);                       /* the step */
}

/* a gable's picture (GW x GH, its triangle base the bottom edge, apex top middle): plaster with a window, or
 * plaster framed in dark timber with a window between the timbers */
static void gable(canvas *c, int which, int timber)
{
    float gx0 = 256, gy0 = which ? 384.0f : 256.0f;
    cell_win w;
    winstyle st = { 0x4A78C8u, 0, 2, 2, 0, 0, 0 };
    int x, y;
    plaster_rect(c, (int)gx0, (int)gy0, (int)gx0 + GW, (int)gy0 + GH, timber ? 0xF6EEDCu : 0xF8F2E6u,
                 timber ? 0xF6EEDCu : 0xF8F2E6u, 0);
    if (timber)
        for (y = (int)gy0; y < (int)gy0 + GH; y++)
            for (x = (int)gx0; x < (int)gx0 + GW; x++) {
                float u = (x + 0.5f - gx0) / GW, v = (gy0 + GH - (y + 0.5f)) / GH;
                float pu = 1.0f / GW, pv = 1.0f / GH, edge = 1.0f - 2.0f * fabsf(u - 0.5f);
                int beam = (v < 6 * pv) ||                                             /* the tie beam */
                           (fabsf(u - 0.5f) < 3 * pu && v > 0.48f) ||                  /* the king post */
                           ((fabsf(u - 0.30f) < 2.5f * pu || fabsf(u - 0.70f) < 2.5f * pu) && v < edge) ||
                           (fabsf((v - 6 * pv) - (u - 0.30f) * 2.0f) < 3.5f * pv && u > 0.30f && u < 0.41f) ||
                           (fabsf((v - 6 * pv) - (0.70f - u) * 2.0f) < 3.5f * pv && u > 0.59f && u < 0.70f) ||
                           (v > edge - 6 * pv && v < edge + 1 * pv);                  /* along the roof's edge */
                if (beam) {
                    float d[3];
                    col3(0x5A3A2Au, d);
                    d[0] *= 0.9f + 0.1f * vnoise(u * 60, v * 8, 64, 97);
                    over(c, x, y, d, 1);
                }
            }
    gable_window(timber ? HC_BRICK_GABLE : HC_PLASTER_GABLE, &w);
    st.lintel = timber ? 0 : 1;
    window_px(c, gx0 + w.gu0 * GW, gy0 + GH - w.gv1 * GH, gx0 + w.gu1 * GW, gy0 + GH - w.gv0 * GH, &st);
}

static void paint_house_atlas(void)
{
    canvas c = cv_new(AT, AT, 1, 1, 1, 1);
    winstyle ground = { 0xD0504Au, 0x3E8A6Au, 3, 2, 1, 0, 0 }, upper = { 0x4A78C8u, 0x3E8A6Au, 2, 2, 1, 1, 0 };
    winstyle bground = { 0x3F7F4Fu, 0, 3, 2, 2, 0, 0 }, bupper = { 0xE0A030u, 0, 2, 2, 2, 0, 0 };
    winstyle side = { 0x4A78C8u, 0, 2, 2, 1, 0, 0 }, bside = { 0xE0A030u, 0, 2, 2, 2, 0, 0 };
    winstyle dup = { 0xD0504Au, 0, 2, 2, 1, 1, 0xFFFFFFu }, bdup = { 0x3F7F4Fu, 0, 2, 2, 2, 0, 0 };
    /* plaster is painted near white: the house's paint is in its light (gtbake.c), its windows and doors not */
    plaster(&c, HC_PLASTER_WIN, 0xFAF6EEu, 0xD9CCB8u);
    window(&c, HC_PLASTER_WIN, &W_GROUND, &ground);
    window(&c, HC_PLASTER_WIN, &W_UPPER, &upper);
    plaster(&c, HC_PLASTER_DOOR, 0xFAF6EEu, 0xD9CCB8u);
    door(&c, HC_PLASTER_DOOR, 0x2E5FB0u, 1);
    window(&c, HC_PLASTER_DOOR, &W_DOOR_UP, &dup);
    disc(&c, X(HC_PLASTER_DOOR, 2.78f), Y(HC_PLASTER_DOOR, 2.25f), 4.4f, 0x30343Au, 1);  /* a door lamp */
    disc(&c, X(HC_PLASTER_DOOR, 2.78f), Y(HC_PLASTER_DOOR, 2.25f), 2.8f, 0xFFE9A0u, 1);
    brick(&c, HC_BRICK_WIN);
    window(&c, HC_BRICK_WIN, &W_GROUND, &bground);
    window(&c, HC_BRICK_WIN, &W_UPPER, &bupper);
    brick(&c, HC_BRICK_DOOR);
    door(&c, HC_BRICK_DOOR, 0x2F7A4Au, 0);
    window(&c, HC_BRICK_DOOR, &W_DOOR_UP, &bdup);
    plaster(&c, HC_PLASTER_SIDE, 0xFAF6EEu, 0xD9CCB8u);
    window(&c, HC_PLASTER_SIDE, &W_SIDE, &side);
    window(&c, HC_PLASTER_SIDE, &W_SIDE_LOW, &side);
    brick(&c, HC_BRICK_SIDE);
    window(&c, HC_BRICK_SIDE, &W_SIDE, &bside);
    window(&c, HC_BRICK_SIDE, &W_SIDE_LOW, &bside);
    gable(&c, 0, 0);
    gable(&c, 1, 1);
    to_image(&c, 3, GT_IMG_MIPMAP);
}

static void stone(canvas *c, int cell)
{
    int x, y, k;
    const float sw = 0.82f * PXM, sh = 0.41f * PXM;
    for (y = (int)cy_of(cell); y < (int)cy_of(cell) + CH; y++)
        for (x = (int)cx_of(cell); x < (int)cx_of(cell) + CW; x++) {
            float ly = cy_of(cell) + CH - (y + 0.5f), lx;
            int row = (int)floorf(ly / sh), id;
            float *p = px(c, x, y), v[3], fx, fy, k2;
            lx = x - cx_of(cell) + 0.5f + ((row & 1) ? sw * 0.5f : 0);
            fx = fmodf(lx, sw), fy = fmodf(ly, sh);
            id = row * 16 + (int)floorf(lx / sw);
            k2 = 0.90f + 0.14f * hashf(101, (uint32_t)(id + cell * 500));
            col3(hashf(103, (uint32_t)(id + cell * 500)) < 0.3f ? 0xE6D2AEu : 0xDCC8A2u, v);
            if (fx < 1.2f || fy < 1.2f)
                k2 *= 0.74f;            /* joints */
            else if (fy > sh - 2.5f || fx < 3.0f)
                k2 *= 1.06f;
            k2 *= 0.95f + 0.08f * fbm((float)x, (float)y, AT, 32, 3, 102);
            for (k = 0; k < 3; k++)
                p[k] = v[k] * k2;
        }
}

/* stained glass: diamonds of four colours, lead between, a stone surround */
static void stained(canvas *c, float x0, float y0, float x1, float y1, int arch)
{
    static const uint32_t panes[4] = { 0xE84A4Au, 0x4A7CE8u, 0xF2C440u, 0x50B868u };
    int x, y, k;
    float r = 0.5f * (x1 - x0);
    for (y = (int)y0 - 7; y < (int)y1 + 7; y++)
        for (x = (int)x0 - 7; x < (int)x1 + 7; x++) {
            float fx = x + 0.5f, fy = y + 0.5f, cxp = 0.5f * (x0 + x1), d, inside;
            float col[3];
            if (arch && fy < y0 + r)
                d = sqrtf((fx - cxp) * (fx - cxp) + (fy - (y0 + r)) * (fy - (y0 + r))) - r;
            else
                d = fmaxf(fmaxf(x0 - fx, fx - x1), fmaxf(y0 - fy, fy - y1));
            if (d > 7)
                continue;
            if (d > 0) {
                col3(d > 5 ? 0x8A7A62u : d > 2 ? 0xC8B490u : 0x3A3E4Cu, col);   /* the surround, the lead */
                over(c, x, y, col, 1);
                continue;
            }
            {
                float a = (fx - x0) / 12.0f + (fy - y0) / 12.0f, b = (fx - x0) / 12.0f - (fy - y0) / 12.0f;
                int ia = (int)floorf(a), ib = (int)floorf(b);
                float ea = a - ia, eb = b - ib;
                inside = (ea > 0.10f && ea < 0.90f && eb > 0.10f && eb < 0.90f);
                col3(inside ? panes[((ia * 3 + ib * 5) % 4 + 4) % 4] : 0x3A3E4Cu, col);
                if (inside)
                    for (k = 0; k < 3; k++) col[k] = (0.55f + 0.45f * col[k]) * (0.92f + 0.16f * ea);
                over(c, x, y, col, 1);
            }
        }
}

static void paint_civic_atlas(void)
{
    canvas c = cv_new(AT, AT, 1, 1, 1, 1);
    winstyle up = { 0x9A5AC0u, 0, 2, 2, 1, 1, 0 }, side = { 0x4A78C8u, 0, 2, 2, 1, 0, 0 };
    int k, x, y;
    /* the shop front: a big window of goods on shelves over a dark stall riser; the flat over it */
    plaster(&c, CC_SHOP_WIN, 0xFAF6EEu, 0x5A4A58u);
    {
        float x0 = X(CC_SHOP_WIN, W_SHOP.u0), x1 = X(CC_SHOP_WIN, W_SHOP.u1), y0 = Y(CC_SHOP_WIN, W_SHOP.h1),
              y1 = Y(CC_SHOP_WIN, W_SHOP.h0);
        rrect(&c, x0 - 7, y0 - 7, x1 + 7, y1 + 7, 2, 0x3A3E4Cu);
        rrect(&c, x0 - 5, y0 - 5, x1 + 5, y1 + 5, 2, 0x40566Eu);
        rrect(&c, x0, y0, x1, y1, 1, 0xFFE6AAu);
        for (y = (int)y0; y < (int)y1; y++)       /* the light in the shop, brighter at the top */
            for (x = (int)x0; x < (int)x1; x++)
                shade(&c, x, y, 1.0f - 0.12f * (y - y0) / (y1 - y0));
        for (k = 0; k < 3; k++) {                 /* shelves of goods: jars, boxes, loaves */
            float sy = y0 + 18 + k * 22;
            int i;
            rect(&c, (int)x0 + 2, (int)sy + 12, (int)x1 - 2, (int)sy + 15, 0xB88A5Au);
            for (i = 0; i < 11; i++) {
                static const uint32_t goods[7] = { 0xE84A6Au, 0x4AA8E8u, 0xF2B030u, 0x68C058u, 0xB070D8u, 0xF07A3Au, 0xFFF0D8u };
                float gx = x0 + 6 + i * (x1 - x0 - 12) / 10.5f, gh = 7 + 4 * hashf(98, (uint32_t)(i + k * 20));
                uint32_t gc = goods[(i * 3 + k * 5) % 7];
                rrect(&c, gx, sy + 12 - gh, gx + 7, sy + 12, (i + k) % 3 == 0 ? 3.5f : 1.0f, gc);
                rrect(&c, gx + 1, sy + 12 - gh + 1, gx + 3, sy + 12 - gh + 4, 1, rgb_mix(gc, 0xFFFFFFu, 0.5f));
            }
        }
        rect(&c, (int)(0.5f * (x0 + x1)) - 1, (int)y0, (int)(0.5f * (x0 + x1)) + 2, (int)y1, 0x40566Eu);
        rect(&c, (int)x0, (int)(y0 + 10), (int)x1, (int)(y0 + 12), 0x40566Eu);    /* a transom bar */
        rrect(&c, x0 - 5, y1 + 5, x1 + 5, Y(CC_SHOP_WIN, 0.05f), 1, 0x4A3A48u);   /* the stall riser */
        rrect(&c, x0 + 3, y1 + 10, x1 - 3, Y(CC_SHOP_WIN, 0.15f), 1, 0x5A4A58u);
    }
    window(&c, CC_SHOP_WIN, &W_UPPER, &up);
    plaster(&c, CC_SHOP_DOOR, 0xFAF6EEu, 0x5A4A58u);
    {
        float x0 = X(CC_SHOP_DOOR, W_SHOPDOOR.u0), x1 = X(CC_SHOP_DOOR, W_SHOPDOOR.u1), y0 = Y(CC_SHOP_DOOR, W_SHOPDOOR.h1),
              y1 = Y(CC_SHOP_DOOR, W_SHOPDOOR.h0);
        rrect(&c, x0 - 7, y0 - 7, x1 + 7, y1, 2, 0x3A3E4Cu);
        rrect(&c, x0 - 5, y0 - 5, x1 + 5, y1, 2, 0x40566Eu);
        rrect(&c, x0 + 2, y0 + 2, x1 - 2, y1 - 2, 1, 0xFFE2A0u);
        rect(&c, (int)x0 + 2, (int)(y0 + 0.55f * (y1 - y0)), (int)x1 - 2, (int)y1 - 2, 0x40566Eu);
        rrect(&c, x0 + 6, y0 + 0.62f * (y1 - y0), x1 - 6, y1 - 6, 1.5f, 0x4E6680u);
        disc(&c, x1 - 8, y0 + 0.55f * (y1 - y0) + 12, 2.4f, 0xFFD24Au, 1);
        rrect(&c, x0 + 8, y0 + 8, x1 - 8, y0 + 18, 2, 0xF4F0E4u);                    /* OPEN */
        rect(&c, (int)x0 + 12, (int)y0 + 12, (int)x1 - 12, (int)y0 + 14, 0xC03030u);
    }
    window(&c, CC_SHOP_DOOR, &W_DOOR_UP, &up);
    /* the church */
    stone(&c, CC_CHURCH_WIN);
    stained(&c, X(CC_CHURCH_WIN, W_CHURCH.u0), Y(CC_CHURCH_WIN, W_CHURCH.h1), X(CC_CHURCH_WIN, W_CHURCH.u1),
            Y(CC_CHURCH_WIN, W_CHURCH.h0), 1);
    stone(&c, CC_STONE);
    rrect(&c, X(CC_STONE, 1.45f), Y(CC_STONE, 4.6f), X(CC_STONE, 1.85f), Y(CC_STONE, 3.2f), 2, 0x2C2A34u);
    stone(&c, CC_CLOCK);
    {
        float cxp = X(CC_CLOCK, 1.65f), cyp = Y(CC_CLOCK, 2.3f);
        disc(&c, cxp, cyp, 54, 0xC8B490u, 1);                  /* a stone ring, a blue dial ring with gold marks */
        disc(&c, cxp, cyp, 50, 0x2C3A5Cu, 1);
        disc(&c, cxp, cyp, 45, 0xFBF7EAu, 1);
        for (k = 0; k < 60; k++) {
            float a = k * GT_PI / 30;
            disc(&c, cxp + 41 * cosf(a), cyp + 41 * sinf(a), k % 5 ? 0.9f : 2.2f, 0x2C3A5Cu, 1);
        }
        for (k = 0; k < 12; k++) {
            float a = k * GT_PI / 6;
            disc(&c, cxp + 47.5f * cosf(a), cyp + 47.5f * sinf(a), 2.2f, 0xF2C440u, 1);
        }
        /* the belfry's louvred, arched opening above */
        rrect(&c, X(CC_CLOCK, 0.85f), Y(CC_CLOCK, 6.2f), X(CC_CLOCK, 2.45f), Y(CC_CLOCK, 4.0f), 18, 0x3A3448u);
        for (y = (int)Y(CC_CLOCK, 5.6f); y < (int)Y(CC_CLOCK, 4.1f); y += 7)
            rect(&c, (int)X(CC_CLOCK, 0.95f), y, (int)X(CC_CLOCK, 2.35f), y + 2, 0x6A5E70u);
    }
    stone(&c, CC_CHURCH_DOOR);
    {
        float x0 = X(CC_CHURCH_DOOR, 0.55f), x1 = X(CC_CHURCH_DOOR, 2.75f), y0 = Y(CC_CHURCH_DOOR, 3.5f),
              y1 = Y(CC_CHURCH_DOOR, 0.0f), r = 0.5f * (x1 - x0);
        for (y = (int)y0 - 10; y < (int)y1; y++)
            for (x = (int)x0 - 10; x < (int)x1 + 10; x++) {
                float fx = x + 0.5f, fy = y + 0.5f, cxp = 0.5f * (x0 + x1), d, col[3];
                if (fy < y0 + r)
                    d = sqrtf((fx - cxp) * (fx - cxp) + (fy - (y0 + r)) * (fy - (y0 + r))) - r;
                else
                    d = fmaxf(x0 - fx, fx - x1);
                if (d > 8)
                    continue;
                if (d > 0)
                    col3(d > 4 ? 0xC8B490u : 0xB8A27Eu, col);
                else {
                    col3(0x8A5634u, col);
                    if (((int)(fx - x0)) % 11 < 1)
                        col3(0x6A402Au, col);           /* planks */
                    if (fabsf(fy - (y1 - 20)) < 2.2f || fabsf(fy - (y0 + r + 12)) < 2.2f)
                        col3(0x2E2A2Au, col);           /* iron straps */
                }
                over(&c, x, y, col, 1);
            }
        disc(&c, 0.5f * (x0 + x1) + 8, y1 - 44, 3.0f, 0x2E2A2Au, 1);
    }
    stone(&c, CC_STONE_GABLE);
    {
        /* the church's gable maps the cell's foot (12 m by 7 m: 75 px): a rose window in it */
        float cxp = cx_of(CC_STONE_GABLE) + 64, cyp = cy_of(CC_STONE_GABLE) + CH - 32;
        disc(&c, cxp, cyp, 20, 0x8A7A62u, 1);
        disc(&c, cxp, cyp, 17, 0x3A3E4Cu, 1);
        for (k = 0; k < 8; k++) {
            static const uint32_t petals[4] = { 0xE84A4Au, 0x4A7CE8u, 0xF2C440u, 0x50B868u };
            float a = k * GT_PI / 4;
            disc(&c, cxp + 9.2f * cosf(a), cyp + 9.2f * sinf(a), 5.0f, rgb_mix(petals[k % 4], 0xFFFFFFu, 0.35f), 1);
        }
        disc(&c, cxp, cyp, 4.4f, 0xF2C440u, 1);
    }
    plaster(&c, CC_SHOP_SIDE, 0xFAF6EEu, 0xD9CCB8u);
    window(&c, CC_SHOP_SIDE, &W_SIDE, &side);
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- The props atlas (256 x 512) ----------------------------------------------------------------------------
 * Rows: 0..127 leaves, bark, wood, paving and the 32 x 32 swatches (white, glass; hub, water; flowers, rubber;
 * lantern, metal); 128..191 the picket fence, 4 m; 192..223 four awnings; 224..255 eight signs of 64 x 16;
 * 256..383 the billboards (three trees of 64 x 128, a person, a phone box, a bicycle, a post box, a parasol);
 * 384..447 crates, fruit, barn walls, stone, bronze, hay; 448..511 weatherboard, a silo, a farmhouse's walls. */
#define PH 512
static const short prr[PR_COUNT][4] = {
    { 0, 0, 128, 128 },             /* leaves */
    { 128, 0, 160, 128 },           /* bark */
    { 160, 0, 192, 64 },            /* wood */
    { 192, 0, 224, 32 },            /* white */
    { 0, 128, 256, 192 },           /* fence */
    { 192, 64, 224, 96 },           /* flowers */
    { 192, 32, 224, 64 },           /* hub */
    { 0, 192, 64, 224 }, { 64, 192, 128, 224 }, { 128, 192, 192, 224 }, { 192, 192, 256, 224 },
    { 0, 224, 64, 240 }, { 64, 224, 128, 240 }, { 128, 224, 192, 240 }, { 192, 224, 256, 240 },
    { 0, 240, 64, 256 }, { 64, 240, 128, 256 }, { 128, 240, 192, 256 }, { 192, 240, 256, 256 },
    { 224, 32, 256, 64 },           /* water */
    { 224, 0, 256, 32 },            /* glass */
    { 224, 64, 256, 96 },           /* rubber */
    { 192, 96, 224, 128 },          /* lantern */
    { 224, 96, 256, 128 },          /* metal */
    { 0, 256, 64, 384 },            /* billboards: lollipop, cone, oak, person */
    { 64, 256, 128, 384 },
    { 128, 256, 192, 384 },
    { 192, 256, 224, 320 },
    { 192, 320, 256, 352 },         /* bicycle */
    { 224, 256, 256, 320 },         /* phone box */
    { 0, 384, 32, 416 },            /* crate */
    { 64, 384, 128, 448 },          /* barn wall */
    { 128, 384, 160, 448 },         /* barn end */
    { 160, 384, 192, 448 },         /* stone */
    { 192, 384, 224, 416 },         /* bronze */
    { 224, 384, 256, 448 },         /* hay */
    { 0, 448, 32, 512 },            /* weatherboard */
    { 32, 448, 64, 512 },           /* silo */
    { 64, 448, 128, 512 },          /* farmhouse wall */
    { 128, 448, 160, 512 },         /* farmhouse end */
    { 224, 352, 256, 384 },         /* parasol */
    { 192, 352, 224, 384 },         /* post box */
    { 32, 384, 64, 416 },           /* fruit */
    { 160, 64, 192, 128 },          /* paving (a planter's stone, a path's slabs) */
};

void props_uv(int what, float uv[4])
{
    const short *r = prr[what];
    uv[0] = (r[0] + 0.5f) / 256.0f;
    uv[1] = (r[1] + 0.5f) / PH;
    uv[2] = (r[2] - 0.5f) / 256.0f;
    uv[3] = (r[3] - 0.5f) / PH;
}

void sprites_get(gt_sprite *out)
{
    static const int which[GT_SPRITES] = { PR_SPR_LOLLY, PR_SPR_CONE, PR_SPR_OAK, PR_SPR_PERSON };
    static const float size[GT_SPRITES][3] = { { 1.60f, 4.60f, 0 }, { 1.36f, 5.25f, 0 }, { 2.20f, 5.40f, 0 },
                                               { 0.26f, 1.40f, 0 } };
    int k;
    for (k = 0; k < GT_SPRITES; k++) {
        props_uv(which[k], out[k].uv);
        out[k].half_w = size[k][0];
        out[k].h = size[k][1];
        out[k].foot = size[k][2];
    }
}

/* A 5 x 7 font, the capitals the signs need: each row five bits, the top row first. */
static const struct { char c; uint8_t rows[7]; } font[] = {
    { 'A', { 14, 17, 17, 31, 17, 17, 17 } }, { 'B', { 30, 17, 17, 30, 17, 17, 30 } },
    { 'C', { 14, 17, 16, 16, 16, 17, 14 } }, { 'D', { 30, 17, 17, 17, 17, 17, 30 } },
    { 'E', { 31, 16, 16, 30, 16, 16, 31 } }, { 'F', { 31, 16, 16, 30, 16, 16, 16 } },
    { 'G', { 14, 17, 16, 23, 17, 17, 15 } }, { 'H', { 17, 17, 17, 31, 17, 17, 17 } },
    { 'I', { 14, 4, 4, 4, 4, 4, 14 } },      { 'K', { 17, 18, 20, 24, 20, 18, 17 } },
    { 'L', { 16, 16, 16, 16, 16, 16, 31 } }, { 'M', { 17, 27, 21, 21, 17, 17, 17 } },
    { 'N', { 17, 25, 21, 19, 17, 17, 17 } }, { 'O', { 14, 17, 17, 17, 17, 17, 14 } },
    { 'P', { 30, 17, 17, 30, 16, 16, 16 } }, { 'R', { 30, 17, 17, 30, 20, 18, 17 } },
    { 'S', { 15, 16, 16, 14, 1, 1, 30 } },   { 'T', { 31, 4, 4, 4, 4, 4, 4 } },
    { 'U', { 17, 17, 17, 17, 17, 17, 14 } }, { 'W', { 17, 17, 17, 21, 21, 27, 17 } },
    { 'Y', { 17, 17, 10, 4, 4, 4, 4 } },     { 'V', { 17, 17, 17, 17, 10, 10, 4 } },
};

static void text(canvas *c, float x, float y, const char *s, uint32_t rgb)
{
    for (; *s; s++, x += 6) {
        size_t f;
        for (f = 0; f < sizeof font / sizeof font[0] && font[f].c != *s; f++)
            continue;
        if (f < sizeof font / sizeof font[0]) {
            int r, b;
            for (r = 0; r < 7; r++)
                for (b = 0; b < 5; b++)
                    if (font[f].rows[r] >> (4 - b) & 1)
                        rect(c, (int)x + b, (int)y + r, (int)x + b + 1, (int)y + r + 1, rgb);
        }
    }
}

/* a cut-out's coverage: alpha set where it is drawn (over() leaves alpha alone) */
static void cover(canvas *c, int x, int y, float a)
{
    float *p = px(c, x, y);
    p[3] = fmaxf(p[3], a);
}

/* leaf clumps over an area where inside(x, y) > 0 (its value its depth in pixels): light, rounded, darker low */
typedef float (*shape_fn)(float x, float y, const void *ctx);
static void crown(canvas *c, int x0, int y0, int x1, int y1, shape_fn inside, const void *ctx, uint32_t seed)
{
    int x, y, k;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float d = inside(x + 0.5f, y + 0.5f, ctx), v, *p;
            if (d <= 0)
                continue;
            p = px(c, x, y);
            /* clumps: a few octaves of round blobs */
            v = 0.78f + 0.22f * vnoise(x * 0.28f, y * 0.28f, 64, seed) + 0.08f * vnoise(x * 0.7f, y * 0.7f, 64, seed + 1);
            v *= 0.80f + 0.20f * clampf(1.0f - (float)(y - y0) / (y1 - y0), 0, 1);  /* lighter up top */
            v *= 0.82f + 0.18f * clampf(d / 4.0f, 0, 1);                             /* the edge darker */
            p[0] = v * 0.94f, p[1] = v, p[2] = v * 0.84f;
            p[3] = 1;
        }
    for (k = 0; k < 40; k++) {          /* a few lit highlights on clumps' tops */
        float hx = x0 + hashf(seed + 9, (uint32_t)k) * (x1 - x0), hy = y0 + hashf(seed + 10, (uint32_t)k) * (y1 - y0);
        if (inside(hx, hy, ctx) > 3)
            disc(c, hx, hy, 1.6f, 0xFFFFF0u, 0.5f);
    }
}

typedef struct ell { float cx, cy, rx, ry; } ell;
static float in_ell(float x, float y, const void *v)
{
    const ell *e = (const ell *)v;
    float dx = (x - e->cx) / e->rx, dy = (y - e->cy) / e->ry, n = 1.0f - sqrtf(dx * dx + dy * dy);
    /* a bumpy rim: leaves */
    n += 0.06f * sinf(atan2f(dy, dx) * 9 + e->cx);
    return n * fminf(e->rx, e->ry);
}
typedef struct ells { ell e[3]; int n; } ells;
static float in_ells(float x, float y, const void *v)
{
    const ells *s = (const ells *)v;
    float best = -1e9f;
    int k;
    for (k = 0; k < s->n; k++)
        best = fmaxf(best, in_ell(x, y, &s->e[k]));
    return best;
}
typedef struct tiers { float cx, base, top, hw; } tiers;
static float in_cone(float x, float y, const void *v)
{
    const tiers *t = (const tiers *)v;
    float best = -1e9f;
    int k;
    for (k = 0; k < 3; k++) {           /* three tiers, each a triangle */
        float b = t->base - k * (t->base - t->top) * 0.28f, tp = t->top + (2 - k) * 0;
        float h = b - (k == 2 ? t->top : b - (t->base - t->top) * 0.55f), w = t->hw * (1.0f - 0.22f * k);
        float f = (b - y) / h, half;
        if (f < 0 || f > 1)
            continue;
        half = w * (1 - f);
        best = fmaxf(best, fminf(half - fabsf(x - t->cx), (b - y) * 0.5f));
        (void)tp;
    }
    return best;
}

static void trunk(canvas *c, float cx, float y0, float y1, float w)
{
    int x, y;
    for (y = (int)y0; y < (int)y1; y++)
        for (x = (int)(cx - w); x < (int)(cx + w + 1); x++) {
            float *p = px(c, x, y), t = (x + 0.5f - (cx - w)) / (2 * w);
            if (fabsf(x + 0.5f - cx) > w)
                continue;
            p[0] = 0.50f * (0.75f + 0.4f * t), p[1] = 0.36f * (0.75f + 0.4f * t), p[2] = 0.26f * (0.75f + 0.4f * t);
            p[3] = 1;
        }
}

static void paint_sprites(canvas *c)
{
    int x, y;
    /* clear the billboard rows to transparent */
    for (y = 256; y < 384; y++)
        for (x = 0; x < 256; x++) {
            float *p = px(c, x, y);
            p[0] = p[1] = p[2] = 0.5f, p[3] = 0;
        }
    {   /* lollipop: 3.2 m x 4.6 m in 64 x 128; the crown at 2.9 m, radii 1.45 x 1.55 (the model's) */
        float sx = 64 / 3.2f, sy = 128 / 4.6f;
        ell e = { 32, 384 - 2.9f * sy, 1.45f * sx, 1.55f * sy };
        trunk(c, 32, 384 - 2.2f * sy, 384, 0.17f * sx);
        crown(c, 0, 256, 64, 384, in_ell, &e, 801);
    }
    {   /* cone: 2.72 m x 5.25 m */
        float sx = 64 / 2.72f, sy = 128 / 5.25f;
        tiers t = { 96, 384 - 0.8f * sy, 384 - 5.15f * sy, 1.30f * sx };
        trunk(c, 96, 384 - 1.2f * sy, 384, 0.14f * sx);
        crown(c, 64, 256, 128, 384, in_cone, &t, 811);
    }
    {   /* oak: 4.4 m x 5.4 m, three clumps */
        float sx = 64 / 4.4f, sy = 128 / 5.4f;
        ells e = { { { 160 - 0.55f * sx, 384 - 3.2f * sy, 1.35f * sx, 1.2f * sy },
                     { 160 + 0.65f * sx, 384 - 3.0f * sy, 1.25f * sx, 1.15f * sy },
                     { 160 + 0.05f * sx, 384 - 4.05f * sy, 1.30f * sx, 1.10f * sy } }, 3 };
        trunk(c, 160, 384 - 2.6f * sy, 384, 0.24f * sx);
        crown(c, 128, 256, 192, 384, in_ells, &e, 821);
    }
    {   /* a person: 0.52 m x 1.4 m in 32 x 64: a round body (white: the test's paint), a ball head */
        float sx = 32 / 0.52f, sy = 64 / 1.40f;
        for (y = 256; y < 320; y++)
            for (x = 192; x < 224; x++) {
                float h = (320 - (y + 0.5f)) / sy, u = (x + 0.5f - 208) / sx, *p = px(c, x, y);
                float body = h < 0.92f ? 0.19f - 0.02f * h / 0.92f : h < 1.02f ? 0.17f * sqrtf(fmaxf(0, 1 - ((h - 0.92f) / 0.10f) * ((h - 0.92f) / 0.10f))) : -1;
                float hd = sqrtf(u * u + (h - 1.19f) * (h - 1.19f) * 0.9f);
                if (fabsf(u) < body) {
                    float v = 0.85f + 0.15f * (1 - fabsf(u) / body);
                    p[0] = p[1] = p[2] = v * (h < 0.5f ? 0.62f : 1.0f), p[3] = 1;
                } else if (hd < 0.155f) {
                    int hair = h > 1.22f;
                    p[0] = hair ? 0.32f : 0.95f, p[1] = hair ? 0.22f : 0.78f, p[2] = hair ? 0.16f : 0.66f, p[3] = 1;
                }
            }
    }
    /* a phone box's side: red frame, windows of small panes, a sign at the top */
    rect(c, 224, 256, 256, 320, 0xD02A22u);
    for (y = 0; y < 64; y++)
        for (x = 0; x < 32; x++)
            cover(c, 224 + x, 256 + y, 1);
    rect(c, 226, 262, 254, 268, 0x1C1C22u);
    rect(c, 228, 263, 252, 267, 0xFFF4D6u);
    for (y = 0; y < 5; y++)
        for (x = 0; x < 3; x++)
            rrect(c, 228 + x * 8.2f, 272 + y * 8.0f, 234 + x * 8.2f, 278 + y * 8.0f, 0.5f, 0xBEDCF0u);
    /* a bicycle side on: two wheels, the frame, a saddle and bars (cut-out) */
    {
        float wy = 344, r = 7.5f;
        int k;
        for (y = 320; y < 352; y++)
            for (x = 192; x < 256; x++) {
                float *p = px(c, x, y);
                p[3] = 0;
            }
        for (k = 0; k < 2; k++) {
            float wx = 204 + k * 32;
            for (y = 320; y < 352; y++)
                for (x = 192; x < 256; x++) {
                    float d = sqrtf((x + 0.5f - wx) * (x + 0.5f - wx) + (y + 0.5f - wy) * (y + 0.5f - wy));
                    if (fabsf(d - r) < 1.1f) {
                        float *p = px(c, x, y);
                        p[0] = p[1] = p[2] = 0.18f, p[3] = 1;
                    } else if (d < r - 1 && (((x + y) & 3) == 0 && fabsf((x - wx) - (y - wy)) < 0.8f)) {
                        float *p = px(c, x, y);
                        p[0] = p[1] = p[2] = 0.75f, p[3] = 1;
                    }
                }
            disc(c, wx, wy, 1.6f, 0xC8CCD4u, 1);
            for (y = (int)(wy - 2); y <= (int)(wy + 2); y++)
                for (x = (int)(wx - 2); x <= (int)(wx + 2); x++)
                    cover(c, x, y, 1);
        }
        /* the frame: down tube, top tube, seat tube, the forks (bright paint: white, the vertex colour tints) */
        {
            static const float seg[6][4] = { { 204, 344, 220, 344 }, { 220, 344, 216, 330 }, { 216, 330, 232, 330 },
                                             { 220, 344, 232, 330 }, { 232, 330, 236, 344 }, { 204, 344, 216, 330 } };
            int s, t;
            for (s = 0; s < 6; s++)
                for (t = 0; t <= 40; t++) {
                    float fx = lerpf(seg[s][0], seg[s][2], t / 40.0f), fy = lerpf(seg[s][1], seg[s][3], t / 40.0f);
                    disc(c, fx, fy, 1.2f, 0xF4F4F4u, 1);
                    for (y = (int)fy - 1; y <= (int)fy + 1; y++)
                        for (x = (int)fx - 1; x <= (int)fx + 1; x++)
                            cover(c, x, y, 1);
                }
            rrect(c, 212, 326, 220, 329, 1, 0x2A2A30u);           /* saddle */
            rrect(c, 230, 324, 237, 327, 1, 0x2A2A30u);           /* bars */
            for (y = 324; y < 330; y++)
                for (x = 212; x < 238; x++)
                    if ((x < 221 && y >= 326) || (x >= 230 && y < 328))
                        cover(c, x, y, 1);
        }
    }
    /* a post box: red, a dark slot, the crown on top; a parasol: bold stripes */
    for (y = 352; y < 384; y++)
        for (x = 192; x < 256; x++) {
            float *p = px(c, x, y), col[3];
            if (x < 224) {
                col3(0xD8261Eu, col);
                if (y >= 358 && y < 361 && x > 198 && x < 218)
                    col3(0x1C1C22u, col);
                if (y >= 364 && y < 371 && x > 201 && x < 215)
                    col3(0xF2E6C8u, col);
            } else
                col3(((x - 224) / 4) & 1 ? 0xFFFBF2u : 0x2E9A5Au, col);
            p[0] = col[0], p[1] = col[1], p[2] = col[2], p[3] = 1;
        }
}

static void paint_props(void)
{
    static const char *signs[8] = { "BAKERY", "CAFE", "TOYS", "BOOKS", "FLOWERS", "SWEETS", "POST", "GROCER" };
    static const uint32_t boards[8] = { 0xB0383Cu, 0x2E6A4Au, 0x3A5AB0u, 0x6A3A8Au, 0xD0507Au, 0xE08A2Au,
                                        0xC03030u, 0x3A7A3Au };
    static const uint32_t stripes[4] = { 0xE0383Cu, 0x2E9A5Au, 0x3A6AD0u, 0xF0B020u };
    canvas c = cv_new(256, PH, 1, 1, 1, 1);
    int x, y, k;
    /* leaves: overlapping round clumps, each lit from the top left, light so the tint colours them */
    rect(&c, 0, 0, 128, 128, 0x9CB08Cu);
    for (k = 0; k < 150; k++) {
        float lx = hashf(111, (uint32_t)k) * 128, ly = hashf(112, (uint32_t)k) * 128, r = 6 + 7 * hashf(113, (uint32_t)k);
        for (y = (int)(ly - r) - 1; y <= (int)(ly + r) + 1; y++)
            for (x = (int)(lx - r) - 1; x <= (int)(lx + r) + 1; x++) {
                float dx = x + 0.5f - lx, dy = y + 0.5f - ly, d = sqrtf(dx * dx + dy * dy), cov, v, col[3];
                int xx = ((x % 128) + 128) % 128, yy = ((y % 128) + 128) % 128;
                if (d > r + 0.5f)
                    continue;
                cov = clampf(r - d + 0.5f, 0, 1);
                v = 0.80f + 0.20f * clampf(1 - (dx + dy + r * 1.2f) / (r * 2.4f), 0, 1) - 0.12f * (d / r) * (d / r);
                col[0] = v * 0.96f, col[1] = v, col[2] = v * 0.86f;
                over(&c, xx, yy, col, cov);
            }
    }
    /* bark */
    for (y = 0; y < 128; y++)
        for (x = 128; x < 160; x++) {
            float *p = px(&c, x, y), v = 0.85f + 0.15f * vnoise(x * 0.5f, y * 0.06f, 64, 121);
            p[0] = 0.55f * v, p[1] = 0.38f * v, p[2] = 0.26f * v;
        }
    /* wood planks */
    for (y = 0; y < 64; y++)
        for (x = 160; x < 192; x++) {
            float *p = px(&c, x, y), v = (y % 8 == 7 ? 0.7f : 1.0f) * (0.9f + 0.1f * vnoise(x * 0.08f, y * 0.7f, 64, 131));
            p[0] = 0.80f * v, p[1] = 0.58f * v, p[2] = 0.38f * v;
        }
    /* paving: light stone slabs, a planter's sides and a path's top */
    for (y = 64; y < 128; y++)
        for (x = 160; x < 192; x++) {
            float *p = px(&c, x, y), v = 0.93f + 0.07f * vnoise(x * 0.3f, y * 0.3f, 64, 133);
            if ((y - 64) % 16 == 0 || (x - 160 + ((y - 64) / 16) * 8) % 16 == 0)
                v *= 0.80f;
            p[0] = 0.92f * v, p[1] = 0.86f * v, p[2] = 0.76f * v;
        }
    /* white; glass: dark blue with a streak of sky */
    rect(&c, 192, 0, 224, 32, 0xFAFAFAu);
    for (y = 0; y < 32; y++)
        for (x = 224; x < 256; x++) {
            float *p = px(&c, x, y), t = (float)y / 32.0f, s = fabsf((x - 224) + (y - 0) * 0.8f - 18.0f) < 3.0f ? 1.0f : 0.0f;
            p[0] = lerpf(0.42f, 0.22f, t) + 0.35f * s, p[1] = lerpf(0.56f, 0.30f, t) + 0.35f * s;
            p[2] = lerpf(0.78f, 0.46f, t) + 0.25f * s;
        }
    /* a hub (lamps' and benches' metal), water: blue ripples */
    rect(&c, 192, 32, 224, 64, 0x2A2A30u);
    disc(&c, 208, 48, 15.5f, 0x34343Cu, 1);
    disc(&c, 208, 48, 10.5f, 0xE6E8EEu, 1);
    for (y = 32; y < 64; y++)
        for (x = 224; x < 256; x++) {
            float *p = px(&c, x, y), v = 0.5f + 0.5f * sinf((x * 0.6f + y * 0.3f) + 2 * vnoise(x * 0.2f, y * 0.2f, 16, 141));
            p[0] = 0.48f + 0.25f * v, p[1] = 0.66f + 0.2f * v, p[2] = 0.88f + 0.12f * v;
        }
    /* flowers: big bold blooms with a light middle, on a bed of leaves */
    rect(&c, 192, 64, 224, 96, 0x4E9A3Au);
    for (k = 0; k < 30; k++) {
        static const uint32_t fl[5] = { 0xFF4A64u, 0xFFD02Au, 0xFFFFFFu, 0xC060FFu, 0xFF7A20u };
        float fx = 193 + hashf(151, (uint32_t)k) * 30, fy = 65 + hashf(152, (uint32_t)k) * 30;
        disc(&c, fx + 0.6f, fy + 0.8f, 2.9f, 0x2E6A2Au, 0.7f);
        disc(&c, fx, fy, 2.6f, fl[k % 5], 1);
        disc(&c, fx - 0.5f, fy - 0.5f, 0.9f, 0xFFF6C0u, 1);
    }
    rect(&c, 224, 64, 256, 96, 0x2A2A30u);                     /* rubber */
    for (y = 96; y < 128; y++)                                 /* a lantern's glass, glowing */
        for (x = 192; x < 224; x++) {
            float *p = px(&c, x, y), t = (y - 96) / 32.0f;
            p[0] = 1.0f, p[1] = lerpf(0.95f, 0.80f, t), p[2] = lerpf(0.75f, 0.45f, t);
        }
    rect(&c, 224, 96, 256, 128, 0x3C5A50u);                    /* painted metal */
    /* the picket fence: 4 m, 64 px a metre; pickets 0.09 m every 0.16 m, pointed; two rails; clear between */
    for (y = 128; y < 192; y++)
        for (x = 0; x < 256; x++) {
            float *p = px(&c, x, y), u = (x + 0.5f) / 64.0f, h = (192 - (y + 0.5f)) / 64.0f;
            float m = fmodf(u, 0.16f), t = fabsf(m - 0.08f), top = 0.92f - 1.2f * t;
            int picket = t < 0.045f && h < top, rail = (fabsf(h - 0.25f) < 0.035f || fabsf(h - 0.68f) < 0.035f);
            if (picket || rail) {
                float v = picket ? (m < 0.07f ? 1.0f : 0.86f) : 0.80f;
                if (picket && h < 0.08f)
                    v *= 0.85f;
                p[0] = 0.98f * v, p[1] = 0.97f * v, p[2] = 0.94f * v, p[3] = 1;
            } else {
                p[0] = 0.9f, p[1] = 0.9f, p[2] = 0.88f, p[3] = 0;
            }
        }
    /* awnings: bold stripes across, a scalloped edge drawn by the valance's own strip (its lower 8 rows) */
    for (k = 0; k < 4; k++)
        for (y = 192; y < 224; y++)
            for (x = k * 64; x < k * 64 + 64; x++) {
                float *p = px(&c, x, y), col[3];
                int stripe = ((x - k * 64) / 8) & 1;
                col3(stripe ? 0xFFFBF2u : stripes[k], col);
                if (y >= 216) {                                 /* the valance: scallops */
                    float sx = fmodf((float)(x - k * 64) + 0.5f, 8.0f) - 4.0f;
                    if ((y - 216) > 6.5f - 0.35f * sx * sx)
                        col[0] *= 0.55f, col[1] *= 0.55f, col[2] *= 0.6f;
                }
                if (y == 192 || y == 193)
                    col[0] *= 0.8f, col[1] *= 0.8f, col[2] *= 0.8f;
                p[0] = col[0], p[1] = col[1], p[2] = col[2];
            }
    /* signs: a board with a light rim, the name in cream capitals */
    for (k = 0; k < 8; k++) {
        float sx = (float)(k % 4) * 64, sy = 224.0f + (float)(k / 4) * 16, w = 6.0f * (float)strlen(signs[k]) - 1;
        rect(&c, (int)sx, (int)sy, (int)sx + 64, (int)sy + 16, 0xF2E6C8u);
        rect(&c, (int)sx + 1, (int)sy + 1, (int)sx + 63, (int)sy + 15, boards[k]);
        text(&c, sx + 32 - w * 0.5f + 0.5f, sy + 5, signs[k], 0x1C1C22u);
        text(&c, sx + 32 - w * 0.5f, sy + 4, signs[k], 0xFFF4D6u);
    }
    paint_sprites(&c);
    /* crates: slatted, light wood; fruit: rows of round fruit in four colours */
    for (y = 384; y < 416; y++)
        for (x = 0; x < 64; x++) {
            float *p = px(&c, x, y), col[3];
            if (x < 32) {
                col3(0xD8B07Au, col);
                if ((y - 384) % 8 < 1 || x % 32 < 2 || x % 32 > 29)
                    col3(0xA07848u, col);
            } else {
                static const uint32_t fr[4] = { 0xFF8A1Eu, 0xE83A2Au, 0x8AD040u, 0xFFD838u };
                int fx = (x - 32) / 8, fy = (y - 384) / 8;
                float dx = (x - 32) % 8 - 3.5f, dy = (y - 384) % 8 - 3.5f;
                col3(dx * dx + dy * dy < 12 ? fr[(fx / 2 + (fy / 2) * 2) % 4] : 0x6A4A2Au, col);
                if (dx * dx + dy * dy < 3 && dx < 0 && dy < 0)
                    col[0] = col[0] * 0.6f + 0.4f, col[1] = col[1] * 0.6f + 0.4f, col[2] = col[2] * 0.6f + 0.4f;
            }
            p[0] = col[0], p[1] = col[1], p[2] = col[2];
        }
    /* a barn's long wall: red boards, white trim, a big door with a white cross; its end: boards, a hay door */
    for (y = 384; y < 448; y++)
        for (x = 64; x < 160; x++) {
            float *p = px(&c, x, y), col[3], v = 0.92f + 0.08f * vnoise(x * 0.4f, y * 0.05f, 64, 161);
            int lx = x < 128 ? x - 64 : x - 128, ly = y - 384, w = x < 128 ? 64 : 32;
            col3(0xB83A30u, col);
            if (lx % 4 == 0)
                v *= 0.82f;
            if (lx < 2 || lx >= w - 2 || ly < 2)
                col3(0xF4F0E8u, col), v = 1;
            if (x < 128 && lx >= 22 && lx < 42 && ly >= 30) {          /* the door */
                int dx = lx - 22, dy = ly - 30;
                col3(0x9A2A22u, col);
                if (dx < 2 || dx >= 18 || dy < 2 || abs(dx * 34 / 20 - dy) < 2 || abs((19 - dx) * 34 / 20 - dy) < 2)
                    col3(0xF4F0E8u, col), v = 1;
            }
            if (x >= 128 && lx >= 10 && lx < 22 && ly >= 8 && ly < 20)  /* the hay door */
                col3(0x3A2A24u, col), v = 1;
            p[0] = col[0] * v, p[1] = col[1] * v, p[2] = col[2] * v;
        }
    /* stone (a bridge, a plinth): blocks; bronze: dark green-brown with a sheen; hay: gold straw */
    for (y = 384; y < 448; y++)
        for (x = 160; x < 256; x++) {
            float *p = px(&c, x, y), col[3], v;
            if (x < 192) {
                int row = (y - 384) / 8, bx = (x - 160 + (row & 1) * 6) % 12;
                v = (bx == 0 || (y - 384) % 8 == 0) ? 0.72f : 0.92f + 0.12f * hashf(171, (uint32_t)(row * 16 + (x - 160 + (row & 1) * 6) / 12));
                col3(0xCDBA9Au, col);
            } else if (x < 224 && y < 416) {
                v = 0.8f + 0.3f * vnoise(x * 0.3f, y * 0.3f, 64, 172);
                col3(0x5A7A5Au, col);
            } else if (x >= 224) {
                v = 0.85f + 0.2f * vnoise(x * 0.9f, y * 0.12f, 64, 173);
                col3(0xE8C870u, col);
            } else {
                v = 1;
                col3(0xFFFFFFu, col);
            }
            p[0] = col[0] * v, p[1] = col[1] * v, p[2] = col[2] * v;
        }
    /* weatherboard (a windmill, a shed): white boards; a silo: ribbed metal; a farmhouse: cream walls and windows */
    for (y = 448; y < 512; y++)
        for (x = 0; x < 160; x++) {
            float *p = px(&c, x, y), col[3], v = 1;
            int ly = y - 448;
            if (x < 32) {
                col3(0xFAF6EEu, col);
                v = ly % 5 == 4 ? 0.80f : 0.96f + 0.04f * (ly % 5);
                if (x >= 12 && x < 20 && ly >= 46)
                    col3(0x4A3A30u, col), v = 1;            /* a door at the foot */
                if (x >= 13 && x < 19 && ly >= 14 && ly < 22)
                    col3(0x3A4A6Au, col), v = 1;            /* a window */
            } else if (x < 64) {
                col3(0xE4E8EEu, col);
                v = ((x - 32) % 4 == 0 ? 0.82f : 1.0f) * (ly % 12 == 0 ? 0.85f : 1.0f);
            } else {
                int lx = x < 128 ? x - 64 : x - 128, w = x < 128 ? 64 : 32;
                col3(0xFFF4E2u, col);
                v = 0.96f + 0.04f * vnoise(x * 0.5f, y * 0.5f, 64, 181);
                if (x < 128) {
                    int k2;
                    for (k2 = 0; k2 < 2; k2++) {            /* two windows up, two down and a door */
                        int wx = 8 + k2 * 40, top;
                        for (top = 0; top < 2; top++) {
                            int wy = top ? 10 : 38;
                            if (lx >= wx && lx < wx + 12 && ly >= wy && ly < wy + 13) {
                                col3((lx - wx) == 6 || (ly - wy) == 6 ? 0xFAF8F2u : 0x3A5A8Au, col), v = 1;
                                if (lx == wx || lx == wx + 11 || ly == wy || ly == wy + 12)
                                    col3(0xFAF8F2u, col);
                            }
                        }
                    }
                    if (lx >= 28 && lx < 37 && ly >= 40)
                        col3(0x3A6A4Au, col), v = 1;
                } else if (lx >= 10 && lx < 22 && ly >= 22 && ly < 35) {
                    col3((lx - 10) == 6 ? 0xFAF8F2u : 0x3A5A8Au, col), v = 1;
                }
                (void)w;
            }
            p[0] = col[0] * v, p[1] = col[1] * v, p[2] = col[2] * v;
        }
    to_image(&c, 4, GT_IMG_MIPMAP | GT_IMG_CUTOUT);
}

/* ---- The vehicle atlas (256 x 256) ------------------------------------------------------------------------ */
static const short vhr[VH_COUNT][4] = {
    { 0, 0, 128, 48 },              /* side glass: rear and front windows, the pillars */
    { 128, 0, 192, 48 },            /* windscreen */
    { 192, 0, 256, 48 },            /* rear window */
    { 0, 48, 256, 96 },             /* the bus's windows */
    { 0, 96, 64, 160 },             /* the bus's front */
    { 128, 96, 256, 160 },          /* a van's side */
    { 0, 160, 64, 224 },            /* crates */
    { 128, 160, 160, 192 },         /* white */
    { 160, 160, 192, 192 },         /* hub */
    { 192, 160, 224, 192 },         /* tyre */
    { 224, 160, 256, 192 },         /* headlamp */
    { 128, 192, 160, 224 },         /* tail lamp */
    { 160, 192, 192, 224 },         /* grille */
    { 192, 192, 224, 208 },         /* rear plate */
    { 192, 208, 224, 224 },         /* front plate */
    { 224, 192, 256, 224 },         /* skin */
    { 0, 224, 64, 256 },            /* a sail */
    { 64, 224, 96, 256 },           /* dark (wheel arches) */
    { 96, 224, 128, 256 },          /* chrome */
    { 64, 96, 128, 160 },           /* the bus's back */
    { 64, 160, 128, 224 },          /* one window in its frame (a truck's, a van's, the bus's door) */
};

void veh_uv(int what, float uv[4])
{
    const short *r = vhr[what];
    uv[0] = (r[0] + 0.5f) / 256.0f;
    uv[1] = (r[1] + 0.5f) / 256.0f;
    uv[2] = (r[2] - 0.5f) / 256.0f;
    uv[3] = (r[3] - 0.5f) / 256.0f;
}

/* glass with the evening sky in it: lilac above, warm below, a streak */
static void glass_px(canvas *c, float x0, float y0, float x1, float y1, float r)
{
    int x, y, k;
    rrect(c, x0, y0, x1, y1, r, 0x2A2E3Au);
    for (y = (int)(y0 + 2); y < (int)(y1 - 2); y++)
        for (x = (int)(x0 + 2); x < (int)(x1 - 2); x++) {
            float t = (y - y0) / (y1 - y0), g[3], s = (x - x0) + (y - y0) * 1.2f;
            g[0] = lerpf(0.62f, 0.32f, t), g[1] = lerpf(0.66f, 0.34f, t), g[2] = lerpf(0.86f, 0.52f, t);
            if (fmodf(s, 34.0f) < 5.0f)
                for (k = 0; k < 3; k++) g[k] = lerpf(g[k], 1.0f, 0.45f);
            over(c, x, y, g, 1);
        }
}

static void paint_vehicle(void)
{
    canvas c = cv_new(256, 256, 1, 1, 1, 1);
    int x, y, k;
    /* side glass: the pillars body-dark, two windows with rounded corners */
    rect(&c, 0, 0, 128, 48, 0x22242Cu);
    glass_px(&c, 7, 5, 60, 44, 4);
    glass_px(&c, 67, 5, 122, 44, 4);
    rect(&c, 0, 44, 128, 48, 0x22242Cu);
    /* windscreen: a black rubber frame, glass, the wipers' sweep */
    rect(&c, 128, 0, 192, 48, 0x22242Cu);
    glass_px(&c, 131, 3, 189, 45, 3);
    for (k = 0; k < 2; k++)
        for (x = 0; x < 16; x++)
            shade(&c, 142 + k * 22 + x, 42 - x / 3, 0.4f);
    /* rear window: a frame, glass, a brake light at the top, demister lines */
    rect(&c, 192, 0, 256, 48, 0x22242Cu);
    glass_px(&c, 195, 4, 253, 45, 3);
    rect(&c, 214, 5, 234, 8, 0xE03028u);
    for (y = 14; y < 42; y += 5)
        rect(&c, 199, y, 249, y + 1, 0x8A6A6Au);
    /* the bus's windows: six in a row in dark frames, their tops sliding vents */
    rect(&c, 0, 48, 256, 96, 0x22242Cu);
    for (k = 0; k < 6; k++) {
        float wx = 4 + k * 42.0f;
        glass_px(&c, wx, 52, wx + 38, 92, 3);
        rect(&c, (int)wx + 2, 62, (int)wx + 36, 63, 0x22242Cu);
    }
    /* the bus's front: a big windscreen, the destination board */
    rect(&c, 0, 96, 64, 160, 0x22242Cu);
    rect(&c, 4, 99, 60, 110, 0x16161Au);
    {
        static const char *dest = "TOWN";
        int i;
        for (i = 0; dest[i]; i++)
            ;
        text(&c, 32 - i * 3.0f, 101, dest, 0xFFB030u);
    }
    glass_px(&c, 3, 113, 61, 157, 3);
    /* the bus's back: a rear window, an engine grille */
    rect(&c, 64, 96, 128, 160, 0x22242Cu);
    glass_px(&c, 68, 99, 124, 130, 3);
    for (y = 136; y < 156; y += 3)
        rect(&c, 72, y, 120, y + 1, 0x4A4A54u);
    /* a van's side: white (the paint), the doors' seams and handles */
    for (y = 96; y < 160; y++)
        for (x = 128; x < 256; x++) {
            float *p = px(&c, x, y), v = 1.0f;
            int lx = x - 128;
            if (lx == 44 || lx == 45 || lx == 92 || lx == 93 || lx == 124 || y == 156)
                v = 0.55f;
            if ((lx >= 36 && lx < 42 && y >= 120 && y < 123) || (lx >= 96 && lx < 102 && y >= 120 && y < 123))
                v = 0.45f;
            p[0] = p[1] = p[2] = v;
        }
    /* crates: slatted boards */
    for (y = 160; y < 224; y++)
        for (x = 0; x < 64; x++) {
            float *p = px(&c, x, y), col[3], v = 0.92f + 0.08f * vnoise(x * 0.5f, y * 0.1f, 64, 191);
            col3(0xD2A86Eu, col);
            if ((y - 160) % 16 < 2 || x % 32 < 2)
                v *= 0.7f;
            if (x % 32 > 10 && x % 32 < 22 && (y - 160) % 32 > 10 && (y - 160) % 32 < 18)
                col3(0x5A3A2Au, col);   /* a stencilled mark */
            p[0] = col[0] * v, p[1] = col[1] * v, p[2] = col[2] * v;
        }
    /* one window in its frame */
    rect(&c, 64, 160, 128, 224, 0x22242Cu);
    glass_px(&c, 68, 164, 124, 220, 5);
    rect(&c, 128, 160, 160, 192, 0xFFFFFFu);
    /* a hub: chrome with five holes on a dark tyre wall */
    rect(&c, 160, 160, 192, 192, 0x2A2A30u);
    disc(&c, 176, 176, 15.5f, 0x34343Cu, 1);
    disc(&c, 176, 176, 10.5f, 0xE6E8EEu, 1);
    for (k = 0; k < 5; k++)
        disc(&c, 176 + 6.2f * cosf(k * 2 * GT_PI / 5), 176 + 6.2f * sinf(k * 2 * GT_PI / 5), 1.8f, 0x8A8E98u, 1);
    disc(&c, 176, 176, 2.4f, 0xB8BCC6u, 1);
    /* a tyre's tread */
    for (y = 160; y < 192; y++)
        for (x = 192; x < 224; x++) {
            float *p = px(&c, x, y), v = (x - 192) % 6 < 2 ? 0.13f : 0.19f;
            p[0] = p[1] = p[2] = v;
        }
    /* a headlamp: a round lamp on chrome; a tail lamp: red with an amber band */
    rect(&c, 224, 160, 256, 192, 0xC8CCD4u);
    disc(&c, 240, 176, 13, 0xFFFFF0u, 1);
    disc(&c, 240, 176, 8, 0xFFF4D0u, 1);
    rect(&c, 128, 192, 160, 224, 0xD82A22u);
    rect(&c, 128, 192, 160, 200, 0xFF9A1Eu);
    rect(&c, 128, 216, 160, 224, 0xF4F4F4u);
    /* a grille: chrome bars on black */
    rect(&c, 160, 192, 192, 224, 0x1C1C22u);
    for (y = 195; y < 222; y += 5)
        rect(&c, 162, y, 190, y + 2, 0xB8BCC6u);
    /* number plates: yellow at the back, white at the front, dark marks */
    rect(&c, 192, 192, 224, 208, 0xFFD430u);
    rect(&c, 192, 208, 224, 224, 0xF6F6F0u);
    for (k = 0; k < 5; k++) {
        rect(&c, 196 + k * 5, 197, 199 + k * 5, 204, 0x1C1C22u);
        rect(&c, 196 + k * 5, 213, 199 + k * 5, 220, 0x1C1C22u);
    }
    rect(&c, 224, 192, 256, 224, 0xF2C8A8u);   /* skin */
    /* a windmill's sail: a lattice of white bars on its red-brown canvas */
    for (y = 224; y < 256; y++)
        for (x = 0; x < 64; x++) {
            float *p = px(&c, x, y), col[3];
            col3(((x % 8) < 2 || (y % 8) < 2) ? 0xF4F0E8u : 0xA8503Cu, col);
            p[0] = col[0], p[1] = col[1], p[2] = col[2];
        }
    rect(&c, 64, 224, 96, 256, 0x16161Cu);      /* dark */
    for (y = 224; y < 256; y++)                 /* chrome: a bright band */
        for (x = 96; x < 128; x++) {
            float *p = px(&c, x, y), t = (y - 224) / 32.0f, v = 0.62f + 0.38f * expf(-(t - 0.35f) * (t - 0.35f) * 30);
            p[0] = v * 0.96f, p[1] = v * 0.97f, p[2] = v;
        }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- The compass rose round the fountain: 17 m across in 256 ------------------------------------------- */
static void paint_rose(void)
{
    canvas c = cv_new(256, 256, 0.72f, 0.68f, 0.64f, 1);
    int x, y, k;
    const float R = 128, ring0 = 124, ring1 = 116, star = 108, inner = 46;   /* (pixels from the middle) */
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float dx = x + 0.5f - 128, dy = y + 0.5f - 128, d = sqrtf(dx * dx + dy * dy), a = atan2f(dy, dx);
            float *p = px(&c, x, y), col[3], v = 0.95f + 0.07f * vnoise(x * 0.25f, y * 0.25f, 64, 201);
            int i;
            col3(0xEAE0CCu, col);       /* pale sandstone slabs */
            {                           /* slabs in rings and radial joints */
                float ring = fmodf(d, 16.0f), seg = fmodf((a + GT_PI) * d / (2 * GT_PI) * (2 * GT_PI) / 22.0f, 1.0f);
                if (ring < 1.0f || seg < 0.05f)
                    v *= 0.82f;
            }
            /* the star: eight points, the long ones north, east, south, west (the town's -z is north) */
            for (i = 0; i < 8; i++) {
                float pa = i * GT_PI / 4, len = (i & 1) ? star * 0.62f : star, w = (i & 1) ? 15.0f : 22.0f;
                float da = a - pa, along, across;
                while (da > GT_PI) da -= 2 * GT_PI;
                while (da < -GT_PI) da += 2 * GT_PI;
                along = d * cosf(da);
                across = d * sinf(da);
                if (along > 0 && along < len && fabsf(across) < w * (1 - along / len)) {
                    /* each point in two halves, light and dark: the toy's bevel */
                    uint32_t lc = (i & 1) ? 0xC8A050u : (i == 6 ? 0xD8402Eu : 0x3A5A9Au);
                    col3(across > 0 ? lc : rgb_scale(lc, 0.72f), col);
                    v = 0.98f + 0.04f * vnoise(x * 0.4f, y * 0.4f, 64, 202);
                    if (fabsf(across) > w * (1 - along / len) - 1.2f)
                        v *= 0.7f;
                }
            }
            if (d < inner)                      /* under the fountain: plain */
                col3(0xD8CCB4u, col), v = 0.95f;
            if (d > ring1 && d < ring0) {       /* a dark granite band */
                col3(0x6A6470u, col);
                v = 0.9f + 0.15f * hashf(203, (uint32_t)((int)((a + GT_PI) * 40)));
            }
            if (d >= ring0 && d < R)            /* its kerb */
                col3(0xB8AEA0u, col), v = 0.95f;
            if (d >= R)
                col3(0xA89A8Cu, col), v = 1;
            for (i = 0; i < 4; i++) {           /* N, E, S, W letters' marks: a bronze stud at each long point */
                float sa = i * GT_PI / 2, sx = 128 + cosf(sa) * (star + 2), sy = 128 + sinf(sa) * (star + 2);
                if ((x + 0.5f - sx) * (x + 0.5f - sx) + (y + 0.5f - sy) * (y + 0.5f - sy) < 10)
                    col3(0xE8C050u, col), v = 1;
            }
            p[0] = col[0] * v, p[1] = col[1] * v, p[2] = col[2] * v;
        }
    (void)k;
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- The farmland's detail: pale, a little grain and clod, tiled every 8 m ------------------------------ */
static void paint_field(void)
{
    /* (128 square: the same as the farmland's pages over it. DOS-GL's G400 path sets up a fogged triangle on the
     * CPU, and there a second map smaller than the first is sampled at the first's size: 2026-12-10) */
    canvas c = cv_new(128, 128, 1, 1, 1, 1);
    int x, y;
    for (y = 0; y < 128; y++)
        for (x = 0; x < 128; x++) {
            float *p = px(&c, x, y), n = fbm((float)x, (float)y, 128, 8, 3, 211), g = hashf(212, (uint32_t)(y * 128 + x));
            float v = 0.90f + 0.10f * n + (g < 0.08f ? -0.06f : g > 0.94f ? 0.04f : 0);
            p[0] = v, p[1] = v, p[2] = v * 0.98f;
        }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- Sprites --------------------------------------------------------------------------------------------- */
static void paint_glow(void)
{
    canvas c = cv_new(64, 64, 0, 0, 0, 1);
    int x, y;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float dx = (x + 0.5f - 32) / 32, dy = (y + 0.5f - 32) / 32, r2 = dx * dx + dy * dy, *p = px(&c, x, y);
            float v = r2 >= 1 ? 0 : expf(-r2 * 5.0f) * (1 - r2) + 0.6f * expf(-r2 * 40.0f);
            v = clampf(v, 0, 1);
            p[0] = p[1] = p[2] = v;
        }
    to_image(&c, 3, GT_IMG_CLAMP);
}

static void paint_blob(void)
{
    canvas c = cv_new(64, 64, 1, 1, 1, 1);
    int x, y;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float dx = (x + 0.5f - 32) / 32, dy = (y + 0.5f - 32) / 32, r2 = dx * dx + dy * dy, *p = px(&c, x, y);
            float v = 1.0f - 0.62f * clampf(1.15f - r2 * 1.15f, 0, 1) * clampf(1.15f - r2 * 1.15f, 0, 1);
            p[0] = p[1] = v;
            p[2] = lerpf(v, 1.0f, 0.15f);       /* (cool in the shade) */
        }
    to_image(&c, 3, GT_IMG_CLAMP);
}

/* Clouds: four in 128 x 128 cells (a bank of heaps, a towering heap, a long streak, a pair of puffs). Each a union
 * of soft puffs lit from below (the low sun), its alpha easing to nothing well inside its cell on every side:
 * no edge shows at any angle. Light so that the test's colours (gold towards the sun, rose and lilac away) tint
 * them. */
typedef struct puff { float x, y, r; } puff;
static void paint_cloud(void)
{
    static const puff shapes[4][9] = {
        { { 0.26f, 0.60f, 0.13f }, { 0.40f, 0.52f, 0.17f }, { 0.55f, 0.48f, 0.19f }, { 0.70f, 0.55f, 0.15f },
          { 0.80f, 0.62f, 0.10f }, { 0.48f, 0.62f, 0.14f }, { 0.62f, 0.63f, 0.13f }, { 0.34f, 0.64f, 0.10f }, { 0, 0, 0 } },
        { { 0.50f, 0.40f, 0.17f }, { 0.40f, 0.52f, 0.16f }, { 0.60f, 0.54f, 0.16f }, { 0.50f, 0.28f, 0.12f },
          { 0.32f, 0.64f, 0.12f }, { 0.68f, 0.64f, 0.12f }, { 0.50f, 0.62f, 0.16f }, { 0.58f, 0.36f, 0.12f }, { 0, 0, 0 } },
        { { 0.22f, 0.55f, 0.08f }, { 0.32f, 0.52f, 0.10f }, { 0.44f, 0.50f, 0.11f }, { 0.56f, 0.51f, 0.11f },
          { 0.68f, 0.53f, 0.10f }, { 0.78f, 0.55f, 0.08f }, { 0.50f, 0.56f, 0.09f }, { 0.38f, 0.57f, 0.08f }, { 0.62f, 0.57f, 0.08f } },
        { { 0.32f, 0.55f, 0.13f }, { 0.42f, 0.48f, 0.12f }, { 0.36f, 0.62f, 0.10f }, { 0.64f, 0.58f, 0.12f },
          { 0.72f, 0.50f, 0.10f }, { 0.58f, 0.62f, 0.09f }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } },
    };
    canvas c = cv_new(256, 256, 1, 1, 1, 0);
    int s, x, y, k;
    for (s = 0; s < 4; s++)
        for (y = 0; y < 128; y++)
            for (x = 0; x < 128; x++) {
                float u = (x + 0.5f) / 128.0f, v = (y + 0.5f) / 128.0f, d = 0, lit = 0, wsum = 0, edge, a, *p;
                for (k = 0; k < 9; k++) {
                    const puff *f = &shapes[s][k];
                    float dx, dy, q, w;
                    if (f->r <= 0)
                        continue;
                    dx = (u - f->x) / f->r;
                    dy = (v - f->y) / f->r;
                    q = dx * dx + dy * dy;
                    w = expf(-q * 2.4f);
                    d += w;
                    if (q < 1.6f) {     /* the puff as a ball lit from below and in front */
                        float nz = sqrtf(fmaxf(0, 1.0f - q / 1.6f)), nd = dy / 1.26f;
                        lit += w * clampf(0.55f * nz + 0.65f * nd + 0.25f, 0, 1);
                        wsum += w;
                    }
                }
                d *= smooth01((0.80f - v + 0.05f * vnoise(u * 8, 0, 8, 225 + (uint32_t)s)) / 0.24f);   /* a soft base */
                /* the window: nothing past 6% from the cell's edges, all of it by 22% */
                edge = fminf(fminf(u, 1 - u), fminf(v, 1 - v));
                d *= smooth01((edge - 0.06f) / 0.16f);
                a = smooth01((d - 0.16f) / 0.55f);
                a *= 0.90f + 0.10f * vnoise(u * 10, v * 10, 10, 221 + (uint32_t)s);
                p = px(&c, (s & 1) * 128 + x, (s >> 1) * 128 + y);
                lit = wsum > 0 ? lit / wsum : 0.5f;
                p[0] = p[1] = p[2] = clampf(0.50f + 0.50f * lit + 0.05f * (1 - a), 0, 1);
                p[3] = a;
            }
    to_image(&c, 4, GT_IMG_CLAMP | GT_IMG_MIPMAP);
}

void paint_textures(void)
{
    nimages = 0;
    paint_grass();
    paint_road();
    paint_pave();
    paint_cobble();
    paint_house_atlas();
    paint_civic_atlas();
    paint_roof();
    paint_props();
    paint_glow();
    paint_blob();
    paint_cloud();
    paint_rose();
    paint_field();
    paint_vehicle();
    if (nimages != GT_T_COUNT) {
        fprintf(stderr, "towngen: %d textures painted, %d expected\n", nimages, GT_T_COUNT);
        exit(1);
    }
}
