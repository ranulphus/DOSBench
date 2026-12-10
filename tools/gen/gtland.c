/* gtland.c - GTOWN's farmland (gt.h): past the ring road a strip of fields to GT_EDGE, then eight squares of
 * farmland to GT_LAND each way, then hazy land to the horizon.
 *
 *   hills      flat round the town, rolling up into hills past it; a knoll for the windmill; a valley for the river
 *   fields     a patchwork in rows: pasture with mown stripes, young crops in rows, ploughed earth, yellow
 *              rapeseed, gold wheat with tramlines and bales; hedgerows between them, trees along the hedgerows
 *   water      a river winding round the town's north and east; a hump-backed bridge where a lane crosses it
 *   farms      two, each a farmhouse, a barn and silos in a yard, a lane to each from the ring road
 *   a windmill on a knoll to the north (its sails turn: the test's model), woods on the hills
 *
 * The fields' colours and their light are baked together into the farmland's lightmap pages (gtbake.c, a chart
 * with land set), drawn under a pale detail texture: the patchwork is texels, not triangles. The ground is one
 * grid of 33 m squares (land_mesh_h: where things stand on it). Trees are instances (billboards in the test). */
#include "gt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RH GT_ROAD_HALF
#define EDGE GT_EDGE
#define LAND GT_LAND
#define GRID 24                         /* the land's grid: 24 x 24 squares over +-LAND */
#define GS (2 * LAND / GRID)            /* 33.3 m */

/* ---- Lines: the river and the lanes, Catmull-Rom through their points --------------------------------------- */
typedef struct line { float (*p)[2]; int n; } line;
static const float river_pts[][2] = {
    { -620, -330 }, { -420, -255 }, { -290, -205 }, { -170, -222 }, { -60, -196 }, { 30, -188 }, { 120, -170 },
    { 205, -205 }, { 285, -165 }, { 330, -60 }, { 300, 70 }, { 345, 200 }, { 470, 300 }, { 660, 330 },
};
static const float laneN_pts[][2] = {           /* north from the ring road at x = 26 over the bridge to farm N */
    { 26, -70 }, { 26, -81.5f }, { 26, -125 }, { 30, -165 }, { 31, -188 }, { 34, -212 }, { 50, -240 }, { 74, -258 },
    { 92, -262 },
};
static const float laneE_pts[][2] = {           /* east from the ring road at z = -26 to farm E */
    { 70, -26 }, { 81.5f, -26 }, { 125, -26 }, { 165, -35 }, { 205, -30 }, { 238, -14 }, { 252, -6 },
};
static line river, laneN, laneE;
float land_mill[4];

static void line_make(line *l, const float (*pts)[2], int n, int per)
{
    int i, k;
    l->n = (n - 1) * per + 1;
    l->p = (float (*)[2])malloc((size_t)l->n * sizeof *l->p);
    for (i = 0; i + 1 < n; i++)
        for (k = 0; k < per; k++) {
            const float *p0 = pts[i > 0 ? i - 1 : 0], *p1 = pts[i], *p2 = pts[i + 1], *p3 = pts[i + 2 < n ? i + 2 : n - 1];
            float t = (float)k / per, t2 = t * t, t3 = t2 * t;
            int j;
            for (j = 0; j < 2; j++)
                l->p[i * per + k][j] = 0.5f * (2 * p1[j] + (-p0[j] + p2[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t2 +
                                               (-p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j]) * t3);
        }
    l->p[l->n - 1][0] = pts[n - 1][0];
    l->p[l->n - 1][1] = pts[n - 1][1];
}

/* the distance from (x, z) to the line, and how far along it (metres) */
static float line_dist(const line *l, float x, float z, float *along)
{
    float best = 1e30f, s = 0, at = 0;
    int i;
    for (i = 0; i + 1 < l->n; i++) {
        float ax = l->p[i][0], az = l->p[i][1], dx = l->p[i + 1][0] - ax, dz = l->p[i + 1][1] - az;
        float len2 = dx * dx + dz * dz, t = len2 > 0 ? ((x - ax) * dx + (z - az) * dz) / len2 : 0, ex, ez, d;
        t = clampf(t, 0, 1);
        ex = ax + dx * t - x;
        ez = az + dz * t - z;
        d = ex * ex + ez * ez;
        if (d < best) {
            best = d;
            at = s + t * sqrtf(len2);
        }
        s += sqrtf(len2);
    }
    if (along)
        *along = at;
    return sqrtf(best);
}

/* ---- The hills ----------------------------------------------------------------------------------------------- */
#define MILL_X 52.0f
#define MILL_Z (-292.0f)
#define RIVER_HALF 6.0f

static void lines_init(void)
{
    if (river.p)
        return;
    line_make(&river, river_pts, (int)(sizeof river_pts / sizeof river_pts[0]), 8);
    line_make(&laneN, laneN_pts, (int)(sizeof laneN_pts / sizeof laneN_pts[0]), 6);
    line_make(&laneE, laneE_pts, (int)(sizeof laneE_pts / sizeof laneE_pts[0]), 6);
}

float land_h(float x, float z)
{
    float r = fmaxf(fabsf(x), fabsf(z)), e = r - EDGE, h, n1, n2, dr, k;
    if (e <= 0)
        return 0;
    lines_init();
    n1 = vnoise(x / 190.0f + 40, z / 190.0f + 40, 64, 3);
    n2 = vnoise(x / 95.0f + 11, z / 95.0f + 11, 64, 9);
    h = smooth01(e / 150.0f) * (5.0f + 30.0f * n1 * n1) + smooth01((e - 40.0f) / 220.0f) * 16.0f * n2;
    /* the windmill's knoll */
    k = ((x - MILL_X) * (x - MILL_X) + (z - MILL_Z) * (z - MILL_Z)) / (70.0f * 70.0f);
    h += 16.0f * expf(-k) * smooth01(e / 60.0f);
    /* the river's valley: its floor flat, its sides easing up */
    dr = line_dist(&river, x, z, NULL);
    h *= smooth01((dr - 14.0f) / 75.0f);
    return h;
}

static float grid_h[GRID + 1][GRID + 1];
static int grid_ok;

static void grid_init(void)
{
    int i, j;
    for (j = 0; j <= GRID; j++)
        for (i = 0; i <= GRID; i++)
            grid_h[j][i] = land_h(-LAND + i * GS, -LAND + j * GS);
    grid_ok = 1;
}

/* the height on the drawn ground (its triangles), where things stand */
static float land_mesh_h(float x, float z)
{
    float gx = (x + LAND) / GS, gz = (z + LAND) / GS, fx, fz, h0, h1, h2, h3;
    int i, j;
    if (!grid_ok)
        grid_init();
    i = (int)floorf(gx);
    j = (int)floorf(gz);
    if (i < 0 || j < 0 || i >= GRID || j >= GRID)
        return land_h(x, z);
    fx = gx - i;
    fz = gz - j;
    h0 = grid_h[j][i], h1 = grid_h[j + 1][i], h2 = grid_h[j + 1][i + 1], h3 = grid_h[j][i + 1];
    if (fz >= fx)
        return h0 + (h2 - h1) * fx + (h1 - h0) * fz;
    return h0 + (h3 - h0) * fx + (h2 - h3) * fz;
}

/* ---- The fields: rows across the land (turned a little), each row its own run of fields --------------------- */
#define ROT 0.21f
#define NROWS 64
#define NCOLS 64
static float row_w[NROWS + 1];                  /* rows' edges (w) */
static float col_u[NROWS][NCOLS + 1];           /* each row's fields' edges (u) */
static int fields_ok;

enum { F_PASTURE, F_CROP, F_PLOUGH, F_RAPE, F_WHEAT, F_MEADOW, F_KINDS };

static void fields_init(void)
{
    int j, i;
    float w = -1400;
    for (j = 0; j <= NROWS; j++) {
        row_w[j] = w;
        w += 46.0f + 44.0f * hashf(701, (uint32_t)j);
    }
    for (j = 0; j < NROWS; j++) {
        float u = -1400 - 60.0f * hashf(702, (uint32_t)j);
        for (i = 0; i <= NCOLS; i++) {
            col_u[j][i] = u;
            u += 52.0f + 70.0f * hashf(703, (uint32_t)(j * 131 + i));
        }
    }
    fields_ok = 1;
}

typedef struct field_at { int row, col, kind, along_u; float su, sw, edge; uint32_t id; } field_at;

static void field_find(float x, float z, field_at *f)
{
    float c = cosf(ROT), s = sinf(ROT), u = x * c + z * s, w = -x * s + z * c, e;
    int j = 0, i = 0;
    uint32_t h;
    if (!fields_ok)
        fields_init();
    while (j < NROWS - 1 && row_w[j + 1] <= w)
        j++;
    while (i < NCOLS - 1 && col_u[j][i + 1] <= u)
        i++;
    f->row = j;
    f->col = i;
    f->id = (uint32_t)(j * 977 + i * 131 + 5);
    h = hash32(f->id);
    {
        static const uint8_t mix[20] = { F_PASTURE, F_PASTURE, F_PASTURE, F_PASTURE, F_CROP, F_CROP, F_CROP,
                                         F_PLOUGH, F_PLOUGH, F_PLOUGH, F_RAPE, F_RAPE, F_WHEAT, F_WHEAT, F_WHEAT,
                                         F_WHEAT, F_MEADOW, F_PASTURE, F_CROP, F_RAPE };
        f->kind = mix[h % 20];
    }
    f->along_u = (h >> 8) & 1;
    f->su = u - col_u[j][i];
    f->sw = w - row_w[j];
    e = fminf(fminf(u - col_u[j][i], col_u[j][i + 1] - u), fminf(w - row_w[j], row_w[j + 1] - w));
    f->edge = e;
}

/* is there a hedgerow along the field's nearest edge (most have one; a few gaps and gateways) */
static int hedged(const field_at *f, float x, float z)
{
    float c = cosf(ROT), s = sinf(ROT), u = x * c + z * s, w = -x * s + z * c;
    float du = fminf(u - col_u[f->row][f->col], col_u[f->row][f->col + 1] - u);
    float dw = fminf(w - row_w[f->row], row_w[f->row + 1] - w);
    if (dw <= du) {                     /* along the row's edge: hedged in runs, a gateway now and then */
        int seg = (int)floorf(u / 37.0f), side = (w - row_w[f->row]) < (row_w[f->row + 1] - w) ? f->row : f->row + 1;
        return hashf(711, (uint32_t)(side * 1013 + seg + 4000)) > 0.10f;
    }
    {
        int side = (u - col_u[f->row][f->col]) < (col_u[f->row][f->col + 1] - u) ? f->col : f->col + 1;
        return hashf(712, (uint32_t)(f->row * 1013 + side)) > 0.28f;
    }
}

/* ---- The woods and the farms' yards ---------------------------------------------------------------------- */
typedef struct wood { float x, z, r; } wood;
static const wood woods[] = {
    { -215, -275, 62 }, { 228, -285, 46 }, { 330, 128, 56 }, { -262, 236, 64 }, { 128, -232, 20 },
    { -330, -40, 40 }, { 190, 300, 44 }, { -90, 300, 30 },
};
#define NWOODS ((int)(sizeof woods / sizeof woods[0]))
typedef struct farm { float x, z, yaw; } farm;
static const farm farms[] = { { 100, -268, 0.25f }, { 262, 6, -0.4f } };
#define NFARMS 2

static float wood_in(float x, float z)  /* > 0 inside a wood, by how much (metres from its ragged edge) */
{
    int k;
    float best = -1e9f;
    for (k = 0; k < NWOODS; k++) {
        float dx = x - woods[k].x, dz = z - woods[k].z, d = sqrtf(dx * dx + dz * dz), a = atan2f(dz, dx);
        float r = woods[k].r * (0.82f + 0.18f * sinf(a * 3 + k) + 0.10f * sinf(a * 7 + 2 * k));
        if (r - d > best)
            best = r - d;
    }
    return best;
}

static int in_yard(float x, float z, int *which)
{
    int k;
    for (k = 0; k < NFARMS; k++) {
        float dx = x - farms[k].x, dz = z - farms[k].z, c = cosf(farms[k].yaw), s = sinf(farms[k].yaw);
        float a = dx * c + dz * s, b = -dx * s + dz * c;
        if (fabsf(a) < 30 && fabsf(b) < 22) {
            if (which)
                *which = k;
            return 1;
        }
    }
    return 0;
}

/* ---- The colours ---------------------------------------------------------------------------------------- */
static void col(float *o, uint32_t c, float k)
{
    rgb_f(c, o);
    o[0] *= k;
    o[1] *= k;
    o[2] *= k;
}

static void field_colour(const field_at *f, float *o)
{
    float s = f->along_u ? f->sw : f->su, t, n = hashf(721, f->id);
    switch (f->kind) {
    case F_PASTURE:                     /* mown stripes, light and dark */
        t = fmodf(s, 9.0f) < 4.5f ? 1.0f : 0.90f;
        col(o, rgb_mix(0x6CBA48u, 0x86C850u, n), t);
        break;
    case F_CROP:                        /* young crop in rows: green over earth */
        t = fmodf(s, 6.0f) < 3.6f ? 1.0f : 0.78f;
        col(o, rgb_mix(0x8ACD4Eu, 0x9AD648u, n), t);
        break;
    case F_PLOUGH:                      /* furrows */
        t = fmodf(s, 5.0f) < 2.6f ? 1.0f : 0.80f;
        col(o, rgb_mix(0xB07A52u, 0xC08A5Cu, n), t);
        break;
    case F_RAPE:
        t = fmodf(s, 24.0f) < 1.6f ? 0.86f : 1.0f;     /* tramlines */
        col(o, rgb_mix(0xFFE030u, 0xFFD22Au, n), t);
        break;
    case F_WHEAT:                       /* gold, tramlines, rows of bales on some */
        t = fmodf(s, 20.0f) < 1.6f ? 0.84f : 1.0f;
        col(o, rgb_mix(0xF2C860u, 0xEAB850u, n), t);
        if (hash32(f->id + 3) & 1) {
            float a = f->along_u ? f->su : f->sw;
            if (fmodf(s + 10.0f, 20.0f) < 2.4f && fmodf(a, 14.0f) < 2.4f)
                col(o, 0xC89038u, 0.86f);
        }
        break;
    default:                            /* a meadow: green with flowers */
        col(o, 0x78C450u, 1.0f);
        if (hashf(722, (uint32_t)((int)floorf(f->su / 3) * 977 + (int)floorf(f->sw / 3))) < 0.18f)
            col(o, 0xF0E8F0u, 1.0f);
        break;
    }
}

static void albedo1(float x, float z, float *o, int *water)
{
    float dr, dl, r = fmaxf(fabsf(x), fabsf(z)), wd;
    field_at f;
    int yard;
    *water = 0;
    lines_init();
    if (r <= 78 + RH + 0.01f) {         /* the ring road (its own texture) */
        v3(o, 1, 1, 1);
        return;
    }
    dr = line_dist(&river, x, z, NULL);
    if (dr < RIVER_HALF) {
        *water = 1;
        v3(o, 0.60f + 0.14f * (dr / RIVER_HALF), 0.74f + 0.08f * (dr / RIVER_HALF), 1.0f);
        return;
    }
    if (dr < RIVER_HALF + 3.0f) {       /* its banks: reeds and mud */
        col(o, 0x5E8A40u, 0.92f + 0.08f * (dr - RIVER_HALF) / 3.0f);
        return;
    }
    dl = fminf(line_dist(&laneN, x, z, NULL), line_dist(&laneE, x, z, NULL));
    if (dl < 2.2f) {
        col(o, 0xD6C29Cu, 1.0f - 0.10f * (fabsf(dl - 1.1f) < 0.35f));   /* gravel, a grassy middle */
        return;
    }
    if (dl < 3.4f) {
        col(o, 0x8CCC5Au, 1.0f);
        return;
    }
    if (in_yard(x, z, &yard)) {
        col(o, 0xC8B89Au, 0.96f + 0.04f * vnoise(x / 4, z / 4, 64, 731));
        return;
    }
    if (r < 78 + RH + 7.0f) {           /* the verge past the ring road */
        col(o, 0x7CC458u, 1.0f);
        return;
    }
    wd = wood_in(x, z);
    if (wd > 0) {                       /* the woods' floor, dark under the trees */
        col(o, 0x4A7A3Au, 0.9f + 0.1f * vnoise(x / 6, z / 6, 64, 732));
        return;
    }
    field_find(x, z, &f);
    if (f.edge < 1.7f && hedged(&f, x, z)) {
        col(o, 0x3C7034u, 0.92f + 0.08f * vnoise(x / 3, z / 3, 64, 733));
        return;
    }
    field_colour(&f, o);
    if (f.edge < 3.0f)                  /* a headland round each field: plain grass */
        col(o, 0x80C454u, 1.0f);
    if (wd > -6.0f) {                   /* grass at the woods' edge */
        float g[3];
        col(g, 0x5E9A48u, 1.0f);
        o[0] = lerpf(o[0], g[0], 0.6f), o[1] = lerpf(o[1], g[1], 0.6f), o[2] = lerpf(o[2], g[2], 0.6f);
    }
}

void land_albedo(float x, float z, float *rgb, int *water)
{
    /* four samples a texel (a metre or two across): no stripes alias */
    static const float o[4][2] = { { -0.25f, -0.25f }, { 0.25f, -0.25f }, { -0.25f, 0.25f }, { 0.25f, 0.25f } };
    float s[3], acc[3] = { 0, 0, 0 }, sc = fmaxf(fabsf(x), fabsf(z)) > EDGE ? 2.1f : 1.0f;
    int k, w, nw = 0;
    for (k = 0; k < 4; k++) {
        albedo1(x + o[k][0] * sc, z + o[k][1] * sc, s, &w);
        acc[0] += s[0] * 0.25f, acc[1] += s[1] * 0.25f, acc[2] += s[2] * 0.25f;
        nw += w;
    }
    memcpy(rgb, acc, 12);
    *water = nw >= 2;
}

/* ---- The cells ----------------------------------------------------------------------------------------------- */
static int S0, L0, F0;

int land_cell(float x, float z, int strip0, int land0, int far0)
{
    float r = fmaxf(fabsf(x), fabsf(z));
    if (r <= EDGE)
        return z < -78 ? strip0 : z > 78 ? strip0 + 2 : x > 78 ? strip0 + 1 : strip0 + 3;
    if (r <= LAND) {
        int i = (int)floorf((x + LAND) / (2 * LAND / 3)), j = (int)floorf((z + LAND) / (2 * LAND / 3)), k;
        i = i < 0 ? 0 : i > 2 ? 2 : i;
        j = j < 0 ? 0 : j > 2 ? 2 : j;
        k = j * 3 + i;
        return land0 + (k > 4 ? k - 1 : k);
    }
    {
        float a = atan2f(z, x);
        int q = (int)floorf((a + GT_PI) / (GT_PI / 2));
        return far0 + (q & 3);
    }
}

static int cell_at(float x, float z) { return land_cell(x, z, S0, L0, F0); }

static int new_ground_chart(int cell, float x0, float z0, float sx, float sz, int pw, int ph)
{
    float o[3], s[3] = { 1, 0, 0 }, t[3] = { 0, 0, 1 }, n[3] = { 0, 1, 0 };
    int ch;
    v3(o, x0, 0, z0);
    ch = chart_new(cell, o, s, t, n, sx, sz);
    charts[ch].ground = 1;
    charts[ch].land = 1;
    page_w[cell] = pw;
    page_h[cell] = ph;
    return ch;
}

/* ---- Buildings past the town: plain boxes, their walls one picture each ---------------------------------- */
static gbatch *props_at(float x, float z) { return gb_get(cell_at(x, z), GT_M_PROPS, GT_LOD_ALL); }

/* a box of a building from its middle (cx, cz) turned yaw, w along, d across, walls h high on ground y, a pitched
 * roof `rise` up along its length; walls from atlas rectangle `wall` (its long sides) and `end` (its ends) */
static void building(float cx, float cz, float yaw, float w, float d, float h, float rise, int wall, int end,
                     uint32_t wall_rgb, uint32_t roof_rgb)
{
    gbatch *b = props_at(cx, cz);
    float c = cosf(yaw), s = sinf(yaw), y = 1e9f, p[8][3], wu[4], eu[4], ru[4], gu[3][2];
    int k;
    for (k = 0; k < 4; k++) {           /* stand it on the lowest corner: no wall floats */
        float a = (k & 1 ? 0.5f : -0.5f) * w, bb = (k & 2 ? 0.5f : -0.5f) * d;
        y = fminf(y, land_mesh_h(cx + a * c - bb * s, cz + a * s + bb * c));
    }
    y -= 0.3f;
    props_uv(wall, wu);
    props_uv(end, eu);
    props_uv(PR_WHITE, ru);
    for (k = 0; k < 8; k++) {           /* 0..3 the foot (anticlockwise from above: -a -b, +a -b, +a +b, -a +b) */
        float a = (k == 1 || k == 2 || k == 5 || k == 6 ? 0.5f : -0.5f) * w, bb = ((k & 3) >= 2 ? 0.5f : -0.5f) * d;
        v3(p[k], cx + a * c - bb * s, y + (k >= 4 ? h + 0.3f : 0), cz + a * s + bb * c);
    }
    occ_begin(OCC_SOLID);
    gquad_r(b, p[1], p[0], p[4], p[5], wu, wall_rgb);  /* the -b side */
    gquad_r(b, p[3], p[2], p[6], p[7], wu, wall_rgb);  /* the +b side */
    gquad_r(b, p[0], p[3], p[7], p[4], eu, wall_rgb);  /* the -a end */
    gquad_r(b, p[2], p[1], p[5], p[6], eu, wall_rgb);  /* the +a end */
    {
        float ridge[2][3], e[4][3], over = 0.5f;
        for (k = 0; k < 2; k++) {
            float a = (k ? 0.5f : -0.5f) * w + (k ? over : -over) * 0.6f;
            v3(ridge[k], cx + a * c, y + h + 0.3f + rise, cz + a * s);
        }
        for (k = 0; k < 4; k++) {       /* the eaves, a little out */
            float a = (k == 1 || k == 2 ? 0.5f : -0.5f) * w + (k == 1 || k == 2 ? over : -over) * 0.6f;
            float bb = (k >= 2 ? 0.5f : -0.5f) * d + (k >= 2 ? over : -over);
            v3(e[k], cx + a * c - bb * s, y + h + 0.3f - 0.25f, cz + a * s + bb * c);
        }
        gquad_r(b, e[1], e[0], ridge[0], ridge[1], ru, roof_rgb);
        gquad_r(b, e[3], e[2], ridge[1], ridge[0], ru, roof_rgb);
        gu[0][0] = eu[0], gu[0][1] = eu[1];
        gu[1][0] = eu[2], gu[1][1] = eu[1];
        gu[2][0] = 0.5f * (eu[0] + eu[2]), gu[2][1] = eu[1];
        {                               /* the gables */
            float r0[3], g0[3], g1[3];
            v3(r0, cx - 0.5f * w * c, y + h + 0.3f + rise, cz - 0.5f * w * s);
            memcpy(g0, p[4], 12), memcpy(g1, p[7], 12);
            gtri3(b, g0, g1, r0, (const float (*)[2])gu, wall_rgb, -1);
            v3(r0, cx + 0.5f * w * c, y + h + 0.3f + rise, cz + 0.5f * w * s);
            memcpy(g0, p[5], 12), memcpy(g1, p[6], 12);
            gtri3(b, g1, g0, r0, (const float (*)[2])gu, wall_rgb, -1);
        }
    }
    occ_end();
}

static void silo(float x, float z, float r, float h, uint32_t rgb)
{
    gbatch *b = props_at(x, z);
    float c[3], uv[4], wu[4], y = land_mesh_h(x, z) - 0.3f;
    props_uv(PR_SILO, uv);
    props_uv(PR_WHITE, wu);
    v3(c, x, 0, z);
    occ_begin(OCC_SOLID);
    g_prism(b, c, r, y, y + h, 8, 0.2f, rgb, uv, 0);
    g_cone(b, c, r * 1.06f, y + h, y + h + r * 0.9f, 8, 0.2f, rgb_scale(rgb, 0.92f), wu, 0);
    occ_end();
}

static void farm_build(int k)
{
    const farm *f = &farms[k];
    float c = cosf(f->yaw), s = sinf(f->yaw);
#define AT(a, b) f->x + (a) * c - (b) * s, f->z + (a) * s + (b) * c
    building(AT(-10, -6), f->yaw, 10, 7, 5.2f, 3.6f, PR_FARM_WIN, PR_FARM_DOOR, 0xFFF4E2u, 0xC8503Cu);   /* the house */
    building(AT(10, 4), f->yaw + GT_PI / 2, 18, 11, 6.0f, 4.6f, PR_BARN, PR_BARN_DOOR, 0xFFFFFFu, 0x6E7480u);
    silo(AT(20, -9), 2.6f, 12.0f, 0xE8ECF0u);
    if (k == 1)
        silo(AT(25, -5), 2.2f, 10.0f, 0xD8DCE6u);
    building(AT(-6, 14), f->yaw, 12, 6, 3.2f, 2.2f, PR_BOARDS, PR_BOARDS, 0xD8B88Cu, 0x8A6A52u);    /* a shed */
#undef AT
}

/* the windmill: a white tower, a dark cap; its sails the test's (gt_head.mill) */
static void windmill(float *hub)
{
    float x = MILL_X, z = MILL_Z, y = land_mesh_h(x, z) - 0.4f, c[3], uv[4], wu[4], r[3];
    gbatch *b = props_at(x, z);
    props_uv(PR_BOARDS, uv);
    props_uv(PR_WHITE, wu);
    v3(c, x, 0, z);
    occ_begin(OCC_SOLID);
    g_frustum(b, c, 3.6f, 2.3f, y, y + 13.5f, 8, 0.0f, 0xFFFFFFu, uv, 0);
    g_frustum(b, c, 3.0f, 2.9f, y + 13.5f, y + 13.9f, 8, 0.0f, 0x5A4A44u, wu, 0);    /* the gallery's rim */
    v3(c, x, y + 13.9f, z);
    v3(r, 2.5f, 2.6f, 2.5f);
    g_dome(b, c, r, 8, 2, 0x4A4E5Cu, wu);
    occ_end();
    /* the hub on the cap's side facing the wind (south-west, towards the town) */
    v3(hub, x - 2.2f * 0.7071f, y + 14.6f, z + 2.2f * 0.7071f);
}

/* the hump-backed bridge where the north lane crosses the river */
static void bridge(void)
{
    float along, bx, bz, dx = 0, dz = 0, l, half = 12.0f, wdt = 2.6f;
    gbatch *b;
    float su[4], wu[4];
    int k, sgn;
    lines_init();
    /* where the lane crosses: its nearest point to the river */
    {
        int i, best = 0;
        float bd = 1e9f;
        for (i = 0; i < laneN.n; i++) {
            float d = line_dist(&river, laneN.p[i][0], laneN.p[i][1], &along);
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
        bx = laneN.p[best][0], bz = laneN.p[best][1];
        dx = laneN.p[best + 1][0] - laneN.p[best > 0 ? best - 1 : 0][0];
        dz = laneN.p[best + 1][1] - laneN.p[best > 0 ? best - 1 : 0][1];
        l = sqrtf(dx * dx + dz * dz);
        dx /= l, dz /= l;
    }
    b = props_at(bx, bz);
    props_uv(PR_STONE, su);
    props_uv(PR_WHITE, wu);
    occ_begin(OCC_SOLID);
    for (k = 0; k < 4; k++) {           /* the deck in four pieces over the hump, then the parapets */
        float t0 = -1 + k * 0.5f, t1 = t0 + 0.5f, y0 = 1.6f * (1 - t0 * t0) + 0.1f, y1 = 1.6f * (1 - t1 * t1) + 0.1f;
        float a[3], bb[3], cc[3], d[3];
        float x0 = bx + dx * half * t0, z0 = bz + dz * half * t0, x1 = bx + dx * half * t1, z1 = bz + dz * half * t1;
        v3(a, x0 + dz * wdt, y0, z0 - dx * wdt);
        v3(bb, x0 - dz * wdt, y0, z0 + dx * wdt);
        v3(cc, x1 - dz * wdt, y1, z1 + dx * wdt);
        v3(d, x1 + dz * wdt, y1, z1 - dx * wdt);
        gquad_r(b, a, bb, cc, d, wu, 0xC8BCA4u);
        for (sgn = -1; sgn <= 1; sgn += 2) {
            float o0[3], o1[3], t0p[3], t1p[3], i0[3], i1[3], f0[3], f1[3];
            float ox = -dz * sgn * wdt, oz = dx * sgn * wdt;      /* the parapet's outer face, its top */
            v3(o0, x0 + ox * 1.12f, y0 - 2.6f, z0 + oz * 1.12f);
            v3(o1, x1 + ox * 1.12f, y1 - 2.6f, z1 + oz * 1.12f);
            v3(t0p, x0 + ox * 1.12f, y0 + 0.8f, z0 + oz * 1.12f);
            v3(t1p, x1 + ox * 1.12f, y1 + 0.8f, z1 + oz * 1.12f);
            v3(i0, x0 + ox * 0.95f, y0 + 0.8f, z0 + oz * 0.95f);
            v3(i1, x1 + ox * 0.95f, y1 + 0.8f, z1 + oz * 0.95f);
            v3(f0, x0 + ox * 0.95f, y0, z0 + oz * 0.95f);
            v3(f1, x1 + ox * 0.95f, y1, z1 + oz * 0.95f);
            if (sgn > 0) {
                gquad_r(b, o0, o1, t1p, t0p, su, 0xFFFFFFu);
                gquad_r(b, t0p, t1p, i1, i0, su, 0xFFFFFFu);
                gquad_r(b, i0, i1, f1, f0, su, 0xEEEEEEu);
            } else {
                gquad_r(b, o1, o0, t0p, t1p, su, 0xFFFFFFu);
                gquad_r(b, t1p, t0p, i0, i1, su, 0xFFFFFFu);
                gquad_r(b, i1, i0, f0, f1, su, 0xEEEEEEu);
            }
        }
    }
    occ_end();
}

/* ---- Trees past the town: billboards, the woods' and along the hedgerows ---------------------------------- */
static const uint32_t greens[6] = { 0x7CD452u, 0x6AC862u, 0x98DA4Au, 0x5EBC70u, 0xAADC52u, 0x70CC7Au };

static void country_tree(float x, float z, float size, uint32_t seed)
{
    gt_inst *in;
    int kind = hash32(seed) % 5 < 2 ? GT_IN_OAK : hash32(seed) % 5 < 4 ? GT_IN_LOLLY : GT_IN_CONE;
    uint32_t tint = greens[hash32(seed + 1) % 6];
    if (kind == GT_IN_CONE)
        tint = rgb_scale(0x4EA866u, 0.9f + 0.2f * hashf(seed, 3));
    in = inst_add(kind, x, land_mesh_h(x, z), z, size, tint);
    in->flags = GT_INF_FAR;
    inst_occluder(in);
}

static void country_trees(void)
{
    int k, i;
    rng r;
    r.s = 31337;
    for (k = 0; k < NWOODS; k++) {      /* the woods: a tree every 16 m or so, jittered */
        const wood *w = &woods[k];
        float step = 15.0f, x, z;
        for (z = w->z - w->r; z <= w->z + w->r; z += step)
            for (x = w->x - w->r; x <= w->x + w->r; x += step) {
                float jx = x + rng_range(&r, -6, 6), jz = z + rng_range(&r, -6, 6);
                if (wood_in(jx, jz) < 3.0f || line_dist(&river, jx, jz, NULL) < RIVER_HALF + 4)
                    continue;
                country_tree(jx, jz, rng_range(&r, 1.7f, 2.4f), (uint32_t)(k * 1000 + (int)x * 7 + (int)z));
            }
    }
    /* along the hedgerows: walk a lattice and plant where a hedge is, now and then */
    for (i = 0; i < 1600; i++) {
        float x = rng_range(&r, -LAND + 10, LAND - 10), z = rng_range(&r, -LAND + 10, LAND - 10), rgb[3];
        field_at f;
        int w;
        if (fmaxf(fabsf(x), fabsf(z)) < 78 + RH + 12)
            continue;
        albedo1(x, z, rgb, &w);
        field_find(x, z, &f);
        if (w || f.edge > 1.2f || !hedged(&f, x, z) || wood_in(x, z) > -4 || in_yard(x, z, NULL) ||
            line_dist(&laneN, x, z, NULL) < 5 || line_dist(&laneE, x, z, NULL) < 5 ||
            line_dist(&river, x, z, NULL) < RIVER_HALF + 3)
            continue;
        if (rng_f(&r) < 0.45f)
            country_tree(x, z, rng_range(&r, 1.4f, 2.1f), (uint32_t)(i * 13 + 77));
    }
    /* a line of trees along the river now and then */
    for (i = 0; i < river.n; i += 3) {
        float x = river.p[i][0], z = river.p[i][1], dx, dz, l;
        int j = i + 1 < river.n ? i + 1 : i - 1;
        if (fmaxf(fabsf(x), fabsf(z)) > LAND - 10 || hashf(741, (uint32_t)i) < 0.45f)
            continue;
        dx = river.p[j][0] - x, dz = river.p[j][1] - z;
        l = sqrtf(dx * dx + dz * dz);
        dx /= l, dz /= l;
        {
            float sgn = (hash32((uint32_t)i) & 1) ? 1.0f : -1.0f, tx = x - dz * sgn * (RIVER_HALF + 5), tz = z + dx * sgn * (RIVER_HALF + 5);
            if (line_dist(&laneN, tx, tz, NULL) > 8)
                country_tree(tx, tz, 1.6f + 0.5f * hashf(742, (uint32_t)i), (uint32_t)(i * 31 + 5));
        }
    }
}

/* ---- The ground ------------------------------------------------------------------------------------------- */
static void strip_ground(void)
{
    /* each strip a few rectangles (the ring road's outer half is the town's), the farmland's colours in the page */
    static const float strip[4][4] = { { -EDGE, -EDGE, EDGE, -78 - RH }, { 78 + RH, -78 - RH, EDGE, 78 + RH },
                                       { -EDGE, 78 + RH, EDGE, EDGE }, { -EDGE, -78 - RH, -78 - RH, 78 + RH } };
    static const float pg[4][4] = { { -EDGE, -EDGE, 2 * EDGE, EDGE - 78 }, { 78, -78, EDGE - 78, 156 },
                                    { -EDGE, 78, 2 * EDGE, EDGE - 78 }, { -EDGE, -78, EDGE - 78, 156 } };
    int k, ch;
    for (k = 0; k < 4; k++) {
        int cell = S0 + k;
        gbatch *b = gb_get(cell, GT_M_FIELD, GT_LOD_ALL);
        const float *q = strip[k];
        float p[4][3], uv[4][2];
        int n, i, j;
        ch = new_ground_chart(cell, pg[k][0], pg[k][1], pg[k][2], pg[k][3], pg[k][2] > pg[k][3] ? 256 : 64,
                              pg[k][2] > pg[k][3] ? 64 : 256);
        (void)ch;
        /* in pieces 16 m or so: the lines across meet the farmland's grid without cracks */
        n = (int)ceilf((q[2] - q[0]) / GS);
        for (i = 0; i < n; i++) {
            int m = (int)ceilf((q[3] - q[1]) / GS);
            for (j = 0; j < m; j++) {
                float x0 = q[0] + (q[2] - q[0]) * i / n, x1 = q[0] + (q[2] - q[0]) * (i + 1) / n;
                float z0 = q[1] + (q[3] - q[1]) * j / m, z1 = q[1] + (q[3] - q[1]) * (j + 1) / m;
                int c;
                v3(p[0], x0, 0, z0);
                v3(p[1], x0, 0, z1);
                v3(p[2], x1, 0, z1);
                v3(p[3], x1, 0, z0);
                for (c = 0; c < 4; c++)
                    uv[c][0] = p[c][0] / 8.0f, uv[c][1] = p[c][2] / 8.0f;
                gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
            }
        }
    }
}

static void land_ground(void)
{
    int ci, i, j;
    for (ci = 0; ci < 9; ci++) {
        int cx = ci % 3, cz = ci / 3, cell, ch, vid[9][9];
        float x0 = -LAND + cx * (2 * LAND / 3), z0 = -LAND + cz * (2 * LAND / 3);
        gbatch *b;
        if (ci == 4)
            continue;
        cell = L0 + (ci > 4 ? ci - 1 : ci);
        ch = new_ground_chart(cell, x0, z0, 2 * LAND / 3, 2 * LAND / 3, 128, 128);
        b = gb_get(cell, GT_M_FIELD, GT_LOD_ALL);
        for (j = 0; j <= 8; j++)
            for (i = 0; i <= 8; i++) {
                int gi = cx * 8 + i, gj = cz * 8 + j;
                float x = -LAND + gi * GS, z = -LAND + gj * GS, p[3], n[3], d = 4.0f;
                v3(p, x, grid_h[gj][gi], z);
                v3(n, land_h(x - d, z) - land_h(x + d, z), 2 * d, land_h(x, z - d) - land_h(x, z + d));
                norm3(n);
                vid[j][i] = gv(b, p, n, 0xFFFFFFu, x / 8.0f, z / 8.0f);
                b->v[vid[j][i]].chart = ch;
            }
        for (j = 0; j < 8; j++)
            for (i = 0; i < 8; i++) {
                gtri(b, vid[j][i], vid[j + 1][i], vid[j + 1][i + 1]);
                gtri(b, vid[j][i], vid[j + 1][i + 1], vid[j][i + 1]);
            }
    }
}

/* the hazy land past the farmland: a coarse ring, its colours the farmland's blurred, lit by gtbake */
static void far_ground(void)
{
    static const float R[] = { LAND, 520, 680, 900 };
    const int nr = 4;
    int q, r, i;
    for (q = 0; q < 4; q++) {           /* each side of the square ring: its trapezoid in rows */
        for (r = 0; r + 1 < nr; r++) {
            int segs = r == 0 ? 12 : 6;
            for (i = 0; i < segs; i++) {
                float t0 = -1 + 2.0f * i / segs, t1 = -1 + 2.0f * (i + 1) / segs, p[4][3], uv[4][2], nn[4][3];
                uint32_t c[4];
                int k, vi[4];
                gbatch *b;
                for (k = 0; k < 4; k++) {
                    float rr = R[r + (k == 1 || k == 2)], t = k >= 2 ? t1 : t0, a = rr * t, x, z, alb[3], d = 6;
                    int w;
                    switch (q) {
                    case 0: x = a, z = -rr; break;
                    case 1: x = rr, z = a; break;
                    case 2: x = -a, z = rr; break;
                    default: x = -rr, z = -a; break;
                    }
                    v3(p[k], x, land_h(x, z), z);
                    v3(nn[k], land_h(x - d, z) - land_h(x + d, z), 2 * d, land_h(x, z - d) - land_h(x, z + d));
                    norm3(nn[k]);
                    land_albedo(x, z, alb, &w);
                    {               /* blurred: the fields' mean with a little of this one */
                        float m[3] = { 0.66f, 0.76f, 0.40f };
                        int j;
                        for (j = 0; j < 3; j++)
                            alb[j] = lerpf(m[j], alb[j], 0.35f);
                    }
                    c[k] = (uint32_t)(clampf(alb[0], 0, 1) * 255) << 16 | (uint32_t)(clampf(alb[1], 0, 1) * 255) << 8 |
                           (uint32_t)(clampf(alb[2], 0, 1) * 255);
                    uv[k][0] = x / 8.0f, uv[k][1] = z / 8.0f;
                }
                b = gb_get(F0 + q, GT_M_FAR, GT_LOD_ALL);
                /* outward rows: wound to face up */
                for (k = 0; k < 4; k++)
                    vi[k] = gv(b, p[k], nn[k], c[k], uv[k][0], uv[k][1]);
                gtri(b, vi[0], vi[2], vi[1]);
                gtri(b, vi[0], vi[3], vi[2]);
            }
        }
    }
}

void land_build(int strip0, int land0, int far0)
{
    float hub[3];
    int k;
    S0 = strip0, L0 = land0, F0 = far0;
    lines_init();
    grid_init();
    fields_init();
    strip_ground();
    land_ground();
    far_ground();
    for (k = 0; k < NFARMS; k++)
        farm_build(k);
    windmill(hub);
    memcpy(land_mill, hub, 12);
    land_mill[3] = 0.75f * GT_PI;       /* the sails face south-west (their axis, the model's x, that way) */
    bridge();
    country_trees();
}
