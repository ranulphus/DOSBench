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
 * A cell is 64 x 128: a bay 3.3 m across and two storeys (6.6 m) up; row 0 its top. Positions below are in
 * metres from the bay's bottom left (u across, h up), so the painter and the baker's windows agree. */
#define CW 64
#define CH 128
#define BAY_W 3.3f
#define BAY_H 6.6f
#define PXM (CW / BAY_W)                /* pixels a metre */
#define GABLE_PX 30                     /* a house gable's height in its cell (towngen.c's gable_uv) */

static float cx_of(int cell) { return (float)(cell % 4) * CW; }
static float cy_of(int cell) { return (float)(cell / 4) * CH; }
static float X(int cell, float u) { return cx_of(cell) + u * PXM; }
static float Y(int cell, float h) { return cy_of(cell) + CH - h * PXM; }

typedef struct winspec { float u0, h0, u1, h1; } winspec;
/* the windows of each kind of cell: ground floor first */
static const winspec W_GROUND = { 0.65f, 0.95f, 2.65f, 2.65f }, W_UPPER = { 0.75f, 4.05f, 2.55f, 5.75f };
static const winspec W_DOOR_UP = { 0.85f, 4.05f, 2.45f, 5.75f }, W_SIDE = { 1.20f, 4.30f, 2.10f, 5.40f };
static const winspec W_SHOP = { 0.25f, 0.55f, 3.05f, 2.75f }, W_SHOPDOOR = { 0.85f, 0.0f, 2.45f, 2.45f };
static const winspec W_CHURCH = { 0.95f, 1.30f, 2.35f, 5.30f };

int cell_windows(int atlas, int cell, cell_win *out)
{
    const winspec *w[2] = { NULL, NULL };
    int n = 0, k;
    if (atlas == GT_T_HOUSE)
        switch (cell) {
        case HC_PLASTER_WIN: case HC_BRICK_WIN: w[0] = &W_GROUND; w[1] = &W_UPPER; break;
        case HC_PLASTER_DOOR: case HC_BRICK_DOOR: w[0] = &W_DOOR_UP; break;
        case HC_PLASTER_SIDE: case HC_BRICK_SIDE: w[0] = &W_SIDE; break;
        default: break;
        }
    else
        switch (cell) {
        case CC_SHOP_WIN: w[0] = &W_SHOP; w[1] = &W_UPPER; break;
        case CC_SHOP_DOOR: w[0] = &W_SHOPDOOR; w[1] = &W_DOOR_UP; break;
        case CC_CHURCH_WIN: w[0] = &W_CHURCH; break;
        case CC_SHOP_SIDE: w[0] = &W_SIDE; break;
        default: break;
        }
    for (k = 0; k < 2; k++)
        if (w[k]) {
            out[n].u0 = w[k]->u0 / BAY_W;
            out[n].u1 = w[k]->u1 / BAY_W;
            out[n].v0 = w[k]->h0 / BAY_H;
            out[n].v1 = w[k]->h1 / BAY_H;
            out[n].ground = w[k]->h0 < 3.0f;
            n++;
        }
    return n;
}

void cell_uv(int cell, float uv[4])
{
    /* a half texel in from the cell's edges: no neighbour bleeds in at the full size */
    uv[0] = (cx_of(cell) + 0.5f) / 256.0f;
    uv[2] = (cx_of(cell) + CW - 0.5f) / 256.0f;
    uv[1] = (cy_of(cell) + 0.5f) / 256.0f;
    uv[3] = (cy_of(cell) + CH - 0.5f) / 256.0f;
}

static void plaster(canvas *c, int cell, uint32_t base_rgb, uint32_t plinth_rgb)
{
    int x, y, k;
    float b[3], pl[3];
    col3(base_rgb, b);
    col3(plinth_rgb, pl);
    for (y = (int)cy_of(cell); y < (int)cy_of(cell) + CH; y++)
        for (x = (int)cx_of(cell); x < (int)cx_of(cell) + CW; x++) {
            float *p = px(c, x, y), h = (cy_of(cell) + CH - (y + 0.5f)) / PXM;
            float n = fbm((float)x, (float)y, 256, 16, 2, 81);
            for (k = 0; k < 3; k++)
                p[k] = (h < 0.45f ? pl[k] : b[k]) * (0.97f + 0.05f * n);
            if (h >= 0.45f && h < 0.52f)
                shade(c, x, y, 1.05f);          /* the plinth's top */
            if (fabsf(h - 3.3f) < 0.07f)
                shade(c, x, y, 1.06f);          /* a string course between the floors */
            if (fabsf(h - 3.21f) < 0.05f)
                shade(c, x, y, 0.88f);
        }
}

static void brick(canvas *c, int cell)
{
    int x, y, k;
    for (y = (int)cy_of(cell); y < (int)cy_of(cell) + CH; y++)
        for (x = (int)cx_of(cell); x < (int)cx_of(cell) + CW; x++) {
            int ly = (int)cy_of(cell) + CH - 1 - y, row = ly / 4, lx = x - (int)cx_of(cell) + (row & 1) * 4;
            int bx = lx % 8, by = ly % 4, id = row * 16 + lx / 8;
            float *p = px(c, x, y), v[3];
            float h = (ly + 0.5f) / PXM;
            uint32_t bc = hashf(91, (uint32_t)(id + cell * 1000)) < 0.15f ? 0xA8503Cu
                        : hashf(92, (uint32_t)(id + cell * 1000)) < 0.2f ? 0xC4704Eu : 0xB86046u;
            col3(bc, v);
            if (bx == 7 || by == 3) {
                col3(0xE2D6C6u, v);             /* mortar */
            } else if (by == 0)
                for (k = 0; k < 3; k++) v[k] *= 1.08f;
            if (h < 0.45f)
                for (k = 0; k < 3; k++) v[k] *= 0.82f;   /* a darker plinth */
            for (k = 0; k < 3; k++)
                p[k] = v[k];
        }
}

/* A window: white frame outlined in dark, warm glass (the lightmap makes it glow or not), white glazing bars,
 * curtains, a sill, and shutters for the plaster houses. */
static void window(canvas *c, int cell, const winspec *w, uint32_t curtain, int shutters, int bars)
{
    float x0 = X(cell, w->u0), x1 = X(cell, w->u1), y0 = Y(cell, w->h1), y1 = Y(cell, w->h0);
    int x, y, k;
    float g0[3], g1[3];
    if (shutters) {
        rrect(c, x0 - 9, y0, x0 - 1, y1, 1, 0x3E8A6Au);
        rrect(c, x1 + 1, y0, x1 + 9, y1, 1, 0x3E8A6Au);
        for (y = (int)y0 + 2; y < (int)y1; y += 3) {
            for (x = (int)x0 - 8; x < (int)x0 - 2; x++) shade(c, x, y, 0.82f);
            for (x = (int)x1 + 2; x < (int)x1 + 8; x++) shade(c, x, y, 0.82f);
        }
    }
    rrect(c, x0 - 2.5f, y0 - 2.5f, x1 + 2.5f, y1 + 2.5f, 1.5f, 0x3A3E4Cu);   /* outline */
    rrect(c, x0 - 1.5f, y0 - 1.5f, x1 + 1.5f, y1 + 1.5f, 1.0f, 0xFAF8F2u);   /* frame */
    col3(0xFFE7A6u, g0);
    col3(0xFFC46Au, g1);
    for (y = (int)y0 + 1; y < (int)y1 - 1; y++)
        for (x = (int)x0 + 1; x < (int)x1 - 1; x++) {
            float t = (y - y0) / (y1 - y0), g[3];
            for (k = 0; k < 3; k++)
                g[k] = lerpf(g0[k], g1[k], t);
            over(c, x, y, g, 1);
        }
    if (curtain) {
        float cc[3];
        col3(curtain, cc);
        for (y = (int)y0 + 1; y < (int)y1 - 1; y++)
            for (x = (int)x0 + 1; x < (int)x1 - 1; x++) {
                float fx = (x + 0.5f - x0) / (x1 - x0), sway = 0.03f * sinf((y - y0) * 0.9f);
                if (fx < 0.18f + sway || fx > 0.82f - sway)
                    over(c, x, y, cc, 0.9f);
            }
    }
    if (bars) {
        float mx = 0.5f * (x0 + x1), my = y0 + 0.42f * (y1 - y0);
        rect(c, (int)(mx - 1), (int)y0, (int)(mx + 1), (int)y1, 0xFAF8F2u);
        rect(c, (int)x0, (int)(my - 1), (int)x1, (int)(my + 1), 0xFAF8F2u);
    }
    rrect(c, x0 - 3.5f, y1 + 1, x1 + 3.5f, y1 + 4, 1, 0xF4F2EAu);             /* the sill */
    for (x = (int)x0 - 3; x < (int)x1 + 4; x++)
        shade(c, x, (int)y1 + 4, 0.75f);
}

static void door(canvas *c, int cell, uint32_t rgb)
{
    float x0 = X(cell, 0.95f), x1 = X(cell, 2.35f), y0 = Y(cell, 2.55f), y1 = Y(cell, 0.0f);
    int k;
    rrect(c, x0 - 3, y0 - 3, x1 + 3, y1, 2, 0x3A3E4Cu);
    rrect(c, x0 - 2, y0 - 2, x1 + 2, y1, 1.5f, 0xFAF8F2u);
    rrect(c, x0, y0 + 9, x1, y1, 0.5f, rgb);                                   /* the door */
    rrect(c, x0 + 1, y0, x1 - 1, y0 + 8, 0.5f, 0xFFD98Au);                     /* a fanlight */
    rect(c, (int)(0.5f * (x0 + x1)), (int)y0, (int)(0.5f * (x0 + x1)) + 1, (int)y0 + 8, 0xFAF8F2u);
    for (k = 0; k < 2; k++) {                                                   /* panels */
        float py0 = y0 + 13 + k * 13;
        rrect(c, x0 + 3, py0, 0.5f * (x0 + x1) - 1.5f, py0 + 10, 1, rgb_scale(rgb, 1.18f));
        rrect(c, 0.5f * (x0 + x1) + 1.5f, py0, x1 - 3, py0 + 10, 1, rgb_scale(rgb, 1.18f));
    }
    disc(c, x1 - 4, y0 + 30, 1.4f, 0xFFD24Au, 1);                              /* the knob */
    rrect(c, x0 - 5, y1 - 2, x1 + 5, y1 + 1, 0.5f, 0xD8D2C8u);                 /* the step */
}

static void paint_house_atlas(void)
{
    canvas c = cv_new(256, 256, 1, 1, 1, 1);
    int x, y;
    plaster(&c, HC_PLASTER_WIN, 0xF8F2E6u, 0xD9CCB8u);
    window(&c, HC_PLASTER_WIN, &W_GROUND, 0xD0504Au, 1, 1);
    window(&c, HC_PLASTER_WIN, &W_UPPER, 0x4A78C8u, 1, 1);
    plaster(&c, HC_PLASTER_DOOR, 0xF8F2E6u, 0xD9CCB8u);
    door(&c, HC_PLASTER_DOOR, 0x2E5FB0u);
    window(&c, HC_PLASTER_DOOR, &W_DOOR_UP, 0xD0504Au, 0, 1);
    disc(&c, X(HC_PLASTER_DOOR, 2.85f), Y(HC_PLASTER_DOOR, 2.2f), 2.2f, 0x30343Au, 1);  /* a door lamp */
    disc(&c, X(HC_PLASTER_DOOR, 2.85f), Y(HC_PLASTER_DOOR, 2.2f), 1.4f, 0xFFE9A0u, 1);
    brick(&c, HC_BRICK_WIN);
    window(&c, HC_BRICK_WIN, &W_GROUND, 0x3F7F4Fu, 0, 1);
    window(&c, HC_BRICK_WIN, &W_UPPER, 0xE0A030u, 0, 1);
    brick(&c, HC_BRICK_DOOR);
    door(&c, HC_BRICK_DOOR, 0x2F7A4Au);
    window(&c, HC_BRICK_DOOR, &W_DOOR_UP, 0x3F7F4Fu, 0, 1);
    plaster(&c, HC_PLASTER_SIDE, 0xF8F2E6u, 0xD9CCB8u);
    window(&c, HC_PLASTER_SIDE, &W_SIDE, 0x4A78C8u, 0, 0);
    brick(&c, HC_BRICK_SIDE);
    window(&c, HC_BRICK_SIDE, &W_SIDE, 0xE0A030u, 0, 0);
    /* Gables: a triangle maps the cell's foot, GABLE_PX tall (its wall's proportions: towngen.c's gable_uv),
     * apex at the middle. Plaster with a round window; or plaster framed in dark timber. */
    plaster(&c, HC_PLASTER_GABLE, 0xF8F2E6u, 0xF8F2E6u);
    {
        float gx = cx_of(HC_PLASTER_GABLE) + 32, gy = cy_of(HC_PLASTER_GABLE) + CH - 12.3f;
        disc(&c, gx, gy, 5.6f, 0x3A3E4Cu, 1);
        disc(&c, gx, gy, 4.8f, 0xFAF8F2u, 1);
        disc(&c, gx, gy, 3.6f, 0xFFDA8Eu, 1);
        rect(&c, (int)gx, (int)(gy - 3.6f), (int)gx + 1, (int)(gy + 3.6f), 0xFAF8F2u);
    }
    plaster(&c, HC_BRICK_GABLE, 0xF6EEDCu, 0xF6EEDCu);
    for (y = (int)cy_of(HC_BRICK_GABLE) + CH - GABLE_PX; y < (int)cy_of(HC_BRICK_GABLE) + CH; y++)
        for (x = (int)cx_of(HC_BRICK_GABLE); x < (int)cx_of(HC_BRICK_GABLE) + CW; x++) {
            /* u across, v up the triangle (1 its apex); px a pixel in those units */
            float u = (x + 0.5f - cx_of(HC_BRICK_GABLE)) / CW, v = (cy_of(HC_BRICK_GABLE) + CH - (y + 0.5f)) / GABLE_PX;
            float pu = 1.0f / CW, pv = 1.0f / GABLE_PX, edge = 1.0f - 2.0f * fabsf(u - 0.5f);
            int beam = (v < 2.2f * pv) ||                                       /* the tie beam */
                       (fabsf(u - 0.5f) < 1.2f * pu) ||                         /* the king post */
                       ((fabsf(u - 0.25f) < 1.0f * pu || fabsf(u - 0.75f) < 1.0f * pu) && v < edge) ||
                       (fabsf((v - 2 * pv) - (u - 0.25f) * 2.2f) < 1.6f * pv && u > 0.25f && u < 0.5f) ||
                       (fabsf((v - 2 * pv) - (0.75f - u) * 2.2f) < 1.6f * pv && u > 0.5f && u < 0.75f) ||
                       (v > edge - 2.2f * pv && v < edge + 0.5f * pv);          /* along the roof's edge */
            if (beam) {
                float d[3];
                col3(0x5A3A2Au, d);
                over(&c, x, y, d, 1);
            }
        }
    to_image(&c, 3, GT_IMG_MIPMAP);
}

static void stone(canvas *c, int cell)
{
    int x, y, k;
    for (y = (int)cy_of(cell); y < (int)cy_of(cell) + CH; y++)
        for (x = (int)cx_of(cell); x < (int)cx_of(cell) + CW; x++) {
            int ly = (int)cy_of(cell) + CH - 1 - y, row = ly / 8, lx = x - (int)cx_of(cell) + (row & 1) * 8;
            int bx = lx % 16, by = ly % 8, id = row * 8 + lx / 16;
            float *p = px(c, x, y), v[3], k2 = 0.92f + 0.12f * hashf(101, (uint32_t)(id + cell * 500));
            col3(0xE0CDA6u, v);
            if (bx == 15 || by == 7)
                k2 *= 0.80f;
            else if (by == 0 || bx == 0)
                k2 *= 1.05f;
            k2 *= 0.97f + 0.05f * fbm((float)x, (float)y, 256, 16, 2, 102);
            for (k = 0; k < 3; k++)
                p[k] = v[k] * k2;
        }
}

/* stained glass: diamonds of four colours, lead between */
static void stained(canvas *c, float x0, float y0, float x1, float y1, int arch)
{
    static const uint32_t panes[4] = { 0xE84A4Au, 0x4A7CE8u, 0xF2C440u, 0x50B868u };
    int x, y;
    float r = 0.5f * (x1 - x0);
    for (y = (int)y0 - 3; y < (int)y1 + 3; y++)
        for (x = (int)x0 - 3; x < (int)x1 + 3; x++) {
            float fx = x + 0.5f, fy = y + 0.5f, cxp = 0.5f * (x0 + x1), d, inside;
            float col[3];
            if (arch && fy < y0 + r)
                d = sqrtf((fx - cxp) * (fx - cxp) + (fy - (y0 + r)) * (fy - (y0 + r))) - r;
            else
                d = fmaxf(fmaxf(x0 - fx, fx - x1), fmaxf(y0 - fy, fy - y1));
            if (d > 3)
                continue;
            if (d > 0) {
                col3(d > 2 ? 0x8A7A62u : 0x3A3E4Cu, col);       /* a stone surround, then the lead */
                over(c, x, y, col, 1);
                continue;
            }
            {
                float a = (fx - x0) / 7.0f + (fy - y0) / 7.0f, b = (fx - x0) / 7.0f - (fy - y0) / 7.0f;
                int ia = (int)floorf(a), ib = (int)floorf(b);
                float ea = a - ia, eb = b - ib;
                inside = (ea > 0.12f && ea < 0.88f && eb > 0.12f && eb < 0.88f);
                col3(inside ? panes[((ia * 3 + ib * 5) % 4 + 4) % 4] : 0x3A3E4Cu, col);
                if (inside)
                    for (int k = 0; k < 3; k++) col[k] = 0.55f + 0.45f * col[k];
                over(c, x, y, col, 1);
            }
        }
}

static void paint_civic_atlas(void)
{
    canvas c = cv_new(256, 256, 1, 1, 1, 1);
    int k, x, y;
    /* shop front: a big lit window with goods on shelves; the flat over it */
    plaster(&c, CC_SHOP_WIN, 0xF8F2E6u, 0x5A4A58u);
    {
        float x0 = X(CC_SHOP_WIN, W_SHOP.u0), x1 = X(CC_SHOP_WIN, W_SHOP.u1), y0 = Y(CC_SHOP_WIN, W_SHOP.h1),
              y1 = Y(CC_SHOP_WIN, W_SHOP.h0);
        rrect(&c, x0 - 3, y0 - 3, x1 + 3, y1 + 3, 1, 0x3A3E4Cu);
        rrect(&c, x0 - 2, y0 - 2, x1 + 2, y1 + 2, 1, 0x40566Eu);
        rrect(&c, x0, y0, x1, y1, 0.5f, 0xFFE2A0u);
        for (k = 0; k < 2; k++) {                       /* shelves of coloured goods */
            float sy = y0 + 13 + k * 12;
            int i;
            rect(&c, (int)x0 + 1, (int)sy + 6, (int)x1 - 1, (int)sy + 8, 0xB88A5Au);
            for (i = 0; i < 7; i++) {
                static const uint32_t goods[6] = { 0xE84A6Au, 0x4AA8E8u, 0xF2B030u, 0x68C058u, 0xB070D8u, 0xF07A3Au };
                float gx = x0 + 4 + i * (x1 - x0 - 8) / 6.5f;
                rrect(&c, gx, sy, gx + 4.5f, sy + 6, 1.5f, goods[(i + k * 3) % 6]);
            }
        }
        rect(&c, (int)(0.5f * (x0 + x1)), (int)y0, (int)(0.5f * (x0 + x1)) + 2, (int)y1, 0x40566Eu);
    }
    window(&c, CC_SHOP_WIN, &W_UPPER, 0x9A5AC0u, 0, 1);
    plaster(&c, CC_SHOP_DOOR, 0xF8F2E6u, 0x5A4A58u);
    {
        float x0 = X(CC_SHOP_DOOR, W_SHOPDOOR.u0), x1 = X(CC_SHOP_DOOR, W_SHOPDOOR.u1), y0 = Y(CC_SHOP_DOOR, W_SHOPDOOR.h1),
              y1 = Y(CC_SHOP_DOOR, W_SHOPDOOR.h0);
        rrect(&c, x0 - 3, y0 - 3, x1 + 3, y1, 1, 0x3A3E4Cu);
        rrect(&c, x0 - 2, y0 - 2, x1 + 2, y1, 1, 0x40566Eu);
        rrect(&c, x0 + 1, y0 + 1, x1 - 1, y1 - 1, 0.5f, 0xFFE2A0u);
        rect(&c, (int)x0 + 1, (int)(y0 + 0.55f * (y1 - y0)), (int)x1 - 1, (int)(y0 + 0.55f * (y1 - y0)) + 2, 0x40566Eu);
        disc(&c, x1 - 4, y0 + 0.55f * (y1 - y0) + 6, 1.3f, 0xFFD24Au, 1);
    }
    window(&c, CC_SHOP_DOOR, &W_DOOR_UP, 0x9A5AC0u, 0, 1);
    /* the church */
    stone(&c, CC_CHURCH_WIN);
    stained(&c, X(CC_CHURCH_WIN, W_CHURCH.u0), Y(CC_CHURCH_WIN, W_CHURCH.h1), X(CC_CHURCH_WIN, W_CHURCH.u1),
            Y(CC_CHURCH_WIN, W_CHURCH.h0), 1);
    stone(&c, CC_STONE);
    rrect(&c, X(CC_STONE, 1.45f), Y(CC_STONE, 4.6f), X(CC_STONE, 1.85f), Y(CC_STONE, 3.2f), 1, 0x2C2A34u);
    stone(&c, CC_CLOCK);
    {
        float cxp = X(CC_CLOCK, 1.65f), cyp = Y(CC_CLOCK, 2.3f);
        disc(&c, cxp, cyp, 27, 0x2C3A5Cu, 1);                  /* a blue dial ring with gold marks */
        disc(&c, cxp, cyp, 23, 0xFBF7EAu, 1);
        for (k = 0; k < 12; k++) {
            float a = k * GT_PI / 6;
            disc(&c, cxp + 19.5f * cosf(a), cyp + 19.5f * sinf(a), k % 3 ? 1.2f : 2.0f, 0x2C3A5Cu, 1);
        }
        for (k = 0; k < 12; k++) {
            float a = k * GT_PI / 6;
            disc(&c, cxp + 25 * cosf(a), cyp + 25 * sinf(a), 1.3f, 0xF2C440u, 1);
        }
        /* the belfry's louvred, arched opening above */
        rrect(&c, X(CC_CLOCK, 0.85f), Y(CC_CLOCK, 6.2f), X(CC_CLOCK, 2.45f), Y(CC_CLOCK, 4.0f), 9, 0x3A3448u);
        for (y = (int)Y(CC_CLOCK, 5.6f); y < (int)Y(CC_CLOCK, 4.1f); y += 4)
            rect(&c, (int)X(CC_CLOCK, 0.95f), y, (int)X(CC_CLOCK, 2.35f), y + 1, 0x6A5E70u);
    }
    stone(&c, CC_CHURCH_DOOR);
    {
        float x0 = X(CC_CHURCH_DOOR, 0.55f), x1 = X(CC_CHURCH_DOOR, 2.75f), y0 = Y(CC_CHURCH_DOOR, 3.5f),
              y1 = Y(CC_CHURCH_DOOR, 0.0f), r = 0.5f * (x1 - x0);
        for (y = (int)y0 - 5; y < (int)y1; y++)
            for (x = (int)x0 - 5; x < (int)x1 + 5; x++) {
                float fx = x + 0.5f, fy = y + 0.5f, cxp = 0.5f * (x0 + x1), d, col[3];
                if (fy < y0 + r)
                    d = sqrtf((fx - cxp) * (fx - cxp) + (fy - (y0 + r)) * (fy - (y0 + r))) - r;
                else
                    d = fmaxf(x0 - fx, fx - x1);
                if (d > 4)
                    continue;
                if (d > 0)
                    col3(0xB8A27Eu, col);
                else {
                    col3(0x8A5634u, col);
                    if (((int)(fx - x0)) % 6 == 0)
                        col3(0x6A402Au, col);           /* planks */
                    if (fabsf(fy - (y1 - 10)) < 1.2f || fabsf(fy - (y0 + r + 6)) < 1.2f)
                        col3(0x2E2A2Au, col);           /* iron straps */
                }
                over(&c, x, y, col, 1);
            }
        disc(&c, 0.5f * (x0 + x1) + 4, y1 - 22, 1.6f, 0x2E2A2Au, 1);
    }
    stone(&c, CC_STONE_GABLE);
    {
        /* the church's gable maps 37 px of the cell's foot (12 m by 7 m): a rose window in it */
        float cxp = cx_of(CC_STONE_GABLE) + 32, cyp = cy_of(CC_STONE_GABLE) + CH - 16;
        disc(&c, cxp, cyp, 10, 0x8A7A62u, 1);
        disc(&c, cxp, cyp, 8.6f, 0x3A3E4Cu, 1);
        for (k = 0; k < 8; k++) {
            static const uint32_t petals[4] = { 0xE84A4Au, 0x4A7CE8u, 0xF2C440u, 0x50B868u };
            float a = k * GT_PI / 4;
            disc(&c, cxp + 4.6f * cosf(a), cyp + 4.6f * sinf(a), 2.5f, rgb_mix(petals[k % 4], 0xFFFFFFu, 0.35f), 1);
        }
        disc(&c, cxp, cyp, 2.2f, 0xF2C440u, 1);
    }
    plaster(&c, CC_SHOP_SIDE, 0xF8F2E6u, 0xD9CCB8u);
    window(&c, CC_SHOP_SIDE, &W_SIDE, 0x4A78C8u, 0, 0);
    to_image(&c, 3, GT_IMG_MIPMAP);
}

/* ---- The props atlas ----------------------------------------------------------------------------------------
 * Row 0 (y 0..127): leaves 0..127, bark 128..159, wood 160..191, then a 2 x 4 grid of 32 x 32 (white, glass;
 * hub, water; flowers, rubber; lantern, metal). Row 1 (128..191): the picket fence, 4 m. Row 2 (192..223): four
 * awnings. Row 3 (224..255): eight signs of 64 x 16. */
void props_uv(int what, float uv[4])
{
    static const short r[PR_COUNT][4] = {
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
    };
    uv[0] = (r[what][0] + 0.5f) / 256.0f;
    uv[1] = (r[what][1] + 0.5f) / 256.0f;
    uv[2] = (r[what][2] - 0.5f) / 256.0f;
    uv[3] = (r[what][3] - 0.5f) / 256.0f;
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

static void paint_props(void)
{
    static const char *signs[8] = { "BAKERY", "CAFE", "TOYS", "BOOKS", "FLOWERS", "SWEETS", "POST", "GROCER" };
    static const uint32_t boards[8] = { 0xB0383Cu, 0x2E6A4Au, 0x3A5AB0u, 0x6A3A8Au, 0xD0507Au, 0xE08A2Au,
                                        0xC03030u, 0x3A7A3Au };
    static const uint32_t stripes[4] = { 0xE0383Cu, 0x2E9A5Au, 0x3A6AD0u, 0xF0B020u };
    canvas c = cv_new(256, 256, 1, 1, 1, 1);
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
    /* white; glass: dark blue with a streak of sky */
    rect(&c, 192, 0, 224, 32, 0xFAFAFAu);
    for (y = 0; y < 32; y++)
        for (x = 224; x < 256; x++) {
            float *p = px(&c, x, y), t = (float)y / 32.0f, s = fabsf((x - 224) + (y - 0) * 0.8f - 18.0f) < 3.0f ? 1.0f : 0.0f;
            p[0] = lerpf(0.42f, 0.22f, t) + 0.35f * s, p[1] = lerpf(0.56f, 0.30f, t) + 0.35f * s;
            p[2] = lerpf(0.78f, 0.46f, t) + 0.25f * s;
        }
    /* a wheel's face: tyre, a bright hub with five holes */
    rect(&c, 192, 32, 224, 64, 0x2A2A30u);
    disc(&c, 208, 48, 15.5f, 0x34343Cu, 1);
    disc(&c, 208, 48, 10.5f, 0xE6E8EEu, 1);
    for (k = 0; k < 5; k++)
        disc(&c, 208 + 6.2f * cosf(k * 2 * GT_PI / 5), 48 + 6.2f * sinf(k * 2 * GT_PI / 5), 1.8f, 0x8A8E98u, 1);
    disc(&c, 208, 48, 2.4f, 0xB8BCC6u, 1);
    /* water: blue ripples */
    for (y = 32; y < 64; y++)
        for (x = 224; x < 256; x++) {
            float *p = px(&c, x, y), v = 0.5f + 0.5f * sinf((x * 0.6f + y * 0.3f) + 2 * vnoise(x * 0.2f, y * 0.2f, 16, 141));
            p[0] = 0.38f + 0.25f * v, p[1] = 0.62f + 0.2f * v, p[2] = 0.86f + 0.12f * v;
        }
    /* flowers: dots of colour on green */
    rect(&c, 192, 64, 224, 96, 0x4E9A3Au);
    for (k = 0; k < 26; k++) {          /* big bold blooms with a light middle, on a bed of leaves */
        static const uint32_t fl[5] = { 0xFF4A64u, 0xFFD02Au, 0xFFFFFFu, 0xC060FFu, 0xFF7A20u };
        float fx = 194 + hashf(151, (uint32_t)k) * 28, fy = 66 + hashf(152, (uint32_t)k) * 28;
        disc(&c, fx + 0.6f, fy + 0.8f, 2.9f, 0x2E6A2Au, 0.7f);
        disc(&c, fx, fy, 2.7f, fl[k % 5], 1);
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
    to_image(&c, 4, GT_IMG_MIPMAP | GT_IMG_CUTOUT);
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

static void paint_cloud(void)
{
    canvas c = cv_new(128, 64, 1, 1, 1, 0);
    int x, y, k;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 128; x++) {
            float *p = px(&c, x, y), d = 0, u = (x + 0.5f) / 128.0f, v = (y + 0.5f) / 64.0f;
            for (k = 0; k < 7; k++) {
                float cx = 0.18f + 0.64f * k / 6.0f + 0.05f * (hashf(161, (uint32_t)k) - 0.5f);
                float cy = 0.62f - 0.28f * sinf(GT_PI * k / 6.0f) * (0.7f + 0.3f * hashf(162, (uint32_t)k));
                float r = 0.13f + 0.12f * sinf(GT_PI * k / 6.0f), dx = (u - cx) / r * 0.5f, dy = (v - cy) / r;
                d += expf(-(dx * dx + dy * dy) * 2.2f);
            }
            d *= smooth01((0.80f - v) / 0.10f);        /* a flat base */
            d = clampf((d - 0.30f) * 1.6f, 0, 1) * (0.8f + 0.2f * vnoise(u * 12, v * 6, 12, 163));
            p[0] = p[1] = p[2] = lerpf(0.86f, 1.0f, 1.0f - v);
            p[3] = d * 0.95f;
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
    if (nimages != GT_T_COUNT) {
        fprintf(stderr, "towngen: %d textures painted, %d expected\n", nimages, GT_T_COUNT);
        exit(1);
    }
}
