/* towngen.c - GTOWN's content (src/glbench/gtown.h, docs/tests.md): a toy town at golden-hour dusk, made and lit
 * on the host and written to GTOWN.PAK. Ours, CC0; deterministic (the same bytes every run).
 *
 *   towngen OUT.PAK
 *
 * The town: streets on a grid round a cobbled square with a fountain; the church north of it, its clock tower
 * facing the square; shops with striped awnings and signs on the square's other three sides; houses with
 * pitched roofs, chimneys, front gardens and picket fences or hedges; lollipop and cone trees; lamps; a ring
 * road, fields and far hills under a sunset sky. Then the toy cars and the bus the test drives. Each cell of the
 * plan (5 x 5 of GT_PITCH) holds its own batches and lightmap page. */
#include "gt.h"
#include "dgk/base.h"
#include "pakw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The cells: the 3 x 3 blocks (each with its half of the streets round it), four strips of land round the ring
 * road (north, east, south, west), four quarters of the land past them, the sky. The first PAGED have lightmaps. */
#define INNER 9
#define STRIP0 9
#define FAR0 13
#define SKY 17
#define ALLCELLS 18
#define PAGED 13
#define MODEL0 1000                     /* the vehicles' batches: cell MODEL0 + GT_MOD_* */
#define KERB GT_KERB
#define RH GT_ROAD_HALF
#define SH GT_STREET_HALF
#define LINES 4
static const float CL[LINES] = { -78.0f, -26.0f, 26.0f, 78.0f };   /* the streets' centre lines */

extern float (*bake_ground_h)(float x, float z);
static rng R;
static int ground_chart[PAGED];
#define EDGE 130.0f                     /* the strips' outer edge */

static int cell_of(float x, float z)
{
    if (fabsf(x) <= 78 && fabsf(z) <= 78) {
        int i = (int)floorf((x + 78) / GT_PITCH), j = (int)floorf((z + 78) / GT_PITCH);
        i = i < 0 ? 0 : i > 2 ? 2 : i;
        j = j < 0 ? 0 : j > 2 ? 2 : j;
        return j * 3 + i;
    }
    if (fabsf(x) <= EDGE && fabsf(z) <= EDGE)
        return z < -78 ? STRIP0 : z > 78 ? STRIP0 + 2 : x > 78 ? STRIP0 + 1 : STRIP0 + 3;
    {
        float a = atan2f(z, x);         /* the land past the town: a quarter */
        int q = (int)floorf((a + GT_PI) / (GT_PI / 2));
        return FAR0 + (q & 3);
    }
}

/* the plan's ground: the carriageways at 0, the town's pavements and blocks a kerb higher, the land outside 0 */
static int on_road(float x, float z)
{
    int k;
    for (k = 0; k < LINES; k++) {
        if (fabsf(z - CL[k]) <= RH && fabsf(x) <= 78 + RH)
            return 1;
        if (fabsf(x - CL[k]) <= RH && fabsf(z) <= 78 + RH)
            return 1;
    }
    return 0;
}
static float ground_h(float x, float z)
{
    if (on_road(x, z) || fabsf(x) > 78 + RH || fabsf(z) > 78 + RH)
        return 0.0f;
    return KERB;
}

/* ---- Rectangles ------------------------------------------------------------------------------------------- */
typedef struct rc { float x0, z0, x1, z1; } rc;
#define MAXR 256
/* r minus s: up to four pieces appended to out */
static int rc_sub(rc r, rc s, rc *out)
{
    int n = 0;
    if (s.x1 <= r.x0 || s.x0 >= r.x1 || s.z1 <= r.z0 || s.z0 >= r.z1) {
        out[n++] = r;
        return n;
    }
    if (s.z0 > r.z0) { out[n] = r; out[n].z1 = s.z0; n++; }
    if (s.z1 < r.z1) { out[n] = r; out[n].z0 = s.z1; n++; }
    {
        float z0 = fmaxf(r.z0, s.z0), z1 = fminf(r.z1, s.z1);
        if (s.x0 > r.x0) { out[n].x0 = r.x0; out[n].x1 = s.x0; out[n].z0 = z0; out[n].z1 = z1; n++; }
        if (s.x1 < r.x1) { out[n].x0 = s.x1; out[n].x1 = r.x1; out[n].z0 = z0; out[n].z1 = z1; n++; }
    }
    return n;
}
/* r minus every hole: the pieces */
static int rc_minus(rc r, const rc *holes, int nh, rc *out)
{
    rc a[MAXR], b[MAXR];
    int na = 1, nb, i, k;
    a[0] = r;
    for (k = 0; k < nh; k++) {
        nb = 0;
        for (i = 0; i < na && nb < MAXR - 4; i++)
            nb += rc_sub(a[i], holes[k], b + nb);
        memcpy(a, b, (size_t)nb * sizeof *b);
        na = nb;
    }
    for (i = 0; i < na; i++)
        out[i] = a[i];
    return na;
}

/* ---- The ground ------------------------------------------------------------------------------------------- */
enum { UV_PLANAR, UV_ROAD_X, UV_ROAD_Z, UV_PLAIN };
/* A flat piece of ground at height y with its uv (planar at `tile` metres; the road's across its street, centre
 * line c) and the cell's ground chart. */
static void ground_rect(int mat, rc r, float y, int uvmode, float tile, float c, uint32_t tint)
{
    int cell = cell_of(0.5f * (r.x0 + r.x1), 0.5f * (r.z0 + r.z1));
    gbatch *b = gb_get(cell, mat, GT_LOD_ALL);
    float p[4][3], uv[4][2];
    int k;
    if (r.x1 - r.x0 < 1e-3f || r.z1 - r.z0 < 1e-3f)
        return;
    v3(p[0], r.x0, y, r.z0);
    v3(p[1], r.x0, y, r.z1);
    v3(p[2], r.x1, y, r.z1);
    v3(p[3], r.x1, y, r.z0);
    for (k = 0; k < 4; k++) {
        float x = p[k][0], z = p[k][2];
        switch (uvmode) {
        case UV_ROAD_X: uv[k][0] = (z - (c - RH)) / (2 * RH); uv[k][1] = x / (2 * RH); break;
        case UV_ROAD_Z: uv[k][0] = (x - (c - RH)) / (2 * RH); uv[k][1] = z / (2 * RH); break;
        case UV_PLAIN: uv[k][0] = 0.16f + 0.18f * (fmodf(x + 700.0f, 7.0f) / 7.0f); uv[k][1] = z / 7.0f; break;
        default: uv[k][0] = x / tile; uv[k][1] = z / tile; break;
        }
    }
    gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, tint, cell < PAGED ? ground_chart[cell] : -1);
}

/* the kerb's face along (x0, z0) to (x1, z1), facing the road on its left as seen from above walking it */
static void kerb_face(float x0, float z0, float x1, float z1)
{
    int cell = cell_of(0.5f * (x0 + x1), 0.5f * (z0 + z1));
    gbatch *b = gb_get(cell, GT_M_PAVE, GT_LOD_ALL);
    float p[4][3], len = sqrtf((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
    const float uv[4][2] = { { 0, 0.06f }, { len / 2, 0.06f }, { len / 2, 0 }, { 0, 0 } };
    v3(p[0], x1, 0, z1);
    v3(p[1], x0, 0, z0);
    v3(p[2], x0, KERB, z0);
    v3(p[3], x1, KERB, z1);
    gquad(b, p[0], p[1], p[2], p[3], uv, 0xFFFFFFu, ground_chart[cell]);
}

static void build_roads(void)
{
    int a, k, s;
    /* street pieces between junctions, each half on its side of the centre line (a cell each) */
    for (a = 0; a < 2; a++)                     /* a 0: streets along x (at z = CL[k]); 1: along z */
        for (k = 0; k < LINES; k++)
            for (s = 0; s < LINES - 1; s++) {
                float lo = CL[s] + RH, hi = CL[s + 1] - RH, c = CL[k];
                int ring = k == 0 || k == LINES - 1, h;
                for (h = 0; h < 2; h++) {        /* h 0: the half below the centre line, 1 above */
                    float q0 = h ? c : c - RH, q1 = h ? c + RH : c;
                    int outer = ring && ((k == 0) == (h == 0));
                    float l0 = lo, l1 = hi;
                    rc r;
                    /* the ring road's outer half runs on past the T-junctions (no street leaves it there) */
                    if (outer) {
                        l0 = s == 0 ? CL[0] + RH : CL[s];
                        l1 = s == LINES - 2 ? CL[LINES - 1] - RH : CL[s + 1];
                    }
                    if (a == 0) { r.x0 = l0; r.x1 = l1; r.z0 = q0; r.z1 = q1; }
                    else { r.z0 = l0; r.z1 = l1; r.x0 = q0; r.x1 = q1; }
                    ground_rect(GT_M_ROAD, r, 0, a ? UV_ROAD_Z : UV_ROAD_X, 0, c, 0xFFFFFFu);
                }
            }
    /* junctions: plain asphalt, a quarter a cell; at the ring's T-junctions only the inner half */
    for (a = 0; a < LINES; a++)
        for (k = 0; k < LINES; k++) {
            float X = CL[a], Z = CL[k];
            int q;
            for (q = 0; q < 4; q++) {
                rc r;
                r.x0 = q & 1 ? X : X - RH;
                r.x1 = q & 1 ? X + RH : X;
                r.z0 = q & 2 ? Z : Z - RH;
                r.z1 = q & 2 ? Z + RH : Z;
                /* outside the town at a T-junction: that's the ring's outer half, laid above */
                if ((a == 0 && !(q & 1) && k > 0 && k < LINES - 1) || (a == LINES - 1 && (q & 1) && k > 0 && k < LINES - 1) ||
                    (k == 0 && !(q & 2) && a > 0 && a < LINES - 1) || (k == LINES - 1 && (q & 2) && a > 0 && a < LINES - 1))
                    continue;
                ground_rect(GT_M_ROAD, r, 0, UV_PLAIN, 0, 0, 0xFFFFFFu);
            }
        }
}

/* ---- Props: the vertex-lit things ------------------------------------------------------------------------- */
static gbatch *props(float x, float z, int lod) { return gb_get(cell_of(x, z), GT_M_PROPS, lod); }

static void lollipop(float x, float z, float size, uint32_t tint, uint32_t seed)
{
    float bark[4], leaves[4], c[3], r[3], y = ground_h(x, z);
    int lod;
    props_uv(PR_BARK, bark);
    props_uv(PR_LEAVES, leaves);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        if (lod == GT_LOD_NEAR)
            occ_begin(OCC_SOFT);        /* (the far tree casts nothing: the near one did) */
        v3(c, x, 0, z);
        g_prism(b, c, 0.16f * size, y, y + 1.9f * size, lod == GT_LOD_NEAR ? 4 : 2, 0.3f, 0x9A7A5Au, bark, 0);
        v3(c, x, y + 2.9f * size, z);
        v3(r, 1.45f * size, 1.55f * size, 1.45f * size);
        g_blob(b, c, r, lod == GT_LOD_NEAR ? 8 : 5, lod == GT_LOD_NEAR ? 4 : 2, tint, leaves, seed, 0.14f);
        occ_end();
    }
}

static void cone_tree(float x, float z, float size, uint32_t tint, uint32_t seed)
{
    float bark[4], leaves[4], c[3], y = ground_h(x, z);
    int lod;
    (void)seed;
    props_uv(PR_BARK, bark);
    props_uv(PR_LEAVES, leaves);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        int n = lod == GT_LOD_NEAR ? 7 : 5;
        if (lod == GT_LOD_NEAR)
            occ_begin(OCC_SOFT);
        v3(c, x, 0, z);
        g_prism(b, c, 0.14f * size, y, y + 1.0f * size, lod == GT_LOD_NEAR ? 3 : 2, 0.2f, 0x9A7A5Au, bark, 0);
        g_cone(b, c, 1.30f * size, y + 0.8f * size, y + 3.6f * size, n, 0.1f, tint, leaves, lod == GT_LOD_NEAR);
        g_cone(b, c, 0.95f * size, y + 2.5f * size, y + 5.0f * size, n, 0.5f, rgb_scale(tint, 1.08f), leaves, 0);
        occ_end();
    }
}

static const uint32_t greens[6] = { 0x6CC04Au, 0x58B050u, 0x86C640u, 0x4CA65Cu, 0x9ACC48u, 0x5EB86Au };

static void any_tree(float x, float z, float size, uint32_t seed)
{
    if (hash32(seed) % 3 == 0)
        cone_tree(x, z, size * 0.95f, rgb_scale(greens[hash32(seed + 1) % 6], 0.82f), seed);
    else
        lollipop(x, z, size, greens[hash32(seed + 2) % 6], seed);
}

static gt_lamp lamps_out[64];
static int nlamps_out;

static void lamp(float x, float z)
{
    float metal[4], lantern[4], c[3], y = ground_h(x, z), top = y + 3.9f;
    int lod;
    gt_lamp *l;
    props_uv(PR_METAL, metal);
    props_uv(PR_LANTERN, lantern);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        int base;
        v3(c, x, 0, z);
        g_prism(b, c, lod == GT_LOD_NEAR ? 0.08f : 0.10f, y, top, lod == GT_LOD_NEAR ? 4 : 3, GT_PI / 4, 0x2E5A4Eu,
                metal, 0);
        base = b->nv;
        g_prism(b, c, 0.22f, top, top + 0.5f, 4, GT_PI / 4, 0xFFF0C0u, lantern, 0);
        for (; base < b->nv; base++)
            b->v[base].alpha = 254;     /* the glass glows */
        if (lod == GT_LOD_NEAR)
            g_cone(b, c, 0.32f, top + 0.5f, top + 0.85f, 4, GT_PI / 4, 0x2E5A4Eu, metal, 1);
    }
    {
        l = &lamps_out[nlamps_out++];
        v3(l->pos, x, top + 0.25f, z);
        l->rgba[0] = 255, l->rgba[1] = 214, l->rgba[2] = 140, l->rgba[3] = 255;
        light_add(l->pos, NULL, 1.10f, 0.78f, 0.40f, 12.0f);
    }
}
/* a hedge from (x0, z0) to (x1, z1), lumpy, h high */
static void hedge(float x0, float z0, float x1, float z1, float h, float w, uint32_t tint, int flowers)
{
    float leaves[4], dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz), sx, sz, px_, pz;
    static const float prof[4][2] = { { 1, 0 }, { 0.62f, 1 }, { -0.62f, 1 }, { -1, 0 } };
    int seg = (int)ceilf(len / (flowers ? 1.6f : 9.0f)), i, k;
    gbatch *b = props(0.5f * (x0 + x1), 0.5f * (z0 + z1), GT_LOD_ALL);
    float y = ground_h(0.5f * (x0 + x1), 0.5f * (z0 + z1));
    props_uv(flowers ? PR_FLOWERS : PR_LEAVES, leaves);
    sx = dx / len, sz = dz / len;
    px_ = -sz, pz = sx;                  /* across, to the right of the way */
    occ_begin(OCC_SOFT);
    for (k = 0; k < 3; k++)
        for (i = 0; i < seg; i++) {
            float t0 = (float)i / seg, t1 = (float)(i + 1) / seg, p[4][3], uv[4][2];
            float l0 = 1 + 0.12f * (hashf((uint32_t)(x0 * 7 + z0), (uint32_t)i) - 0.5f);
            float l1 = 1 + 0.12f * (hashf((uint32_t)(x0 * 7 + z0), (uint32_t)i + 1) - 0.5f);
            int j;
            for (j = 0; j < 4; j++) {
                float t = (j == 0 || j == 3) ? t0 : t1, l = (j == 0 || j == 3) ? l0 : l1;
                const float *pp = prof[(j == 0 || j == 1) ? k : k + 1];
                p[j][0] = x0 + dx * t - px_ * pp[0] * w * 0.5f;
                p[j][1] = y + pp[1] * h * l;
                p[j][2] = z0 + dz * t - pz * pp[0] * w * 0.5f;
                uv[j][0] = lerpf(leaves[0], leaves[2], fmodf(t * len / 3.0f, 1.0f) * 0.0f + (j == 1 || j == 2));
                uv[j][1] = lerpf(leaves[1], leaves[3], 0.5f - 0.5f * pp[1] + 0.25f * (k & 1));
                if (!flowers)
                    uv[j][0] = lerpf(leaves[0], leaves[2], 0.5f * (float)(j == 1 || j == 2) + 0.25f * (i & 1));
            }
            /* (anticlockwise seen from outside: the way runs to the right of someone on the hedge's left) */
            gquad(b, p[1], p[0], p[3], p[2], (const float (*)[2])(float[4][2]){ { uv[1][0], uv[1][1] }, { uv[0][0], uv[0][1] },
                  { uv[3][0], uv[3][1] }, { uv[2][0], uv[2][1] } }, tint, -1);
        }
    for (k = 0; k < 2; k++) {           /* the ends */
        float ex = k ? x1 : x0, ez = k ? z1 : z0, pts[4][3], uv[3][2];
        int j;
        for (j = 0; j < 4; j++)
            v3(pts[j], ex - px_ * prof[j][0] * w * 0.5f, y + prof[j][1] * h, ez - pz * prof[j][0] * w * 0.5f);
        for (j = 1; j < 3; j++) {
            uv[0][0] = leaves[0], uv[0][1] = leaves[3];
            uv[1][0] = leaves[2], uv[1][1] = leaves[3];
            uv[2][0] = 0.5f * (leaves[0] + leaves[2]), uv[2][1] = leaves[1];
            if (k)
                gtri3(b, pts[0], pts[j], pts[j + 1], (const float (*)[2])uv, tint, -1);
            else
                gtri3(b, pts[0], pts[j + 1], pts[j], (const float (*)[2])uv, tint, -1);
        }
    }
    occ_end();
}

/* a picket fence along (x0, z0) to (x1, z1), both faces */
static void fence(float x0, float z0, float x1, float z1)
{
    float f[4], dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz);
    int seg = (int)ceilf(len / 4.0f), i, side;
    gbatch *b = props(0.5f * (x0 + x1), 0.5f * (z0 + z1), GT_LOD_ALL);
    float y = ground_h(0.5f * (x0 + x1), 0.5f * (z0 + z1));
    props_uv(PR_FENCE, f);
    for (i = 0; i < seg; i++) {
        float t0 = (float)i / seg, t1 = (float)(i + 1) / seg, w = (t1 - t0) * len / 4.0f, p[4][3];
        float uv[4][2] = { { f[0], f[3] }, { f[0] + (f[2] - f[0]) * w, f[3] }, { f[0] + (f[2] - f[0]) * w, f[1] },
                           { f[0], f[1] } };
        for (side = 0; side < 2; side++) {
            float a = side ? t1 : t0, c = side ? t0 : t1;
            v3(p[0], x0 + dx * a, y, z0 + dz * a);
            v3(p[1], x0 + dx * c, y, z0 + dz * c);
            v3(p[2], x0 + dx * c, y + 1.0f, z0 + dz * c);
            v3(p[3], x0 + dx * a, y + 1.0f, z0 + dz * a);
            gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
        }
    }
}

/* a bench at (x, z) facing dir (0 +z, 1 +x, 2 -z, 3 -x) */
static void bench(float x, float z, int dir)
{
    float wood[4], metal[4], lo[3], hi[3], y = ground_h(x, z);
    int k;
    gbatch *b = props(x, z, GT_LOD_ALL);
    /* in the bench's own frame (a along it, d its depth, facing +d), then turned */
    const float parts[4][6] = {
        { -0.85f, 0.42f, -0.22f, 0.85f, 0.50f, 0.22f },     /* the seat */
        { -0.85f, 0.55f, -0.28f, 0.85f, 0.92f, -0.20f },    /* the back */
        { -0.75f, 0.00f, -0.18f, -0.65f, 0.42f, 0.18f },    /* legs */
        { 0.65f, 0.00f, -0.18f, 0.75f, 0.42f, 0.18f },
    };
    props_uv(PR_WOOD, wood);
    props_uv(PR_METAL, metal);
    occ_begin(OCC_SOFT);
    for (k = 0; k < 4; k++) {
        const float *q = parts[k];
        if (dir == 0 || dir == 2) {
            float s = dir == 0 ? 1.0f : -1.0f;
            v3(lo, x + q[0], y + q[1], z + fminf(s * q[2], s * q[5]));
            v3(hi, x + q[3], y + q[4], z + fmaxf(s * q[2], s * q[5]));
        } else {
            float s = dir == 1 ? 1.0f : -1.0f;
            v3(lo, x + fminf(s * q[2], s * q[5]), y + q[1], z + q[0]);
            v3(hi, x + fmaxf(s * q[2], s * q[5]), y + q[4], z + q[3]);
        }
        if (k < 2)
            g_box(b, lo, hi, 8 | 16 | 32, 0xFFFFFFu, wood);
        else
            g_box(b, lo, hi, 16 | 32, 0x3A4A48u, metal);
    }
    occ_end();
}

/* ---- Buildings ---------------------------------------------------------------------------------------------- */
/* A gable triangle's uv: its cell's foot, as tall as keeps the wall's proportions (gtpaint.c paints the gables
 * there): base left, base right, apex. */
static void gable_uv(const float *cu, float len, float rise, float uv[3][2])
{
    float rh = clampf(64.0f * rise / len, 8.0f, 120.0f) / 256.0f;
    uv[0][0] = cu[0], uv[0][1] = cu[3];
    uv[1][0] = cu[2], uv[1][1] = cu[3];
    uv[2][0] = 0.5f * (cu[0] + cu[2]), uv[2][1] = cu[3] - rh;
}

/* A wall from a to b (seen from outside: a on the left), y0 up h, of n bays of atlas cells, its own chart; a gable
 * triangle on top `rise` high (0: none) from gable_cell; lit: the share of its windows lit. Returns the chart. */
static int wall(int mat, int atlas, const float *a, const float *b, float y0, float h, int n, const int *cells,
                float rise, int gable_cell, uint32_t tint, float lit, int house_cell)
{
    gbatch *bt = gb_get(house_cell, mat, GT_LOD_ALL);
    float s[3], t[3] = { 0, 1, 0 }, nn[3], o[3], len;
    int ch, k;
    v3(s, b[0] - a[0], 0, b[2] - a[2]);
    len = norm3(s);
    cross3(nn, s, t);
    v3(o, a[0], y0, a[2]);
    ch = chart_new(house_cell, o, s, t, nn, len, h + rise);
    for (k = 0; k < n; k++) {
        float u0 = len * k / n, u1 = len * (k + 1) / n, p[4][3], cu[4], uv[4][2];
        cell_win w[2];
        int nw, i;
        cell_uv(cells[k], cu);
        v3(p[0], a[0] + s[0] * u0, y0, a[2] + s[2] * u0);
        v3(p[1], a[0] + s[0] * u1, y0, a[2] + s[2] * u1);
        v3(p[2], a[0] + s[0] * u1, y0 + h, a[2] + s[2] * u1);
        v3(p[3], a[0] + s[0] * u0, y0 + h, a[2] + s[2] * u0);
        uv[0][0] = cu[0], uv[0][1] = cu[3];
        uv[1][0] = cu[2], uv[1][1] = cu[3];
        uv[2][0] = cu[2], uv[2][1] = cu[1];
        uv[3][0] = cu[0], uv[3][1] = cu[1];
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, tint, ch);
        nw = cell_windows(atlas, cells[k], w);
        for (i = 0; i < nw; i++) {
            int on = rng_f(&R) < lit;
            chart_window(ch, u0 + w[i].u0 * (u1 - u0), w[i].v0 * h, u0 + w[i].u1 * (u1 - u0), w[i].v1 * h, on,
                         w[i].ground);
        }
    }
    if (rise > 0) {
        gbatch *gb = gb_get(house_cell, GT_M_HOUSE, GT_LOD_ALL);
        float p[3][3], cu[4], uv[3][2];
        cell_win w[2];
        int nw, i;
        cell_uv(gable_cell, cu);
        v3(p[0], a[0], y0 + h, a[2]);
        v3(p[1], b[0], y0 + h, b[2]);
        v3(p[2], 0.5f * (a[0] + b[0]), y0 + h + rise, 0.5f * (a[2] + b[2]));
        gable_uv(cu, len, rise, uv);
        /* the gable's cell may be in the house atlas while the wall is civic: its own chart then */
        if (gb == bt)
            gtri3(gb, p[0], p[1], p[2], (const float (*)[2])uv, tint, ch);
        else {
            int c2 = chart_new(house_cell, p[0], s, t, nn, len, rise);
            float o2[3];
            v3(o2, a[0], y0 + h, a[2]);
            memcpy(charts[c2].o, o2, 12);
            gtri3(gb, p[0], p[1], p[2], (const float (*)[2])uv, tint, c2);
            ch = c2;
        }
        /* the plaster gable's round window (gtpaint.c's, at the same place) */
        (void)w;
        (void)nw;
        (void)i;
        if (gable_cell == HC_PLASTER_GABLE)
            chart_window(ch, 0.5f * len - 0.4f, (gb == bt ? h : 0) + 0.30f * rise, 0.5f * len + 0.4f,
                         (gb == bt ? h : 0) + 0.30f * rise + 0.8f, rng_f(&R) < lit * 0.6f, 0);
    }
    return ch;
}

/* A pitched roof over the box from (x0, z0) to (x1, z1) at eaves height y, the ridge along x (alongx) or z,
 * `rise` up, overhanging `over` at the eaves and `gover` at the gables; tinted; a fascia board (a prop) along
 * each eave. */
static void roof(int cell, float x0, float z0, float x1, float z1, float y, float rise, int alongx, float over,
                 float gover, uint32_t tint)
{
    gbatch *b = gb_get(cell, GT_M_ROOF, GT_LOD_ALL);
    gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
    float white[4];
    int side;
    props_uv(PR_WHITE, white);
    for (side = 0; side < 2; side++) {
        /* in a frame where the ridge runs along `l` and the slope falls along `d` */
        float l0, l1, dmid, dedge, p[4][3], uv[4][2], s[3], t[3], n[3], o[3], slope;
        int ch;
        if (alongx) {
            l0 = x0 - gover, l1 = x1 + gover, dmid = 0.5f * (z0 + z1), dedge = side ? z1 + over : z0 - over;
        } else {
            l0 = z0 - gover, l1 = z1 + gover, dmid = 0.5f * (x0 + x1), dedge = side ? x1 + over : x0 - over;
        }
        {
            float run = fabsf(dedge - dmid), drop = rise * (over / fabsf(dmid - (side ? (alongx ? z1 : x1) : (alongx ? z0 : x0))));
            float ye = y - drop, yr = y + rise;
            /* corners: eave-start, eave-end, ridge-end, ridge-start, anticlockwise from outside */
            if (alongx) {
                if (side) { v3(p[0], l0, ye, dedge); v3(p[1], l1, ye, dedge); v3(p[2], l1, yr, dmid); v3(p[3], l0, yr, dmid); }
                else { v3(p[0], l1, ye, dedge); v3(p[1], l0, ye, dedge); v3(p[2], l0, yr, dmid); v3(p[3], l1, yr, dmid); }
            } else {
                if (side) { v3(p[0], dedge, ye, l1); v3(p[1], dedge, ye, l0); v3(p[2], dmid, yr, l0); v3(p[3], dmid, yr, l1); }
                else { v3(p[0], dedge, ye, l0); v3(p[1], dedge, ye, l1); v3(p[2], dmid, yr, l1); v3(p[3], dmid, yr, l0); }
            }
            slope = sqrtf(run * run + (yr - ye) * (yr - ye));
            uv[0][0] = 0, uv[0][1] = slope / 2;
            uv[1][0] = (l1 - l0) / 2, uv[1][1] = slope / 2;
            uv[2][0] = (l1 - l0) / 2, uv[2][1] = 0;
            uv[3][0] = 0, uv[3][1] = 0;
            v3(s, p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]);
            norm3(s);
            v3(t, p[3][0] - p[0][0], p[3][1] - p[0][1], p[3][2] - p[0][2]);
            norm3(t);
            cross3(n, s, t);
            memcpy(o, p[0], 12);
            ch = chart_new(cell, o, s, t, n, l1 - l0, slope);
            gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, tint, ch);
            /* the fascia: a board along the eaves, the roof's colour darker */
            {
                float f[4][3], fu[4][2] = { { white[0], white[3] }, { white[2], white[3] }, { white[2], white[1] }, { white[0], white[1] } };
                memcpy(f[2], p[1], 12);
                memcpy(f[3], p[0], 12);
                memcpy(f[0], p[0], 12);
                memcpy(f[1], p[1], 12);
                f[0][1] -= 0.22f;
                f[1][1] -= 0.22f;
                gquad(pb, f[0], f[1], f[2], f[3], (const float (*)[2])fu, rgb_scale(tint, 0.62f), -1);
            }
        }
    }
}

static const uint32_t wall_tints[8] = { 0xFFF0CCu, 0xFFDCC4u, 0xFFD2DAu, 0xD4F2DAu, 0xD2E4FFu, 0xFFF4B4u,
                                        0xE8DAFFu, 0xFFFFFFu };
static const uint32_t roof_tints[7] = { 0xE0784Eu, 0xCC4A3Eu, 0x7E8CAEu, 0x62A06Cu, 0xA06E50u, 0x52A0A6u,
                                        0xA05E80u };

/* A house facing `facing` (0 +z, 1 +x, 2 -z, 3 -x) with its front's middle at (fx, fz) (on its front wall),
 * nb bays wide, 2 storeys. Returns the door's place along the front: metres from its middle to the right of
 * someone in front looking at it. */
static float house(float fx, float fz, int facing, int nb, int brick, uint32_t seed)
{
    const float W = 3.3f * nb, D = 7.8f, H = 6.6f, rise = 3.6f;
    float fdir[2], rdir[2], y = KERB, a[3], b[3], corners[4][2];
    int cell = cell_of(fx, fz), door = (int)(hash32(seed) % (uint32_t)nb), k;
    int front[3], back[3], side[3];
    uint32_t tint = brick ? 0xFFFFFFu : wall_tints[hash32(seed + 1) % 8], rt = roof_tints[hash32(seed + 2) % 7];
    float lit = 0.62f;
    /* the front faces fdir; rdir is the right of someone in front looking at it */
    fdir[0] = facing == 1 ? 1.0f : facing == 3 ? -1.0f : 0;
    fdir[1] = facing == 0 ? 1.0f : facing == 2 ? -1.0f : 0;
    rdir[0] = fdir[1];
    rdir[1] = -fdir[0];
    /* corners: front-left, front-right, back-right, back-left (as seen from in front) */
    for (k = 0; k < 4; k++) {
        float sgn = (k == 0 || k == 3) ? -1.0f : 1.0f, back_ = (k >= 2) ? -D : 0;
        corners[k][0] = fx + rdir[0] * sgn * W * 0.5f + fdir[0] * back_;
        corners[k][1] = fz + rdir[1] * sgn * W * 0.5f + fdir[1] * back_;
    }
    for (k = 0; k < nb; k++) {
        front[k] = k == door ? (brick ? HC_BRICK_DOOR : HC_PLASTER_DOOR) : (brick ? HC_BRICK_WIN : HC_PLASTER_WIN);
        back[k] = brick ? HC_BRICK_WIN : HC_PLASTER_WIN;
    }
    side[0] = side[1] = side[2] = brick ? HC_BRICK_SIDE : HC_PLASTER_SIDE;
    occ_begin(OCC_SOLID);
    /* front: from front-left to front-right as seen from outside */
    v3(a, corners[0][0], 0, corners[0][1]);
    v3(b, corners[1][0], 0, corners[1][1]);
    wall(GT_M_HOUSE, GT_T_HOUSE, a, b, y, H, nb, front, 0, 0, tint, lit, cell);
    v3(a, corners[2][0], 0, corners[2][1]);
    v3(b, corners[3][0], 0, corners[3][1]);
    wall(GT_M_HOUSE, GT_T_HOUSE, a, b, y, H, nb, back, 0, 0, tint, lit, cell);
    /* the gable ends: right side (front-right to back-right), left side (back-left to front-left) */
    v3(a, corners[1][0], 0, corners[1][1]);
    v3(b, corners[2][0], 0, corners[2][1]);
    wall(GT_M_HOUSE, GT_T_HOUSE, a, b, y, H, 2, side, rise, brick ? HC_BRICK_GABLE : HC_PLASTER_GABLE,
         brick ? 0xFFF2DEu : tint, lit, cell);
    v3(a, corners[3][0], 0, corners[3][1]);
    v3(b, corners[0][0], 0, corners[0][1]);
    wall(GT_M_HOUSE, GT_T_HOUSE, a, b, y, H, 2, side, rise, brick ? HC_BRICK_GABLE : HC_PLASTER_GABLE,
         brick ? 0xFFF2DEu : tint, lit, cell);
    {
        float x0 = fminf(fminf(corners[0][0], corners[1][0]), corners[2][0]);
        float x1 = fmaxf(fmaxf(corners[0][0], corners[1][0]), corners[2][0]);
        float z0 = fminf(fminf(corners[0][1], corners[1][1]), corners[2][1]);
        float z1 = fmaxf(fmaxf(corners[0][1], corners[1][1]), corners[2][1]);
        roof(cell, x0, z0, x1, z1, y + H, rise, facing == 0 || facing == 2, 0.45f, 0.0f, rt);
        /* a chimney on most: brick or the wall's colour, up through the roof at one gable */
        if (hash32(seed + 3) % 4 != 0) {
            gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
            float white[4], lo[3], hi[3], cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1), e = (hash32(seed + 4) & 1) ? 1.0f : -1.0f;
            props_uv(PR_WHITE, white);
            if (facing == 0 || facing == 2)
                cx += e * (W * 0.5f - 0.9f), cz += 0.6f;
            else
                cz += e * (W * 0.5f - 0.9f), cx += 0.6f;
            v3(lo, cx - 0.42f, y + H + 1.5f, cz - 0.42f);
            v3(hi, cx + 0.42f, y + H + rise + 1.0f, cz + 0.42f);
            g_box(pb, lo, hi, 1 | 2 | 8 | 16 | 32, brick ? 0xA85A44u : rgb_mul(tint, 0xE8DCCCu), white);
        }
    }
    /* a little roof over the door */
    {
        gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
        float white[4], d0 = -W * 0.5f + 3.3f * (door + 0.5f), p[4][3], ox, oz;   /* along rdir */
        float fu[4][2];
        props_uv(PR_WHITE, white);
        fu[0][0] = white[0], fu[0][1] = white[3], fu[1][0] = white[2], fu[1][1] = white[3];
        fu[2][0] = white[2], fu[2][1] = white[1], fu[3][0] = white[0], fu[3][1] = white[1];
        ox = fx + rdir[0] * d0, oz = fz + rdir[1] * d0;
        /* from the wall at 3.15 m out 0.9 m dropping to 2.85 */
        v3(p[0], ox - rdir[0] * 1.0f + fdir[0] * 0.9f, y + 2.85f, oz - rdir[1] * 1.0f + fdir[1] * 0.9f);
        v3(p[1], ox + rdir[0] * 1.0f + fdir[0] * 0.9f, y + 2.85f, oz + rdir[1] * 1.0f + fdir[1] * 0.9f);
        v3(p[2], ox + rdir[0] * 1.0f, y + 3.2f, oz + rdir[1] * 1.0f);
        v3(p[3], ox - rdir[0] * 1.0f, y + 3.2f, oz - rdir[1] * 1.0f);
        gquad(pb, p[0], p[1], p[2], p[3], (const float (*)[2])fu, rt, -1);
        occ_end();
        return d0;
    }
}

/* A shop with its gable to the street, facing `facing`, its front's middle at (fx, fz): two bays, a striped
 * awning and a sign. */
static void shop(float fx, float fz, int facing, int sign, int stripe, uint32_t seed)
{
    const float W = 6.6f, D = 10.0f, H = 6.6f, rise = 3.0f;
    float fdir[2], rdir[2], y = KERB, corners[4][2], a[3], b[3];
    int cell = cell_of(fx, fz), k, front[2] = { CC_SHOP_WIN, CC_SHOP_DOOR }, side[3] = { CC_SHOP_SIDE, CC_SHOP_SIDE, CC_SHOP_SIDE };
    uint32_t tint = wall_tints[hash32(seed + 1) % 7], rt = roof_tints[hash32(seed + 2) % 7];
    fdir[0] = facing == 1 ? 1.0f : facing == 3 ? -1.0f : 0;
    fdir[1] = facing == 0 ? 1.0f : facing == 2 ? -1.0f : 0;
    rdir[0] = fdir[1];
    rdir[1] = -fdir[0];
    if (hash32(seed) & 1) {
        front[0] = CC_SHOP_DOOR;
        front[1] = CC_SHOP_WIN;
    }
    for (k = 0; k < 4; k++) {
        float sgn = (k == 0 || k == 3) ? -1.0f : 1.0f, back_ = (k >= 2) ? -D : 0;
        corners[k][0] = fx + rdir[0] * sgn * W * 0.5f + fdir[0] * back_;
        corners[k][1] = fz + rdir[1] * sgn * W * 0.5f + fdir[1] * back_;
    }
    occ_begin(OCC_SOLID);
    v3(a, corners[0][0], 0, corners[0][1]);
    v3(b, corners[1][0], 0, corners[1][1]);
    /* the front: two civic bays, the gable over them from the house atlas */
    wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 2, front, rise, HC_PLASTER_GABLE, tint, 0.85f, cell);
    {
        /* the shop window's light on the pavement */
        float p[3], n[3];
        v3(p, fx + fdir[0] * 0.6f, y + 1.6f, fz + fdir[1] * 0.6f);
        v3(n, fdir[0], 0, fdir[1]);
        light_add(p, n, 1.0f, 0.78f, 0.42f, 5.5f);
    }
    v3(a, corners[2][0], 0, corners[2][1]);
    v3(b, corners[3][0], 0, corners[3][1]);
    wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 2, side, rise, HC_PLASTER_GABLE, tint, 0.4f, cell);
    v3(a, corners[1][0], 0, corners[1][1]);
    v3(b, corners[2][0], 0, corners[2][1]);
    wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 3, side, 0, 0, tint, 0.4f, cell);
    v3(a, corners[3][0], 0, corners[3][1]);
    v3(b, corners[0][0], 0, corners[0][1]);
    wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 3, side, 0, 0, tint, 0.4f, cell);
    {
        float x0 = fminf(fminf(corners[0][0], corners[1][0]), corners[2][0]);
        float x1 = fmaxf(fmaxf(corners[0][0], corners[1][0]), corners[2][0]);
        float z0 = fminf(fminf(corners[0][1], corners[1][1]), corners[2][1]);
        float z1 = fmaxf(fmaxf(corners[0][1], corners[1][1]), corners[2][1]);
        roof(cell, x0, z0, x1, z1, y + H, rise, facing == 1 || facing == 3, 0.35f, 0.3f, rt);
    }
    occ_end();
    /* the awning: a striped slope out from the wall, a scalloped valance, its sides */
    {
        gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
        float aw[4], sg[4], p[4][3], uv[4][2], half = W * 0.5f - 0.25f, out = 1.7f, top = y + 3.05f, low = y + 2.45f;
        props_uv(PR_AWNING0 + stripe, aw);
        props_uv(PR_SIGN0 + sign, sg);
        occ_begin(OCC_SOFT);
        v3(p[0], fx - rdir[0] * half + fdir[0] * out, low, fz - rdir[1] * half + fdir[1] * out);
        v3(p[1], fx + rdir[0] * half + fdir[0] * out, low, fz + rdir[1] * half + fdir[1] * out);
        v3(p[2], fx + rdir[0] * half + fdir[0] * 0.05f, top, fz + rdir[1] * half + fdir[1] * 0.05f);
        v3(p[3], fx - rdir[0] * half + fdir[0] * 0.05f, top, fz - rdir[1] * half + fdir[1] * 0.05f);
        uv[0][0] = aw[0], uv[0][1] = lerpf(aw[1], aw[3], 0.72f);
        uv[1][0] = aw[2], uv[1][1] = lerpf(aw[1], aw[3], 0.72f);
        uv[2][0] = aw[2], uv[2][1] = aw[1];
        uv[3][0] = aw[0], uv[3][1] = aw[1];
        gquad(pb, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
        gquad(pb, p[3], p[2], p[1], p[0], (const float (*)[2])uv, 0xD8D0D0u, -1);     /* its underside */
        /* the valance: straight down from the front edge, the scallops at its foot */
        {
            float q[4][3];
            memcpy(q[3], p[0], 12);
            memcpy(q[2], p[1], 12);
            memcpy(q[0], p[0], 12);
            memcpy(q[1], p[1], 12);
            q[0][1] -= 0.38f;
            q[1][1] -= 0.38f;
            uv[0][0] = aw[0], uv[0][1] = aw[3];
            uv[1][0] = aw[2], uv[1][1] = aw[3];
            uv[2][0] = aw[2], uv[2][1] = lerpf(aw[1], aw[3], 0.72f);
            uv[3][0] = aw[0], uv[3][1] = lerpf(aw[1], aw[3], 0.72f);
            gquad(pb, q[0], q[1], q[2], q[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
        }
        /* the sign: a board on the wall over the awning */
        {
            float sw = 1.9f, s0 = y + 3.25f, s1 = y + 3.85f, off = 0.08f;
            v3(p[0], fx - rdir[0] * sw + fdir[0] * off, s0, fz - rdir[1] * sw + fdir[1] * off);
            v3(p[1], fx + rdir[0] * sw + fdir[0] * off, s0, fz + rdir[1] * sw + fdir[1] * off);
            v3(p[2], fx + rdir[0] * sw + fdir[0] * off, s1, fz + rdir[1] * sw + fdir[1] * off);
            v3(p[3], fx - rdir[0] * sw + fdir[0] * off, s1, fz - rdir[1] * sw + fdir[1] * off);
            uv[0][0] = sg[0], uv[0][1] = sg[3];
            uv[1][0] = sg[2], uv[1][1] = sg[3];
            uv[2][0] = sg[2], uv[2][1] = sg[1];
            uv[3][0] = sg[0], uv[3][1] = sg[1];
            gquad(pb, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
            for (k = 0; k < 4; k++)
                pb->v[pb->nv - 4 + k].alpha = 254;      /* the sign keeps its paint: lit by the shop */
        }
        occ_end();
    }
}

/* The church: a nave with arched windows and a rose window, the clock tower at its south end facing the square,
 * a spire. */
static void church(void)
{
    const float y = KERB, nx0 = -6.0f, nx1 = 6.0f, nz0 = -66.0f, nz1 = -42.6f, H = 6.6f;
    const float tx0 = -2.64f, tx1 = 2.64f, tz0 = -42.6f, tz1 = -37.32f;
    int cell = cell_of(0, -52), k, st;
    float a[3], b[3];
    int bays_long[6], bays_end[4];
    uint32_t stone_tint = 0xFFF8EEu;
    for (k = 0; k < 6; k++)
        bays_long[k] = CC_CHURCH_WIN;
    for (k = 0; k < 4; k++)
        bays_end[k] = CC_STONE;
    occ_begin(OCC_SOLID);
    /* the nave's long walls: east (x1) facing +x from front... seen from outside */
    v3(a, nx1, 0, nz1);
    v3(b, nx1, 0, nz0);
    wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 6, bays_long, 0, 0, stone_tint, 0.95f, cell);
    v3(a, nx0, 0, nz0);
    v3(b, nx0, 0, nz1);
    wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 6, bays_long, 0, 0, stone_tint, 0.95f, cell);
    /* the north end with its gable, the south end behind the tower */
    {
        int north[4] = { CC_STONE, CC_CHURCH_WIN, CC_CHURCH_WIN, CC_STONE };
        int rose = CC_STONE_GABLE;
        gbatch *bt = gb_get(cell, GT_M_CIVIC, GT_LOD_ALL);
        float p[3][3], cu[4], uv[3][2], s[3] = { -1, 0, 0 }, t[3] = { 0, 1, 0 }, n[3] = { 0, 0, -1 }, o[3];
        int ch;
        v3(a, nx1, 0, nz0);
        v3(b, nx0, 0, nz0);
        wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 4, north, 0, 0, stone_tint, 0.95f, cell);
        v3(a, nx0, 0, nz1);
        v3(b, nx1, 0, nz1);
        wall(GT_M_CIVIC, GT_T_CIVIC, a, b, y, H, 4, bays_end, 0, 0, stone_tint, 0.0f, cell);
        /* the gables: stone with the rose window (north), plain stone (south) */
        for (k = 0; k < 2; k++) {
            float zz = k ? nz1 : nz0, x_a = k ? nx0 : nx1, x_b = k ? nx1 : nx0;
            cell_uv(k ? CC_STONE : rose, cu);
            v3(p[0], x_a, y + H, zz);
            v3(p[1], x_b, y + H, zz);
            v3(p[2], 0, y + H + 7.0f, zz);
            gable_uv(cu, 12.0f, 7.0f, uv);
            s[0] = k ? 1.0f : -1.0f;
            n[2] = k ? 1.0f : -1.0f;
            v3(o, x_a, y + H, zz);
            ch = chart_new(cell, o, s, t, n, 12.0f, 7.0f);
            gtri3(bt, p[0], p[1], p[2], (const float (*)[2])uv, stone_tint, ch);
            if (!k)
                chart_window(ch, 6.0f - 1.5f, 1.5f, 6.0f + 1.5f, 4.5f, 1, 0);
        }
    }
    roof(cell, nx0, nz0, nx1, nz1, y + H, 7.0f, 0, 0.4f, 0.3f, 0x6E7C9Au);
    /* the tower: three stages of bays, a cornice, the spire */
    for (st = 0; st < 3; st++) {
        float y0 = y + H * st;
        int face;
        for (face = 0; face < 4; face++) {
            /* each face: a stone strip, the middle bay, a stone strip */
            float ax, az, bx, bz;
            int bays[3];
            bays[0] = bays[2] = CC_STONE;
            bays[1] = st == 2 ? CC_CLOCK : st == 0 && face == 0 ? CC_CHURCH_DOOR : CC_STONE;
            if (st == 1)
                bays[1] = CC_CHURCH_WIN;
            switch (face) {
            case 0: ax = tx0, az = tz1, bx = tx1, bz = tz1; break;         /* south, to the square */
            case 1: ax = tx1, az = tz1, bx = tx1, bz = tz0; break;         /* east */
            case 2: ax = tx1, az = tz0, bx = tx0, bz = tz0; break;         /* north */
            default: ax = tx0, az = tz0, bx = tx0, bz = tz1; break;        /* west */
            }
            if (face == 2 && st < 1)
                continue;                                                    /* (inside the nave) */
            {
                /* three quads: the strips 0.99 m, the bay 3.3 m */
                gbatch *bt = gb_get(cell, GT_M_CIVIC, GT_LOD_ALL);
                float s[3], t[3] = { 0, 1, 0 }, n[3], o[3], len, u[4] = { 0, 0.99f, 4.29f, 5.28f };
                int ch, q;
                v3(s, bx - ax, 0, bz - az);
                len = norm3(s);
                cross3(n, s, t);
                v3(o, ax, y0, az);
                ch = chart_new(cell, o, s, t, n, len, H);
                for (q = 0; q < 3; q++) {
                    float p[4][3], cu[4], uv[4][2], c0, c1;
                    cell_uv(bays[q], cu);
                    c0 = q == 1 ? cu[0] : cu[0] + (cu[2] - cu[0]) * (q ? 0.7f : 0.0f);
                    c1 = q == 1 ? cu[2] : cu[0] + (cu[2] - cu[0]) * (q ? 1.0f : 0.3f);
                    v3(p[0], ax + s[0] * u[q], y0, az + s[2] * u[q]);
                    v3(p[1], ax + s[0] * u[q + 1], y0, az + s[2] * u[q + 1]);
                    v3(p[2], ax + s[0] * u[q + 1], y0 + H, az + s[2] * u[q + 1]);
                    v3(p[3], ax + s[0] * u[q], y0 + H, az + s[2] * u[q]);
                    uv[0][0] = c0, uv[0][1] = cu[3];
                    uv[1][0] = c1, uv[1][1] = cu[3];
                    uv[2][0] = c1, uv[2][1] = cu[1];
                    uv[3][0] = c0, uv[3][1] = cu[1];
                    gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, stone_tint, ch);
                    (void)len;
                }
                if (st == 1)
                    chart_window(ch, 0.99f + 0.95f, 1.3f, 0.99f + 2.35f, 5.3f, 1, 0);
            }
        }
    }
    {
        /* the clock's hands on each face: five past seven, golden hour */
        gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
        float white[4], hour = (7.0f + 5.0f / 60.0f) / 12.0f * 2 * GT_PI, minute = 5.0f / 60.0f * 2 * GT_PI;
        int face, hnd;
        props_uv(PR_WHITE, white);
        for (face = 0; face < 4; face++) {
            static const float fs[4][2] = { { 1, 0 }, { 0, -1 }, { -1, 0 }, { 0, 1 } };
            static const float fa[4][2] = { { -2.64f, -37.32f }, { 2.64f, -37.32f }, { 2.64f, -42.6f }, { -2.64f, -42.6f } };
            float sx = fs[face][0], sz = fs[face][1], nx = sz, nz = -sx, c[3];
            v3(c, fa[face][0] + sx * 2.64f + nx * 0.10f, y + 2 * H + 2.3f, fa[face][1] + sz * 2.64f + nz * 0.10f);
            for (hnd = 0; hnd < 2; hnd++) {
                float th = hnd ? minute : hour, len = hnd ? 0.95f : 0.62f, w = hnd ? 0.05f : 0.08f, p[4][3], uv[4][2];
                float du = sinf(th), dv = cosf(th), pu = cosf(th), pv = -sinf(th), q[4][2];
                int k;
                q[0][0] = -pu * w - du * 0.15f, q[0][1] = -pv * w - dv * 0.15f;
                q[1][0] = pu * w - du * 0.15f, q[1][1] = pv * w - dv * 0.15f;
                q[2][0] = pu * w * 0.6f + du * len, q[2][1] = pv * w * 0.6f + dv * len;
                q[3][0] = -pu * w * 0.6f + du * len, q[3][1] = -pv * w * 0.6f + dv * len;
                for (k = 0; k < 4; k++) {
                    v3(p[k], c[0] + sx * q[k][0] + nx * 0.01f * hnd, c[1] + q[k][1], c[2] + sz * q[k][0] + nz * 0.01f * hnd);
                    uv[k][0] = white[k == 1 || k == 2 ? 2 : 0];
                    uv[k][1] = white[k >= 2 ? 1 : 3];
                }
                gquad(pb, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0x1E2A48u, -1);
                for (k = 0; k < 4; k++)
                    pb->v[pb->nv - 4 + k].alpha = 254;
            }
        }
    }
    {
        /* the cornice: a slab a little wider than the tower; then the spire, eight-sided */
        gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
        gbatch *rb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
        float white[4], lo[3], hi[3], c[3], ty = y + 3 * H;
        props_uv(PR_WHITE, white);
        v3(lo, tx0 - 0.3f, ty, tz0 - 0.3f);
        v3(hi, tx1 + 0.3f, ty + 0.5f, tz1 + 0.3f);
        g_box(pb, lo, hi, 1 | 2 | 4 | 8 | 16 | 32, 0xE6D6B4u, white);
        v3(c, 0.5f * (tx0 + tx1), 0, 0.5f * (tz0 + tz1));
        g_cone(rb, c, 3.0f, ty + 0.5f, ty + 13.0f, 8, GT_PI / 8, 0x5E8A9Au, white, 0);
        /* a gold ball and cross */
        v3(lo, c[0] - 0.08f, ty + 12.6f, c[2] - 0.08f);
        v3(hi, c[0] + 0.08f, ty + 14.4f, c[2] + 0.08f);
        g_box(pb, lo, hi, 1 | 2 | 8 | 16 | 32, 0xF2C440u, white);
        v3(lo, c[0] - 0.5f, ty + 13.6f, c[2] - 0.07f);
        v3(hi, c[0] + 0.5f, ty + 13.8f, c[2] + 0.07f);
        g_box(pb, lo, hi, 1 | 2 | 4 | 8 | 16 | 32, 0xF2C440u, white);
        for (k = 0; k < 4; k++) {       /* pinnacles at the tower's corners */
            float px_ = k & 1 ? tx1 : tx0, pz = k & 2 ? tz1 : tz0;
            v3(c, px_, 0, pz);
            g_cone(pb, c, 0.45f, ty + 0.5f, ty + 2.6f, 4, GT_PI / 4, 0xE6D6B4u, white, 0);
        }
    }
    occ_end();
}

/* ---- The blocks ------------------------------------------------------------------------------------------- */
/* One block: its middle (xc, zc), what each side holds (0 north, 1 east, 2 south, 3 west). */
static void block(int bi, int bj, const int *sides, uint32_t seed)
{
    float xc = GT_PITCH * bi, zc = GT_PITCH * bj, half = GT_PITCH * 0.5f - SH;     /* 20 */
    rc holes[64], pieces[MAXR], whole;
    int nh = 0, s, k, n;
    for (s = 0; s < 4; s++) {
        /* walking along the side with the street on the left: origin at the side's left end */
        float ox, oz, dx, dz, ix, iz;   /* along (dx, dz), inwards (ix, iz) */
        int facing;
        switch (s) {
        case 0: ox = xc - half, oz = zc - half, dx = 1, dz = 0, ix = 0, iz = 1, facing = 2; break;
        case 1: ox = xc + half, oz = zc - half, dx = 0, dz = 1, ix = -1, iz = 0, facing = 1; break;
        case 2: ox = xc + half, oz = zc + half, dx = -1, dz = 0, ix = 0, iz = -1, facing = 0; break;
        default: ox = xc - half, oz = zc + half, dx = 0, dz = -1, ix = 1, iz = 0, facing = 3; break;
        }
        if (sides[s] == 1) {
            /* houses: two or three, with front gardens 3 m deep, paths to their doors, fences or hedges */
            int nhouse = 0, bays[3], brick = (hash32(seed + (uint32_t)s * 11) % 3) == 0, total = 0, i;
            float gap, pos;
            rng hr;
            hr.s = seed * 31u + (uint32_t)s;
            for (i = 0; i < 3; i++) {
                bays[i] = rng_f(&hr) < 0.5f ? 3 : 2;
                total += bays[i];
            }
            nhouse = 3;
            if (total * 3.3f > 2 * half - 8) {
                bays[1] = 2;
                total = bays[0] + bays[1] + bays[2];
            }
            gap = (2 * half - total * 3.3f) / (nhouse + 1);
            pos = gap;
            for (i = 0; i < nhouse; i++) {
                float w = bays[i] * 3.3f, mid = pos + w * 0.5f;
                float fx = ox + dx * mid + ix * 3.0f, fz = oz + dz * mid + iz * 3.0f, door;
                uint32_t hs = seed * 7u + (uint32_t)(s * 5 + i);
                door = house(fx, fz, facing, bays[i], brick ^ (i == 1 && (hs & 4)), hs);
                {
                    /* the house's right (seen from in front) runs back along the side: the door is at mid - door */
                    float dpos = mid - door, qx = ox + dx * dpos, qz = oz + dz * dpos;
                    rc r;
                    if (dx != 0) {
                        r.x0 = qx - 0.65f, r.x1 = qx + 0.65f;
                        r.z0 = fminf(qz, qz + iz * 3.0f), r.z1 = fmaxf(qz, qz + iz * 3.0f);
                    } else {
                        r.z0 = qz - 0.65f, r.z1 = qz + 0.65f;
                        r.x0 = fminf(qx, qx + ix * 3.0f), r.x1 = fmaxf(qx, qx + ix * 3.0f);
                    }
                    holes[nh++] = r;
                    ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFF4E8u);
                    /* the fence or hedge along the front, a gap at the path */
                    if (brick) {
                        hedge(ox + dx * pos + ix * 0.4f, oz + dz * pos + iz * 0.4f, qx - dx * 0.8f + ix * 0.4f,
                              qz - dz * 0.8f + iz * 0.4f, 0.9f, 0.7f, 0x3E8A3Au, 0);
                        hedge(qx + dx * 0.8f + ix * 0.4f, qz + dz * 0.8f + iz * 0.4f, ox + dx * (pos + w) + ix * 0.4f,
                              oz + dz * (pos + w) + iz * 0.4f, 0.9f, 0.7f, 0x3E8A3Au, 0);
                    } else {
                        fence(ox + dx * pos + ix * 0.25f, oz + dz * pos + iz * 0.25f, qx - dx * 0.8f + ix * 0.25f,
                              qz - dz * 0.8f + iz * 0.25f);
                        fence(qx + dx * 0.8f + ix * 0.25f, qz + dz * 0.8f + iz * 0.25f, ox + dx * (pos + w) + ix * 0.25f,
                              oz + dz * (pos + w) + iz * 0.25f);
                    }
                }
                /* a tree in the back garden of most, one between some */
                if (hash32(hs + 9) % 5 < 3) {
                    float tx = ox + dx * (mid + (hs & 1 ? 2.0f : -2.0f)) + ix * 15.5f, tz = oz + dz * (mid + (hs & 1 ? 2.0f : -2.0f)) + iz * 15.5f;
                    any_tree(tx, tz, 0.9f + 0.35f * hashf(hs, 3), hs);
                }
                pos += w + gap;
            }
        } else if (sides[s] == 2) {
            /* shops: four abreast at the pavement, a paved forecourt 3 m deep */
            int i;
            rc r;
            float l0 = half - 13.2f;
            r.x0 = fminf(ox, ox + dx * 2 * half + ix * 3.0f);
            r.x1 = fmaxf(ox, ox + dx * 2 * half + ix * 3.0f);
            r.z0 = fminf(oz, oz + dz * 2 * half + iz * 3.0f);
            r.z1 = fmaxf(oz, oz + dz * 2 * half + iz * 3.0f);
            holes[nh++] = r;
            ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFFFFFu);
            for (i = 0; i < 4; i++) {
                float mid = l0 + 3.3f + 6.6f * i;
                uint32_t hs = seed * 13u + (uint32_t)(s * 7 + i);
                shop(ox + dx * mid + ix * 3.0f, oz + dz * mid + iz * 3.0f, facing, (int)((seed + (uint32_t)i * 3) % 8),
                     (int)((seed + (uint32_t)i) % 4), hs);
            }
        } else if (sides[s] == 0) {
            /* a garden side: a hedge along the pavement, a tree or two */
            hedge(ox + dx * 1.0f + ix * 0.5f, oz + dz * 1.0f + iz * 0.5f, ox + dx * (2 * half - 1.0f) + ix * 0.5f,
                  oz + dz * (2 * half - 1.0f) + iz * 0.5f, 1.1f, 0.9f, 0x3A8240u, 0);
            any_tree(ox + dx * (half - 8) + ix * 5.0f, oz + dz * (half - 8) + iz * 5.0f, 1.05f, seed + (uint32_t)s * 3);
            any_tree(ox + dx * (half + 2) + ix * 4.5f, oz + dz * (half + 2) + iz * 4.5f, 0.95f, seed + (uint32_t)s * 3 + 1);
        }
    }
    /* the rest of the block: grass */
    whole.x0 = xc - half, whole.x1 = xc + half, whole.z0 = zc - half, whole.z1 = zc + half;
    n = rc_minus(whole, holes, nh, pieces);
    for (k = 0; k < n; k++)
        ground_rect(GT_M_GRASS, pieces[k], KERB, UV_PLANAR, 8.0f, 0, 0xFFFFFFu);
}

static void square(void)
{
    const float half = GT_PITCH * 0.5f - SH;
    rc r;
    int k;
    r.x0 = -half, r.x1 = half, r.z0 = -half, r.z1 = half;
    ground_rect(GT_M_COBBLE, r, KERB, UV_PLANAR, 4.0f, 0, 0xFFFFFFu);
    /* the fountain */
    {
        gbatch *b = props(0, 0, GT_LOD_ALL);
        float white[4], water[4], c[3] = { 0, 0, 0 };
        int base;
        props_uv(PR_WHITE, white);
        props_uv(PR_WATER, water);
        occ_begin(OCC_SOLID);
        g_prism(b, c, 3.0f, KERB, KERB + 0.65f, 12, 0, 0xE2D2B6u, white, 0);
        /* the rim: a flat ring */
        for (k = 0; k < 12; k++) {
            float a0 = 2 * GT_PI * k / 12, a1 = 2 * GT_PI * (k + 1) / 12, p[4][3];
            const float uv[4][2] = { { white[0], white[3] }, { white[2], white[3] }, { white[2], white[1] }, { white[0], white[1] } };
            v3(p[0], 3.0f * cosf(a0), KERB + 0.65f, 3.0f * sinf(a0));
            v3(p[1], 2.55f * cosf(a0), KERB + 0.65f, 2.55f * sinf(a0));
            v3(p[2], 2.55f * cosf(a1), KERB + 0.65f, 2.55f * sinf(a1));
            v3(p[3], 3.0f * cosf(a1), KERB + 0.65f, 3.0f * sinf(a1));
            gquad(b, p[0], p[1], p[2], p[3], uv, 0xEEE0C6u, -1);
        }
        base = b->nv;
        g_prism(b, c, 2.55f, KERB + 0.45f, KERB + 0.5f, 12, 0, 0x7AB8E8u, water, 1);
        (void)base;
        g_prism(b, c, 0.35f, KERB + 0.5f, KERB + 1.9f, 6, 0, 0xE2D2B6u, white, 0);
        g_cone(b, c, 1.2f, KERB + 1.9f, KERB + 1.5f, 8, 0, 0xE2D2B6u, white, 0);
        g_prism(b, c, 1.2f, KERB + 1.9f, KERB + 2.0f, 8, 0, 0x7AB8E8u, water, 1);
        g_prism(b, c, 0.18f, KERB + 2.0f, KERB + 2.7f, 5, 0, 0xE2D2B6u, white, 0);
        g_cone(b, c, 0.32f, KERB + 2.7f, KERB + 3.1f, 6, 0, 0xF2C440u, white, 0);
        occ_end();
    }
    /* flower beds in the quarters, trees round about, benches facing the fountain */
    for (k = 0; k < 4; k++) {
        float sx = k & 1 ? 1.0f : -1.0f, sz = k & 2 ? 1.0f : -1.0f;
        hedge(sx * 6.0f, sz * 9.5f, sx * 12.5f, sz * 9.5f, 0.45f, 1.6f, 0xFFFFFFu, 1);
        hedge(sx * 9.5f, sz * 6.0f, sx * 9.5f, sz * 12.5f, 0.45f, 1.6f, 0xFFFFFFu, 1);
        lollipop(sx * 14.5f, sz * 14.5f, 1.05f, greens[k % 6], 400u + (uint32_t)k);
        lamp(sx * 18.6f, sz * 18.6f);
    }
    lollipop(-15.5f, 0, 0.95f, greens[4], 410);
    lollipop(15.5f, 0, 0.95f, greens[2], 411);
    bench(0, 5.2f, 2);
    bench(0, -5.2f, 0);
    bench(5.2f, 0, 3);
    bench(-5.2f, 0, 1);
    lamp(0, 18.6f);
    lamp(0, -18.6f);
    lamp(18.6f, 0);
    lamp(-18.6f, 0);
}

static void churchyard(void)
{
    const float half = GT_PITCH * 0.5f - SH, zc = -GT_PITCH;
    rc holes[8], pieces[MAXR], whole, path;
    int n, k;
    path.x0 = -1.1f, path.x1 = 1.1f, path.z0 = -37.32f, path.z1 = zc + half;
    holes[0] = path;
    ground_rect(GT_M_PAVE, path, KERB, UV_PLANAR, 2.0f, 0, 0xFFF4E8u);
    whole.x0 = -half, whole.x1 = half, whole.z0 = zc - half, whole.z1 = zc + half;
    n = rc_minus(whole, holes, 1, pieces);
    for (k = 0; k < n; k++)
        ground_rect(GT_M_GRASS, pieces[k], KERB, UV_PLANAR, 8.0f, 0, 0xFFFFFFu);
    church();
    hedge(-half + 0.6f, zc + half - 0.6f, -1.8f, zc + half - 0.6f, 0.9f, 0.7f, 0x3A8240u, 0);
    hedge(1.8f, zc + half - 0.6f, half - 0.6f, zc + half - 0.6f, 0.9f, 0.7f, 0x3A8240u, 0);
    cone_tree(-11, -38, 1.15f, 0x2E7A4Eu, 501);
    cone_tree(11, -38, 1.15f, 0x2E7A4Eu, 502);
    cone_tree(-13, -60, 1.0f, 0x2E7A4Eu, 503);
    cone_tree(13, -60, 1.0f, 0x2E7A4Eu, 504);
    lollipop(-14, -48, 1.1f, greens[1], 505);
    lollipop(14, -49, 1.0f, greens[3], 506);
    /* houses behind the church, facing the ring road */
    {
        int i;
        for (i = 0; i < 3; i++)
            house(-13.2f + 13.2f * i, zc - half + 3.0f, 2, i == 1 ? 2 : 3, i == 2, 600u + (uint32_t)i);
    }
}

/* ---- The land outside ------------------------------------------------------------------------------------- */
static void outskirts(void)
{
    static const rc strips[4] = { { -EDGE, -EDGE, EDGE, -78 }, { 78, -78, EDGE, 78 }, { -EDGE, 78, EDGE, EDGE },
                                  { -EDGE, -78, -78, 78 } };
    rc hole, pieces[MAXR];
    int k, n, i;
    rng tr;
    hole.x0 = hole.z0 = -78 - RH, hole.x1 = hole.z1 = 78 + RH;
    for (k = 0; k < 4; k++) {
        n = rc_minus(strips[k], &hole, 1, pieces);
        for (i = 0; i < n; i++)
            ground_rect(GT_M_GRASS, pieces[i], 0, UV_PLANAR, 8.0f, 0, 0xFFFFFFu);
    }
    tr.s = 777;
    for (k = 0; k < 30; k++) {
        float x = rng_range(&tr, -126, 126), z = rng_range(&tr, -126, 126);
        if (fabsf(x) < 89 && fabsf(z) < 89)
            continue;
        any_tree(x, z, rng_range(&tr, 0.9f, 1.35f), 900u + (uint32_t)k);
    }
}

/* The land past the town: meadows rolling gently up into low hills as they go, soft blotches of fresh and
 * golden green (one shared-vertex grid, coarser further out, its colours smooth across it). */
static float far_h(float x, float z)
{
    float e = fmaxf(fabsf(x), fabsf(z)) - EDGE;
    if (e <= 0)
        return 0;
    return smooth01(e / 260.0f) * (5.0f + 22.0f * vnoise(x / 170.0f + 40, z / 170.0f + 40, 64, 3));
}

static void far_land(void)
{
    static const float C[] = { -760, -480, -340, -250, -185, -EDGE, EDGE, 185, 250, 340, 480, 760 };
    enum { NC = (int)(sizeof C / sizeof C[0]) };
    int i, j, vid[4][NC][NC];
    for (j = 0; j < NC; j++)
        for (i = 0; i < NC; i++) {
            int q;
            for (q = 0; q < 4; q++)
                vid[q][j][i] = -1;
        }
    for (j = 0; j + 1 < NC; j++)
        for (i = 0; i + 1 < NC; i++) {
            float cx = 0.5f * (C[i] + C[i + 1]), cz = 0.5f * (C[j] + C[j + 1]);
            int cell = cell_of(cx, cz), q = cell - FAR0, k, c[4];
            gbatch *b;
            if (C[i] >= -EDGE && C[i + 1] <= EDGE && C[j] >= -EDGE && C[j + 1] <= EDGE)
                continue;
            b = gb_get(cell, GT_M_FAR, GT_LOD_ALL);
            for (k = 0; k < 4; k++) {   /* corners: (i, j), (i, j+1), (i+1, j+1), (i+1, j): up, anticlockwise */
                int ii = i + (k >= 2), jj = j + (k == 1 || k == 2);
                if (vid[q][jj][ii] < 0) {
                    float x = C[ii], z = C[jj], p[3], n[3], d = 4.0f, m;
                    uint32_t tint;
                    v3(p, x, far_h(x, z), z);
                    v3(n, far_h(x - d, z) - far_h(x + d, z), 2 * d, far_h(x, z - d) - far_h(x, z + d));
                    norm3(n);
                    m = vnoise(x / 120.0f + 7, z / 120.0f + 7, 64, 5);
                    tint = rgb_mix(0xF4FFE8u, 0xFFDA70u, smooth01((m - 0.40f) / 0.25f));
                    tint = rgb_mix(tint, 0xA8D49Cu, smooth01((vnoise(x / 90.0f, z / 90.0f, 64, 6) - 0.52f) / 0.18f));
                    vid[q][jj][ii] = gv(b, p, n, tint, x / 8.0f, z / 8.0f);
                }
                c[k] = vid[q][jj][ii];
            }
            gtri(b, c[0], c[1], c[2]);
            gtri(b, c[0], c[2], c[3]);
        }
    /* trees about the meadows, standing on them */
    {
        rng tr;
        int t;
        tr.s = 4242;
        for (t = 0; t < 20; t++) {
            float a = rng_range(&tr, 0, 2 * GT_PI), d = rng_range(&tr, 150, 340), x = d * cosf(a), z = d * sinf(a);
            gbatch *b = gb_get(cell_of(x, z), GT_M_PROPS, GT_LOD_ALL);
            float leaves[4], bark[4], c[3], r[3], s = rng_range(&tr, 1.2f, 1.8f), y = far_h(x, z);
            uint32_t tint = rgb_scale(greens[rng_int(&tr, 6)], 0.85f);
            props_uv(PR_LEAVES, leaves);
            props_uv(PR_BARK, bark);
            v3(c, x, 0, z);
            g_prism(b, c, 0.25f * s, y - 0.5f, y + 2.0f * s, 2, 0.6f, 0x8A6A4Au, bark, 0);
            v3(c, x, y + 3.2f * s, z);
            v3(r, 1.8f * s, 1.9f * s, 1.8f * s);
            g_blob(b, c, r, 5, 2, tint, leaves, (uint32_t)t, 0.1f);
        }
    }
}

/* ---- The sky ---------------------------------------------------------------------------------------------- */
static void sky_colour(const float *d, float *out)
{
    /* a dusk gradient: peach at the horizon, gold towards the sun, a pink band opposite, lavender, deep blue */
    static const float H[3] = { 0.94f, 0.74f, 0.64f }, GOLD[3] = { 1.0f, 0.80f, 0.48f }, PINK[3] = { 0.93f, 0.66f, 0.70f };
    static const float MAUVE[3] = { 0.66f, 0.60f, 0.80f }, Z[3] = { 0.26f, 0.38f, 0.70f };
    float sun[3] = { GT_SUN_X, GT_SUN_Y, GT_SUN_Z }, el = asinf(clampf(d[1], -1, 1)) * 180 / GT_PI, toward, glow, low[3], mid[3];
    float az[2] = { d[0], d[2] }, sl = sqrtf(sun[0] * sun[0] + sun[2] * sun[2]), al = sqrtf(az[0] * az[0] + az[1] * az[1]);
    int k;
    toward = al > 1e-4f ? (az[0] * sun[0] + az[1] * sun[2]) / (al * sl) : 0;     /* -1..1 round the horizon */
    toward = 0.5f + 0.5f * toward;
    glow = clampf(dot3(d, sun), 0, 1);
    for (k = 0; k < 3; k++) {
        low[k] = lerpf(PINK[k], GOLD[k], toward * toward);
        mid[k] = lerpf(MAUVE[k], lerpf(MAUVE[k], GOLD[k], 0.4f), toward * toward * toward);
        if (el <= 1.0f)
            out[k] = H[k];
        else if (el <= 9.0f)
            out[k] = lerpf(H[k], low[k], smooth01((el - 1.0f) / 8.0f));
        else if (el <= 30.0f)
            out[k] = lerpf(low[k], mid[k], smooth01((el - 9.0f) / 21.0f));
        else
            out[k] = lerpf(mid[k], Z[k], smooth01((el - 30.0f) / 50.0f));
        out[k] += 0.30f * powf(glow, 24.0f) * (k == 2 ? 0.6f : 1.0f);
        out[k] = clampf(out[k], 0, 1);
    }
}

static uint32_t pack_rgb(const float *c)
{
    return (uint32_t)(clampf(c[0], 0, 1) * 255 + 0.5f) << 16 | (uint32_t)(clampf(c[1], 0, 1) * 255 + 0.5f) << 8 |
           (uint32_t)(clampf(c[2], 0, 1) * 255 + 0.5f);
}

static void build_sky(void)
{
    static const float elev[] = { -30, -1, 3, 9, 20, 40, 90 };
    const int ne = (int)(sizeof elev / sizeof elev[0]), na = 12;
    gbatch *b = gb_get(SKY, GT_M_SKY, GT_LOD_ALL);
    int e, a, vid[12][24];
    float R = 500.0f, white[4];
    props_uv(PR_WHITE, white);
    for (e = 0; e < ne; e++)
        for (a = 0; a < na; a++) {
            float el = elev[e] * GT_PI / 180, az = 2 * GT_PI * (a + 0.5f * (e & 1)) / na, d[3], p[3], c[3], n[3];
            if (e == ne - 1 && a > 0) {
                vid[e][a] = vid[e][0];
                continue;
            }
            v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            v3(p, d[0] * R, d[1] * R, d[2] * R);
            v3(n, -d[0], -d[1], -d[2]);
            sky_colour(d, c);
            vid[e][a] = gv(b, p, n, pack_rgb(c), 0.5f, 0.5f);
        }
    /* seen from inside: anticlockwise from the middle */
    for (e = 0; e + 1 < ne; e++)
        for (a = 0; a < na; a++) {
            int j = (a + 1) % na, p0 = vid[e][a], p1 = vid[e][j], p2 = vid[e + 1][j], p3 = vid[e + 1][a];
            if (e + 1 == ne - 1)
                gtri(b, p0, p1, p2);
            else {
                gtri(b, p0, p1, p2);
                gtri(b, p0, p2, p3);
            }
        }
    /* the far hills: a band round the horizon, hazy violet over the peach, at "infinity" with the sky */
    {
        const int nh = 24;
        int first = b->nv;
        float H0[3] = { 0.94f, 0.74f, 0.64f }, HILL[3] = { 0.74f, 0.58f, 0.66f };
        for (a = 0; a <= nh; a++) {
            float az = 2 * GT_PI * a / nh, h = 1.4f + 1.5f * (0.5f + 0.5f * sinf(az * 3 + 1.0f)) + 1.2f * (0.5f + 0.5f * sinf(az * 7 + 2.0f)) +
                                               0.8f * (0.5f + 0.5f * sinf(az * 13 + 0.3f)), el, d[3], p[3], n[3];
            float toward = 0.5f + 0.5f * (cosf(az) * GT_SUN_X + sinf(az) * GT_SUN_Z) / sqrtf(GT_SUN_X * GT_SUN_X + GT_SUN_Z * GT_SUN_Z);
            float top[3];
            int k;
            for (k = 0; k < 3; k++)
                top[k] = lerpf(HILL[k], lerpf(HILL[k], H0[k], 0.45f), toward);   /* paler against the sun */
            el = -0.5f * GT_PI / 180;
            v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            v3(p, d[0] * R * 0.98f, d[1] * R * 0.98f, d[2] * R * 0.98f);
            v3(n, -d[0], 0, -d[2]);
            gv(b, p, n, pack_rgb(H0), 0.5f, 0.5f);
            el = h * GT_PI / 180;
            v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            v3(p, d[0] * R * 0.98f, d[1] * R * 0.98f, d[2] * R * 0.98f);
            gv(b, p, n, pack_rgb(top), 0.5f, 0.5f);
        }
        for (a = 0; a < nh; a++) {
            int v0 = first + 2 * a;
            gtri(b, v0, v0 + 3, v0 + 2);
            gtri(b, v0, v0 + 1, v0 + 3);
        }
    }
    /* clouds: soft quads on the dome, more of them towards the sun, lit gold below and pink above */
    {
        gbatch *cb = gb_get(SKY, GT_M_CLOUDS, GT_LOD_ALL);
        static const float cl[][4] = {      /* azimuth from the sun (degrees), elevation, width, height */
            { -22, 7, 26, 6 }, { 14, 11, 30, 7 }, { 38, 6, 20, 4.5f }, { -55, 14, 24, 6 }, { 70, 18, 28, 7 },
            { -100, 9, 22, 5 }, { 120, 13, 26, 6 }, { 170, 8, 30, 6 }, { -150, 20, 28, 7 }, { 5, 24, 34, 8 },
        };
        float sun_az = atan2f(GT_SUN_Z, GT_SUN_X);
        int c;
        for (c = 0; c < (int)(sizeof cl / sizeof cl[0]); c++) {
            float az = sun_az + cl[c][0] * GT_PI / 180, el = cl[c][1] * GT_PI / 180, w = cl[c][2] * GT_PI / 180 * 0.5f;
            float hgt = cl[c][3] * GT_PI / 180 * 0.5f, p[4][3], d[3], right[3], up[3], uv[4][2], toward;
            uint32_t lo_c, hi_c;
            int k, base;
            v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            v3(right, -sinf(az), 0, cosf(az));
            cross3(up, right, d);
            norm3(up);
            if (up[1] < 0) { up[0] = -up[0]; up[1] = -up[1]; up[2] = -up[2]; }
            for (k = 0; k < 4; k++) {
                float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, sy = (k >= 2) ? 1.0f : -1.0f;
                int j;
                for (j = 0; j < 3; j++)
                    p[k][j] = (d[j] + right[j] * sx * w + up[j] * sy * hgt) * R * 0.95f;
                uv[k][0] = sx > 0 ? 1.0f : 0.0f;
                uv[k][1] = sy > 0 ? 0.0f : 1.0f;
            }
            toward = 0.5f + 0.5f * cosf(cl[c][0] * GT_PI / 180);
            lo_c = rgb_mix(0xF0B4B8u, 0xFFD08Au, toward * toward);         /* lit from below by the low sun */
            hi_c = rgb_mix(0xD8B8D8u, 0xFFE6C0u, toward * toward);
            base = cb->nv;
            /* seen from the middle: wound so that the inside faces us */
            gquad(cb, p[0], p[3], p[2], p[1], (const float (*)[2])(float[4][2]){ { uv[0][0], uv[0][1] }, { uv[3][0], uv[3][1] },
                  { uv[2][0], uv[2][1] }, { uv[1][0], uv[1][1] } }, lo_c, -1);
            cb->v[base + 1].rgb = hi_c;
            cb->v[base + 2].rgb = hi_c;
        }
    }
    (void)white;
}

/* ---- Vehicles --------------------------------------------------------------------------------------------- */
static const float car_prof[6][2] = { { 1, -0.6f }, { 1, 0.42f }, { 0.62f, 1 }, { -0.62f, 1 }, { -1, 0.42f }, { -1, -0.6f } };

static void vehicle_lamps(gbatch *b, float x, float y0, float y1, float zi, float zo, uint32_t rgb, int front)
{
    float p[4][3], white[4], uv[4][2];
    int s, k;
    props_uv(PR_WHITE, white);
    for (k = 0; k < 4; k++) {
        uv[k][0] = white[k == 1 || k == 2 ? 2 : 0];
        uv[k][1] = white[k >= 2 ? 1 : 3];
    }
    for (s = -1; s <= 1; s += 2) {
        int base = b->nv;
        if (front) {
            v3(p[0], x, y0, s * zo); v3(p[1], x, y0, s * zi); v3(p[2], x, y1, s * zi); v3(p[3], x, y1, s * zo);
            if (s < 0) { float t[3]; memcpy(t, p[0], 12); memcpy(p[0], p[1], 12); memcpy(p[1], t, 12);
                         memcpy(t, p[2], 12); memcpy(p[2], p[3], 12); memcpy(p[3], t, 12); }
        } else {
            v3(p[0], x, y0, s * zi); v3(p[1], x, y0, s * zo); v3(p[2], x, y1, s * zo); v3(p[3], x, y1, s * zi);
            if (s < 0) { float t[3]; memcpy(t, p[0], 12); memcpy(p[0], p[1], 12); memcpy(p[1], t, 12);
                         memcpy(t, p[2], 12); memcpy(p[2], p[3], 12); memcpy(p[3], t, 12); }
        }
        gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, rgb, -1);
        for (k = 0; k < 4; k++)
            b->v[base + k].alpha = 2;   /* lamps: their own colour */
    }
}

static gt_model models[GT_MODELS];

static void build_car(int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_CAR_FAR : GT_MOD_CAR), GT_M_PROPS, GT_LOD_ALL);
    gt_model *m = &models[far ? GT_MOD_CAR_FAR : GT_MOD_CAR];
    float white[4], glass[4], uvr[6][4], p[8][3];
    uint32_t col[6];
    uint8_t alpha[6];
    int k;
    props_uv(PR_WHITE, white);
    props_uv(PR_GLASS, glass);
    for (k = 0; k < 6; k++) {
        memcpy(uvr[k], white, sizeof white);
        col[k] = 0xFFFFFFu;
        alpha[k] = 1;                   /* paint */
    }
    if (!far) {
        const loft_ring rings[4] = { { -1.80f, 0.64f, 0, 0.22f, 0.76f }, { -1.60f, 0.66f, 0, 0.30f, 0.86f },
                                     { 1.52f, 0.64f, 0, 0.30f, 0.86f }, { 1.80f, 0.60f, 0, 0.21f, 0.76f } };
        g_loft(b, rings, 4, car_prof, 6, col, alpha, 3, (const float (*)[4])uvr);
    } else {
        const loft_ring rings[2] = { { -1.75f, 0.64f, 0, 0.28f, 0.84f }, { 1.75f, 0.62f, 0, 0.28f, 0.84f } };
        static const float box[4][2] = { { 1, -0.6f }, { 1, 1 }, { -1, 1 }, { -1, -0.6f } };
        g_loft(b, rings, 2, box, 4, col, alpha, 3, (const float (*)[4])uvr);
    }
    /* the cabin: glass all round, a painted roof */
    {
        float yb = far ? 0.94f : 0.93f, yt = 1.52f, xb0 = -1.18f, xb1 = 0.62f, xt0 = -0.95f, xt1 = 0.18f, wb = 0.80f, wt = 0.66f;
        float uv[4][2] = { { glass[0], glass[3] }, { glass[2], glass[3] }, { glass[2], glass[1] }, { glass[0], glass[1] } };
        int base;
        v3(p[0], xb0, yb, -wb); v3(p[1], xb1, yb, -wb); v3(p[2], xb1, yb, wb); v3(p[3], xb0, yb, wb);
        v3(p[4], xt0, yt, -wt); v3(p[5], xt1, yt, -wt); v3(p[6], xt1, yt, wt); v3(p[7], xt0, yt, wt);
        base = b->nv;
        gquad(b, p[3], p[2], p[6], p[7], (const float (*)[2])uv, 0xFFFFFFu, -1);   /* right (+z) */
        gquad(b, p[1], p[0], p[4], p[5], (const float (*)[2])uv, 0xFFFFFFu, -1);   /* left */
        gquad(b, p[2], p[1], p[5], p[6], (const float (*)[2])uv, 0xFFFFFFu, -1);   /* the windscreen */
        gquad(b, p[0], p[3], p[7], p[4], (const float (*)[2])uv, 0xFFFFFFu, -1);   /* the back */
        for (k = base; k < b->nv; k++)
            b->v[k].alpha = 255;
        {
            float wu[4][2] = { { white[0], white[3] }, { white[2], white[3] }, { white[2], white[1] }, { white[0], white[1] } };
            float r0[3], r1[3], r2[3], r3[3];
            v3(r0, xt0 - 0.05f, yt, wt + 0.04f); v3(r1, xt1 + 0.05f, yt, wt + 0.04f);
            v3(r2, xt1 + 0.05f, yt, -wt - 0.04f); v3(r3, xt0 - 0.05f, yt, -wt - 0.04f);
            base = b->nv;
            gquad(b, r0, r1, r2, r3, (const float (*)[2])wu, 0xFFFFFFu, -1);         /* the roof */
            for (k = base; k < b->nv; k++)
                b->v[k].alpha = 1;
        }
    }
    if (!far) {
        float lo[3], hi[3];
        int base = b->nv;
        v3(lo, -1.90f, 0.40f, -0.80f);
        v3(hi, -1.70f, 0.54f, 0.80f);
        g_box(b, lo, hi, 1 | 8 | 16 | 32, 0xD4D8E2u, white);
        v3(lo, 1.70f, 0.38f, -0.80f);
        v3(hi, 1.90f, 0.52f, 0.80f);
        g_box(b, lo, hi, 2 | 8 | 16 | 32, 0xD4D8E2u, white);
        for (k = base; k < b->nv; k++)
            b->v[k].alpha = 255;
        vehicle_lamps(b, 1.805f, 0.62f, 0.78f, 0.42f, 0.68f, 0xFFF6D0u, 1);
        vehicle_lamps(b, -1.805f, 0.66f, 0.80f, 0.46f, 0.70f, 0xF03A30u, 0);
    }
    m->nwheels = 4;
    for (k = 0; k < 4; k++) {
        m->wheel[k][0] = k < 2 ? 1.12f : -1.12f;
        m->wheel[k][1] = 0.42f;
        m->wheel[k][2] = k & 1 ? 0.84f : -0.84f;
    }
    m->wr = 0.42f;
    v3(m->head[0], 1.85f, 0.70f, -0.55f);
    v3(m->head[1], 1.85f, 0.70f, 0.55f);
    v3(m->tail[0], -1.85f, 0.73f, -0.58f);
    v3(m->tail[1], -1.85f, 0.73f, 0.58f);
    m->half_len = 1.85f;
    m->half_wid = 0.95f;
}

static void build_bus(int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_BUS_FAR : GT_MOD_BUS), GT_M_PROPS, GT_LOD_ALL);
    gt_model *m = &models[far ? GT_MOD_BUS_FAR : GT_MOD_BUS];
    static const float prof[8][2] = { { 1, -1 }, { 1, 0.18f }, { 1, 0.78f }, { 0.82f, 1 }, { -0.82f, 1 }, { -1, 0.78f },
                                      { -1, 0.18f }, { -1, -1 } };
    float white[4], glass[4], uvr[8][4];
    uint32_t col[8];
    uint8_t alpha[8];
    int k;
    props_uv(PR_WHITE, white);
    props_uv(PR_GLASS, glass);
    for (k = 0; k < 8; k++) {
        int win = k == 1 || k == 5, roofb = k >= 2 && k <= 4;
        memcpy(uvr[k], win ? glass : white, sizeof white);
        col[k] = roofb ? 0xF6F4EEu : 0xFFFFFFu;
        alpha[k] = (win || roofb) ? 255 : 1;
    }
    alpha[7] = 1;
    {
        const loft_ring near_r[4] = { { -4.55f, 1.62f, 0, 1.22f, 1.10f }, { -4.35f, 1.65f, 0, 1.25f, 1.18f },
                                      { 4.35f, 1.65f, 0, 1.25f, 1.18f }, { 4.55f, 1.62f, 0, 1.22f, 1.10f } };
        const loft_ring far_r[2] = { { -4.5f, 1.65f, 0, 1.25f, 1.15f }, { 4.5f, 1.65f, 0, 1.25f, 1.15f } };
        g_loft(b, far ? far_r : near_r, far ? 2 : 4, prof, 8, col, alpha, 3, (const float (*)[4])uvr);
    }
    {
        /* the windscreen across the front, a door on the right */
        float p[4][3], uv[4][2] = { { glass[0], glass[3] }, { glass[2], glass[3] }, { glass[2], glass[1] }, { glass[0], glass[1] } };
        int base = b->nv;
        float xf = far ? 4.52f : 4.57f;
        v3(p[0], xf, 1.45f, 0.95f); v3(p[1], xf, 1.45f, -0.95f); v3(p[2], xf, 2.6f, -0.95f); v3(p[3], xf, 2.6f, 0.95f);
        gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
        if (!far) {
            v3(p[0], 2.4f, 0.45f, 1.19f); v3(p[1], 3.5f, 0.45f, 1.19f); v3(p[2], 3.5f, 2.3f, 1.19f); v3(p[3], 2.4f, 2.3f, 1.19f);
            gquad(b, p[1], p[0], p[3], p[2], (const float (*)[2])uv, 0xD8E0F0u, -1);
        }
        for (k = base; k < b->nv; k++)
            b->v[k].alpha = 255;
    }
    if (!far) {
        vehicle_lamps(b, 4.58f, 0.75f, 0.98f, 0.62f, 0.98f, 0xFFF6D0u, 1);
        vehicle_lamps(b, -4.58f, 0.80f, 1.05f, 0.70f, 1.02f, 0xF03A30u, 0);
    }
    m->nwheels = 4;
    for (k = 0; k < 4; k++) {
        m->wheel[k][0] = k < 2 ? 3.0f : -2.9f;
        m->wheel[k][1] = 0.52f;
        m->wheel[k][2] = k & 1 ? 1.08f : -1.08f;
    }
    m->wr = 0.52f;
    v3(m->head[0], 4.6f, 0.86f, -0.8f);
    v3(m->head[1], 4.6f, 0.86f, 0.8f);
    v3(m->tail[0], -4.6f, 0.92f, -0.86f);
    v3(m->tail[1], -4.6f, 0.92f, 0.86f);
    m->half_len = 4.6f;
    m->half_wid = 1.25f;
}

/* a wheel: its axle along z, its face (the hub) at +z; radius 1 and half-width 0.31 (scaled by the model's) */
static void build_wheel(int far)
{
    gbatch *b = gb_get(MODEL0 + (far ? GT_MOD_WHEEL_FAR : GT_MOD_WHEEL), GT_M_PROPS, GT_LOD_ALL);
    float hub[4], rub[4], p[4][3];
    int n = far ? 6 : 8, k;
    props_uv(PR_HUB, hub);
    props_uv(PR_RUBBER, rub);
    for (k = 0; k < n && !far; k++) {
        float a0 = 2 * GT_PI * k / n, a1 = 2 * GT_PI * (k + 1) / n;
        float uv[4][2] = { { rub[0], rub[3] }, { rub[2], rub[3] }, { rub[2], rub[1] }, { rub[0], rub[1] } };
        int base = b->nv, j;
        v3(p[0], cosf(a0), sinf(a0), -0.31f);
        v3(p[1], cosf(a1), sinf(a1), -0.31f);
        v3(p[2], cosf(a1), sinf(a1), 0.31f);
        v3(p[3], cosf(a0), sinf(a0), 0.31f);
        gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
        /* smooth: each corner's normal radial */
        for (j = 0; j < 4; j++) {
            float a = (j == 0 || j == 3) ? a0 : a1;
            v3(b->v[base + j].n, cosf(a), sinf(a), 0);
        }
    }
    {
        int f = b->nv;
        float nm[3] = { 0, 0, 1 };
        for (k = 0; k < n; k++) {
            float a = 2 * GT_PI * k / n, q[3];
            v3(q, cosf(a), sinf(a), 0.31f);
            gv(b, q, nm, 0xFFFFFFu, lerpf(hub[0], hub[2], 0.5f + 0.5f * cosf(a)), lerpf(hub[1], hub[3], 0.5f - 0.5f * sinf(a)));
        }
        for (k = 1; k + 1 < n; k++)
            gtri(b, f, f + k, f + k + 1);
    }
    for (k = 0; k < b->nv; k++)
        b->v[k].alpha = 255;
}

/* ---- The pack ------------------------------------------------------------------------------------------------ */
static int cmp_batch(const void *a, const void *b)
{
    const gbatch *x = (const gbatch *)a, *y = (const gbatch *)b;
    if (x->cell != y->cell)
        return x->cell - y->cell;
    if (x->mat != y->mat)
        return x->mat - y->mat;
    return x->lod - y->lod;
}

/* A cell's props drawn at every distance go into both its near and its far batch: one draw for its props. */
static void merge_into(gbatch *dst, const gbatch *src)
{
    int base = dst->nv, k;
    for (k = 0; k < src->nv; k++) {
        int i = gv(dst, src->v[k].p, src->v[k].n, src->v[k].rgb, src->v[k].uv[0], src->v[k].uv[1]);
        dst->v[i] = src->v[k];
    }
    for (k = 0; k < src->ni; k += 3)
        gtri(dst, base + src->ix[k], base + src->ix[k + 1], base + src->ix[k + 2]);
}

static void merge_lods(void)
{
    int c, i;
    for (c = 0; c < ALLCELLS; c++) {
        gbatch *all = NULL, *nr = NULL, *fr = NULL;
        for (i = 0; i < nbatches; i++)
            if (batches[i].cell == c && batches[i].mat == GT_M_PROPS) {
                if (batches[i].lod == GT_LOD_ALL) all = &batches[i];
                else if (batches[i].lod == GT_LOD_NEAR) nr = &batches[i];
                else fr = &batches[i];
            }
        if (!all || !nr || !fr)
            continue;
        merge_into(nr, all);
        merge_into(fr, all);
        all->ni = 0;                    /* (a batch with no triangles is left out of the pack) */
    }
}

static void put_vtx(gt_vtx *o, const gvert *v)
{
    memcpy(o->pos, v->p, 12);
    memcpy(o->nrm, v->n, 12);
    o->rgba[0] = (uint8_t)(v->rgb >> 16);
    o->rgba[1] = (uint8_t)(v->rgb >> 8);
    o->rgba[2] = (uint8_t)v->rgb;
    o->rgba[3] = v->alpha;
    memcpy(o->uv0, v->uv, 8);
    memcpy(o->uv1, v->uv1, 8);
}

static int write_pack(const char *path, const uint8_t *sunvis)
{
    pakw *w = pakw_new(1, GT_VERSION);
    gt_head h;
    gt_cell cells[ALLCELLS];
    gt_batch *bt;
    gt_vtx *vx;
    uint16_t *ix;
    size_t nv = 0, ni = 0, i, k;
    int c, nb = 0;
    merge_lods();
    qsort(batches, (size_t)nbatches, sizeof *batches, cmp_batch);
    for (i = 0; i < (size_t)nbatches; i++) {
        nv += (size_t)batches[i].nv;
        ni += (size_t)batches[i].ni;
    }
    bt = (gt_batch *)calloc((size_t)nbatches, sizeof *bt);
    vx = (gt_vtx *)calloc(nv, sizeof *vx);
    ix = (uint16_t *)calloc(ni, sizeof *ix);
    nv = ni = 0;
    memset(cells, 0, sizeof cells);
    for (c = 0; c < ALLCELLS; c++) {
        cells[c].page = (int16_t)(c < PAGED ? c : -1);
        cells[c].first_batch = (uint32_t)nb;
        v3(cells[c].min, 1e9f, 1e9f, 1e9f);
        v3(cells[c].max, -1e9f, -1e9f, -1e9f);
        for (i = 0; i < (size_t)nbatches; i++) {
            gbatch *b = &batches[i];
            if (b->cell != c || !b->ni)
                continue;
            bt[nb].material = (uint8_t)b->mat;
            bt[nb].lod = (uint8_t)b->lod;
            bt[nb].first_vertex = (uint32_t)nv;
            bt[nb].nverts = (uint32_t)b->nv;
            bt[nb].first_index = (uint32_t)ni;
            bt[nb].nindices = (uint32_t)b->ni;
            for (k = 0; k < (size_t)b->nv; k++) {
                int j;
                put_vtx(&vx[nv + k], &b->v[k]);
                for (j = 0; j < 3; j++) {
                    if (b->v[k].p[j] < cells[c].min[j]) cells[c].min[j] = b->v[k].p[j];
                    if (b->v[k].p[j] > cells[c].max[j]) cells[c].max[j] = b->v[k].p[j];
                }
            }
            memcpy(ix + ni, b->ix, (size_t)b->ni * 2);
            nv += (size_t)b->nv;
            ni += (size_t)b->ni;
            nb++;
            cells[c].nbatch++;
        }
    }
    /* the models */
    for (c = 0; c < GT_MODELS; c++)
        for (i = 0; i < (size_t)nbatches; i++) {
            gbatch *b = &batches[i];
            if (b->cell != MODEL0 + c)
                continue;
            models[c].first_vertex = (uint32_t)nv;
            models[c].nverts = (uint32_t)b->nv;
            models[c].first_index = (uint32_t)ni;
            models[c].nindices = (uint32_t)b->ni;
            for (k = 0; k < (size_t)b->nv; k++)
                put_vtx(&vx[nv + k], &b->v[k]);
            memcpy(ix + ni, b->ix, (size_t)b->ni * 2);
            nv += (size_t)b->nv;
            ni += (size_t)b->ni;
        }
    memset(&h, 0, sizeof h);
    h.version = GT_VERSION;
    h.ncells = ALLCELLS;
    h.nbatches = (uint32_t)nb;
    h.nverts = (uint32_t)nv;
    h.nindices = (uint32_t)ni;
    h.nimages = (uint32_t)nimages;
    h.first_page = GT_T_COUNT;
    h.nlamps = (uint32_t)nlamps_out;
    h.fog_rgb[0] = 0.94f, h.fog_rgb[1] = 0.74f, h.fog_rgb[2] = 0.64f;
    h.sun_px[0] = GT_SUN_X, h.sun_px[1] = GT_SUN_Y, h.sun_px[2] = GT_SUN_Z;
    h.sky_cell = SKY;
    pakw_section(w, GT_SEC_HEAD, &h, sizeof h);
    pakw_section(w, GT_SEC_CELLS, cells, (uint32_t)sizeof cells);
    pakw_section(w, GT_SEC_BATCHES, bt, (uint32_t)(nb * sizeof *bt));
    pakw_section(w, GT_SEC_VERTS, vx, (uint32_t)(nv * sizeof *vx));
    pakw_section(w, GT_SEC_INDICES, ix, (uint32_t)(ni * sizeof *ix));
    {
        size_t total = (size_t)nimages * sizeof(gt_image), off;
        uint8_t *blob;
        for (c = 0; c < nimages; c++)
            total += (size_t)images[c].w * images[c].h * images[c].bpp;
        blob = (uint8_t *)calloc(total, 1);
        off = (size_t)nimages * sizeof(gt_image);
        for (c = 0; c < nimages; c++) {
            gt_image gi;
            size_t sz = (size_t)images[c].w * images[c].h * images[c].bpp;
            memset(&gi, 0, sizeof gi);
            gi.w = (uint16_t)images[c].w;
            gi.h = (uint16_t)images[c].h;
            gi.bpp = (uint8_t)images[c].bpp;
            gi.flags = (uint8_t)images[c].flags;
            gi.offset = (uint32_t)off;
            memcpy(blob + (size_t)c * sizeof gi, &gi, sizeof gi);
            memcpy(blob + off, images[c].px, sz);
            off += sz;
        }
        pakw_section(w, GT_SEC_IMAGES, blob, (uint32_t)total);
        free(blob);
    }
    pakw_section(w, GT_SEC_LAMPS, lamps_out, (uint32_t)(nlamps_out * sizeof(gt_lamp)));
    pakw_section(w, GT_SEC_MODELS, models, (uint32_t)sizeof models);
    pakw_section(w, GT_SEC_SUNVIS, sunvis, GT_SV_N * GT_SV_N);
    printf("towngen: %d cells, %d batches, %lu vertices, %lu triangles, %d images, %d lamps\n", ALLCELLS, nb,
           (unsigned long)nv, (unsigned long)(ni / 3), nimages, nlamps_out);
    free(bt);
    free(vx);
    free(ix);
    return pakw_write(w, path);
}

int main(int argc, char **argv)
{
    static uint8_t sunvis[GT_SV_N * GT_SV_N];
    int bi, bj, c;
    if (argc != 2) {
        fprintf(stderr, "usage: towngen OUT.PAK\n");
        return 2;
    }
    R.s = 20261209u;
    bake_ground_h = ground_h;
    paint_textures();
    /* the ground charts: a cell's whole ground on one, a page per cell (the inner ones share it with walls) */
    for (c = 0; c < PAGED; c++) {
        /* the strips round the ring road: N, E, S, W; their lightmaps a metre a texel or so */
        static const float strip[4][4] = { { -EDGE, -EDGE, 2 * EDGE, EDGE - 78 }, { 78, -78, EDGE - 78, 156 },
                                           { -EDGE, 78, 2 * EDGE, EDGE - 78 }, { -EDGE, -78, EDGE - 78, 156 } };
        float o[3], s[3] = { 1, 0, 0 }, t[3] = { 0, 0, 1 }, n[3] = { 0, 1, 0 };
        if (c < INNER) {
            v3(o, -78 + GT_PITCH * (c % 3), 0, -78 + GT_PITCH * (c / 3));
            ground_chart[c] = chart_new(c, o, s, t, n, GT_PITCH, GT_PITCH);
            page_w[c] = page_h[c] = 256;
        } else {
            const float *q = strip[c - STRIP0];
            v3(o, q[0], 0, q[1]);
            ground_chart[c] = chart_new(c, o, s, t, n, q[2], q[3]);
            page_w[c] = q[2] > q[3] ? 256 : 64;
            page_h[c] = q[2] > q[3] ? 64 : 256;
        }
        charts[ground_chart[c]].ground = 1;
    }
    build_roads();
    /* the inner cells: kerbs and pavements round each block, then the block */
    for (bj = -1; bj <= 1; bj++)
        for (bi = -1; bi <= 1; bi++) {
            float xc = GT_PITCH * bi, zc = GT_PITCH * bj, e = GT_PITCH * 0.5f - RH, in = GT_PITCH * 0.5f - SH;
            rc r;
            kerb_face(xc - e, zc - e, xc + e, zc - e);
            kerb_face(xc + e, zc - e, xc + e, zc + e);
            kerb_face(xc + e, zc + e, xc - e, zc + e);
            kerb_face(xc - e, zc + e, xc - e, zc - e);
            r.x0 = xc - e, r.x1 = xc + e, r.z0 = zc - e, r.z1 = zc - in;
            ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFFFFFu);
            r.z0 = zc + in, r.z1 = zc + e;
            ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFFFFFu);
            r.x0 = xc - e, r.x1 = xc - in, r.z0 = zc - in, r.z1 = zc + in;
            ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFFFFFu);
            r.x0 = xc + in, r.x1 = xc + e;
            ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFFFFFu);
            if (bi == 0 && bj == 0)
                square();
            else if (bi == 0 && bj == -1)
                churchyard();
            else {
                /* sides: 0 north 1 east 2 south 3 west; shops face the square */
                int sides[4];
                if (bi && bj) {
                    sides[0] = sides[2] = 1;
                    sides[1] = sides[3] = 0;
                } else {
                    int toward = bi == -1 ? 1 : bi == 1 ? 3 : 0;   /* the side facing the square */
                    sides[0] = sides[1] = sides[2] = sides[3] = 0;
                    sides[toward] = 2;
                    sides[(toward + 2) % 4] = 1;
                }
                block(bi, bj, sides, 1000u + (uint32_t)((bj + 1) * 3 + bi + 1) * 37u);
            }
        }
    /* street lamps on the pavements of the streets round the square, mid-block */
    {
        int k;
        static const float lp[][2] = { { -52, -30.2f }, { 52, -30.2f }, { -52, 30.2f }, { 52, 30.2f },
                                       { -30.2f, -52 }, { 30.2f, -52 }, { -30.2f, 52 }, { 30.2f, 52 },
                                       { -21.8f, -60 }, { 21.8f, 60 }, { 60, -21.8f }, { -60, 21.8f } };
        for (k = 0; k < (int)(sizeof lp / sizeof lp[0]); k++)
            lamp(lp[k][0], lp[k][1]);
    }
    outskirts();
    far_land();
    build_sky();
    build_car(0);
    build_car(1);
    build_bus(0);
    build_bus(1);
    build_wheel(0);
    build_wheel(1);
    charts_pack(PAGED);
    bake_init();
    bake_pages(PAGED);
    bake_vertices();
    bake_sunvis(sunvis);
    if (write_pack(argv[1], sunvis) != 0)
        return 1;
    {
        FILE *f = fopen(argv[1], "rb");
        static uint8_t buf[1 << 16];
        uint32_t crc = 0;
        size_t n;
        long total = 0;
        while (f && (n = fread(buf, 1, sizeof buf, f)) > 0) {
            crc = dgk_crc32(crc, buf, n);
            total += (long)n;
        }
        if (f)
            fclose(f);
        printf("towngen: %s %ld bytes, hash %08lx\n", argv[1], total, (unsigned long)crc);
    }
    return 0;
}
