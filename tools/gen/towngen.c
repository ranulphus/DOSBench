/* towngen.c - GTOWN's content (src/glbench/gtown.h, docs/glosbench.md): a toy town at dusk, made and lit on the
 * host and written to GTOWN.PAK. Ours, CC0; deterministic (the same bytes every run).
 *
 *   towngen OUT.PAK
 *
 * The town: streets on a grid round a cobbled square (a compass rose round its fountain, paths, raised planters,
 * market stalls, a cafe, a statue, a phone box, people); the church north of it, its clock tower facing the
 * square; shops with striped awnings and signs on the square's other three sides; houses with pitched roofs,
 * chimneys, front gardens and picket fences or hedges; trees; lamps; a ring road. Past it the farmland
 * (gtland.c) under a dusk sky. The models the test builds (gtmodel.c). Each cell of the plan holds its own
 * batches and lightmap page. */
#include "gt.h"
#include "dgk/base.h"
#include "pakw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The cells: the 3 x 3 blocks (each with its half of the streets round it), the four strips round the ring road
 * (north, east, south, west), the eight squares of farmland, the four sides of the hazy land past them, the
 * square's four quarters' props (culled apart: the square is where the camera lingers), the sky's sectors. The
 * first PAGED have lightmaps. */
#define INNER 9
#define STRIP0 9
#define LAND0 13
#define FAR0 21
#define SQ0 25
#define SKY0 29
#define NSKY 7                          /* six sectors round the horizon, the cap over them */
#define ALLCELLS (SKY0 + NSKY)
#define PAGED 21
#define KERB GT_KERB
#define RH GT_ROAD_HALF
#define SH GT_STREET_HALF
#define LINES 4
static const float CL[LINES] = { -78.0f, -26.0f, 26.0f, 78.0f };   /* the streets' centre lines */

static rng R;
static int ground_chart[PAGED];
#define EDGE GT_EDGE

static int cell_of(float x, float z)
{
    if (fabsf(x) <= 78 && fabsf(z) <= 78) {
        int i = (int)floorf((x + 78) / GT_PITCH), j = (int)floorf((z + 78) / GT_PITCH);
        i = i < 0 ? 0 : i > 2 ? 2 : i;
        j = j < 0 ? 0 : j > 2 ? 2 : j;
        return j * 3 + i;
    }
    return land_cell(x, z, STRIP0, LAND0, FAR0);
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
    if (fabsf(x) > 78 + RH || fabsf(z) > 78 + RH)
        return land_h(x, z);
    if (on_road(x, z))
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
/* the cell a prop goes in: the square's quarters apart from the rest of the square's cell (its fountain) */
static int prop_cell(float x, float z)
{
    if (fabsf(x) < 20.5f && fabsf(z) < 20.5f && (fabsf(x) > 3.6f || fabsf(z) > 3.6f))
        return SQ0 + (x > 0) + 2 * (z > 0);
    return cell_of(x, z);
}
static gbatch *props(float x, float z, int lod) { return gb_get(prop_cell(x, z), GT_M_PROPS, lod); }

/* Trees are instances (gtown.h's gt_inst): the test draws each by its distance, a smooth model near, a plainer
 * one further, a billboard far. Their crowns cast shadows here. */
static void tree(int kind, float x, float z, float size, uint32_t tint)
{
    gt_inst *in = inst_add(kind, x, ground_h(x, z), z, size, tint);
    inst_occluder(in);
}
static void lollipop(float x, float z, float size, uint32_t tint, uint32_t seed)
{
    (void)seed;
    tree(GT_IN_LOLLY, x, z, size, tint);
}
static void cone_tree(float x, float z, float size, uint32_t tint, uint32_t seed)
{
    (void)seed;
    tree(GT_IN_CONE, x, z, size, tint);
}

static const uint32_t greens[6] = { 0x7CD452u, 0x6AC862u, 0x98DA4Au, 0x5EBC70u, 0xAADC52u, 0x70CC7Au };

static void any_tree(float x, float z, float size, uint32_t seed)
{
    uint32_t h = hash32(seed) % 6;
    if (h < 2)
        cone_tree(x, z, size * 0.95f, rgb_scale(greens[hash32(seed + 1) % 6], 0.92f), seed);
    else if (h < 3)
        tree(GT_IN_OAK, x, z, size * 0.9f, greens[hash32(seed + 2) % 6]);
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
    l = &lamps_out[nlamps_out++];
    v3(l->pos, x, top + 0.25f, z);
    l->ground = y;
    l->rgba[0] = 255, l->rgba[1] = 210, l->rgba[2] = 130, l->rgba[3] = 255;
    light_add(l->pos, NULL, 1.15f, 0.80f, 0.40f, 13.0f);
}

/* a hedge from (x0, z0) to (x1, z1), lumpy, h high; far: a plain ridge */
static void hedge(float x0, float z0, float x1, float z1, float h, float w, uint32_t tint, int flowers)
{
    float leaves[4], dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz), sx, sz, px_, pz;
    static const float prof[4][2] = { { 1, 0 }, { 0.62f, 1 }, { -0.62f, 1 }, { -1, 0 } };
    int seg = (int)ceilf(len / (flowers ? 1.6f : 9.0f)), i, k;
    gbatch *b = props(0.5f * (x0 + x1), 0.5f * (z0 + z1), GT_LOD_NEAR);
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
                uv[j][0] = lerpf(leaves[0], leaves[2], 0.5f * (float)(j == 1 || j == 2) + 0.25f * (i & 1));
                uv[j][1] = lerpf(leaves[1], leaves[3], 0.5f - 0.5f * pp[1] + 0.25f * (k & 1));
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
    /* far: the two sides as one run each, the top a ridge */
    b = props(0.5f * (x0 + x1), 0.5f * (z0 + z1), GT_LOD_FAR);
    for (k = 0; k < 2; k++) {
        float p[4][3], top0[3], top1[3];
        v3(top0, x0, y + h, z0);
        v3(top1, x1, y + h, z1);
        if (k == 0) {
            v3(p[0], x0 - px_ * w * 0.5f, y, z0 - pz * w * 0.5f);
            v3(p[1], x1 - px_ * w * 0.5f, y, z1 - pz * w * 0.5f);
            gquad_r(b, p[1], p[0], top0, top1, leaves, tint);
        } else {
            v3(p[0], x0 + px_ * w * 0.5f, y, z0 + pz * w * 0.5f);
            v3(p[1], x1 + px_ * w * 0.5f, y, z1 + pz * w * 0.5f);
            gquad_r(b, p[0], p[1], top1, top0, leaves, tint);
        }
    }
}

/* a picket fence along (x0, z0) to (x1, z1), both faces (far: the street's only) */
static void fence(float x0, float z0, float x1, float z1)
{
    float f[4], dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz);
    int seg = (int)ceilf(len / 4.0f), i, side, lod;
    float y = ground_h(0.5f * (x0 + x1), 0.5f * (z0 + z1));
    props_uv(PR_FENCE, f);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(0.5f * (x0 + x1), 0.5f * (z0 + z1), lod);
        for (i = 0; i < seg; i++) {
            float t0 = (float)i / seg, t1 = (float)(i + 1) / seg, w = (t1 - t0) * len / 4.0f, p[4][3];
            float uv[4][2] = { { f[0], f[3] }, { f[0] + (f[2] - f[0]) * w, f[3] }, { f[0] + (f[2] - f[0]) * w, f[1] },
                               { f[0], f[1] } };
            for (side = lod == GT_LOD_NEAR ? 0 : 1; side < 2; side++) {
                float a = side ? t1 : t0, c = side ? t0 : t1;
                v3(p[0], x0 + dx * a, y, z0 + dz * a);
                v3(p[1], x0 + dx * c, y, z0 + dz * c);
                v3(p[2], x0 + dx * c, y + 1.0f, z0 + dz * c);
                v3(p[3], x0 + dx * a, y + 1.0f, z0 + dz * a);
                gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, -1);
            }
        }
    }
}

/* a bench at (x, z) facing dir (0 +z, 1 +x, 2 -z, 3 -x) */
static void bench(float x, float z, int dir)
{
    float wood[4], metal[4], lo[3], hi[3], y = ground_h(x, z);
    int k;
    gbatch *b = props(x, z, GT_LOD_NEAR);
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
/* The church's stone gable's uv: its cell's foot, as tall as keeps the wall's proportions: base left, base right,
 * apex. (The houses' and shops' gables have their own pictures: gable_full.) */
static void gable_uv(const float *cu, float len, float rise, float uv[3][2])
{
    float rh = clampf(128.0f * rise / len, 16.0f, 240.0f) / 512.0f;
    uv[0][0] = cu[0], uv[0][1] = cu[3];
    uv[1][0] = cu[2], uv[1][1] = cu[3];
    uv[2][0] = 0.5f * (cu[0] + cu[2]), uv[2][1] = cu[3] - rh;
}
static void gable_full(const float *cu, float uv[3][2])
{
    uv[0][0] = cu[0], uv[0][1] = cu[3];
    uv[1][0] = cu[2], uv[1][1] = cu[3];
    uv[2][0] = 0.5f * (cu[0] + cu[2]), uv[2][1] = cu[1];
}

/* a window's records on a chart: its glass (lit or dark) and what keeps its own colours round it */
static void chart_cell_win(int ch, const cell_win *w, float u0, float du, float v0, float dv, float lit, int throws)
{
    if (w->lit_ok)
        chart_window(ch, u0 + w->gu0 * du, v0 + w->gv0 * dv, u0 + w->gu1 * du, v0 + w->gv1 * dv, rng_f(&R) < lit,
                     throws && w->ground);
    chart_window(ch, u0 + w->u0 * du, v0 + w->v0 * dv, u0 + w->u1 * du, v0 + w->v1 * dv, -1, 0);
}

/* A wall from a to b (seen from outside: a on the left), y0 up h, of n bays of atlas cells, its own chart; a gable
 * triangle on top `rise` high (0: none) from gable_cell; lit: the share of its windows lit. Its paint (tint) goes
 * in its light, its windows and doors keep theirs. Returns the chart. */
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
    rgb_f(tint, charts[ch].tint);
    for (k = 0; k < n; k++) {
        float u0 = len * k / n, u1 = len * (k + 1) / n, p[4][3], cu[4], uv[4][2];
        cell_win w[4];
        int nw, i;
        cell_uv(atlas, cells[k], cu);
        v3(p[0], a[0] + s[0] * u0, y0, a[2] + s[2] * u0);
        v3(p[1], a[0] + s[0] * u1, y0, a[2] + s[2] * u1);
        v3(p[2], a[0] + s[0] * u1, y0 + h, a[2] + s[2] * u1);
        v3(p[3], a[0] + s[0] * u0, y0 + h, a[2] + s[2] * u0);
        uv[0][0] = cu[0], uv[0][1] = cu[3];
        uv[1][0] = cu[2], uv[1][1] = cu[3];
        uv[2][0] = cu[2], uv[2][1] = cu[1];
        uv[3][0] = cu[0], uv[3][1] = cu[1];
        gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
        nw = cell_windows(atlas, cells[k], w);
        for (i = 0; i < nw; i++)
            chart_cell_win(ch, &w[i], u0, u1 - u0, 0, h, lit, 1);
    }
    if (rise > 0) {
        gbatch *gb = gb_get(house_cell, GT_M_HOUSE, GT_LOD_ALL);
        float p[3][3], cu[4], uv[3][2];
        cell_win w;
        int gch = ch;
        cell_uv(GT_T_HOUSE, gable_cell, cu);
        v3(p[0], a[0], y0 + h, a[2]);
        v3(p[1], b[0], y0 + h, b[2]);
        v3(p[2], 0.5f * (a[0] + b[0]), y0 + h + rise, 0.5f * (a[2] + b[2]));
        gable_full(cu, uv);
        /* the gable's picture is in the house atlas while the wall may be civic: its own chart then */
        if (gb != bt) {
            float o2[3];
            v3(o2, a[0], y0 + h, a[2]);
            gch = chart_new(house_cell, o2, s, t, nn, len, rise);
            rgb_f(tint, charts[gch].tint);
        }
        gtri3(gb, p[0], p[1], p[2], (const float (*)[2])uv, 0xFFFFFFu, gch);
        gable_window(gable_cell, &w);
        chart_cell_win(gch, &w, 0, len, gch == ch ? h : 0, rise, lit * 0.7f, 0);
        ch = gch;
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
         brick ? 0xFFFFFFu : tint, lit, cell);
    v3(a, corners[3][0], 0, corners[3][1]);
    v3(b, corners[0][0], 0, corners[0][1]);
    wall(GT_M_HOUSE, GT_T_HOUSE, a, b, y, H, 2, side, rise, brick ? HC_BRICK_GABLE : HC_PLASTER_GABLE,
         brick ? 0xFFFFFFu : tint, lit, cell);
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
            cell_uv(GT_T_CIVIC, k ? CC_STONE : rose, cu);
            v3(p[0], x_a, y + H, zz);
            v3(p[1], x_b, y + H, zz);
            v3(p[2], 0, y + H + 7.0f, zz);
            gable_uv(cu, 12.0f, 7.0f, uv);
            s[0] = k ? 1.0f : -1.0f;
            n[2] = k ? 1.0f : -1.0f;
            v3(o, x_a, y + H, zz);
            ch = chart_new(cell, o, s, t, n, 12.0f, 7.0f);
            rgb_f(stone_tint, charts[ch].tint);
            gtri3(bt, p[0], p[1], p[2], (const float (*)[2])uv, 0xFFFFFFu, ch);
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
                rgb_f(stone_tint, charts[ch].tint);
                for (q = 0; q < 3; q++) {
                    float p[4][3], cu[4], uv[4][2], c0, c1;
                    cell_uv(GT_T_CIVIC, bays[q], cu);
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
                    gquad(bt, p[0], p[1], p[2], p[3], (const float (*)[2])uv, 0xFFFFFFu, ch);
                    (void)len;
                }
                if (st == 1)
                    chart_window(ch, 0.99f + 0.95f, 1.3f, 0.99f + 2.35f, 5.3f, 1, 0);
            }
        }
    }
    {
        /* the clock's hands on each face: twenty-five to nine, dusk */
        gbatch *pb = gb_get(cell, GT_M_PROPS, GT_LOD_ALL);
        float white[4], hour = (8.0f + 35.0f / 60.0f) / 12.0f * 2 * GT_PI, minute = 35.0f / 60.0f * 2 * GT_PI;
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

/* ---- The square -------------------------------------------------------------------------------------------- */
#define ROSE_R 8.5f                     /* the compass rose's radius */
#define PATH_W 1.6f                     /* the paths' half width */
#define SQ_HALF (GT_PITCH * 0.5f - SH)  /* 20 */

/* the square's ground: a border of dark setts, four paths of slabs to the compass rose round the fountain, cobbles
 * between them; the rose a disc of its own texture, the cobbles round it to its square hole */
static void square_ground(void)
{
    const float h = SQ_HALF, bw = 1.2f;
    rc holes[16], pieces[MAXR], r;
    int nh = 0, n, k;
    /* the border */
    r.x0 = -h, r.x1 = h, r.z0 = -h, r.z1 = -h + bw;
    ground_rect(GT_M_COBBLE, r, KERB, UV_PLANAR, 4.0f, 0, 0xBCB0C4u);
    holes[nh++] = r;
    r.z0 = h - bw, r.z1 = h;
    ground_rect(GT_M_COBBLE, r, KERB, UV_PLANAR, 4.0f, 0, 0xBCB0C4u);
    holes[nh++] = r;
    r.x0 = -h, r.x1 = -h + bw, r.z0 = -h + bw, r.z1 = h - bw;
    ground_rect(GT_M_COBBLE, r, KERB, UV_PLANAR, 4.0f, 0, 0xBCB0C4u);
    holes[nh++] = r;
    r.x0 = h - bw, r.x1 = h;
    ground_rect(GT_M_COBBLE, r, KERB, UV_PLANAR, 4.0f, 0, 0xBCB0C4u);
    holes[nh++] = r;
    /* the paths: slabs, warm */
    for (k = 0; k < 4; k++) {
        float a0 = k < 2 ? -h + bw : ROSE_R, a1 = k < 2 ? -ROSE_R : h - bw;
        if (k & 1)
            r.x0 = a0, r.x1 = a1, r.z0 = -PATH_W, r.z1 = PATH_W;
        else
            r.z0 = a0, r.z1 = a1, r.x0 = -PATH_W, r.x1 = PATH_W;
        if (k >= 2) {
            if (k & 1)
                r.x0 = ROSE_R, r.x1 = h - bw;
            else
                r.z0 = ROSE_R, r.z1 = h - bw;
        }
        ground_rect(GT_M_PAVE, r, KERB, UV_PLANAR, 2.0f, 0, 0xFFEAD2u);
        holes[nh++] = r;
    }
    /* the rose's square hole */
    r.x0 = r.z0 = -ROSE_R, r.x1 = r.z1 = ROSE_R;
    holes[nh++] = r;
    /* cobbles in the quarters */
    r.x0 = r.z0 = -h, r.x1 = r.z1 = h;
    n = rc_minus(r, holes, nh, pieces);
    for (k = 0; k < n; k++)
        ground_rect(GT_M_COBBLE, pieces[k], KERB, UV_PLANAR, 4.0f, 0, 0xFFFFFFu);
    /* the rose: a fan of 32 from the middle; the cobbles from its rim to its hole's square edges (the paths' ends
     * meet the rim there in slabs) */
    {
        int cell = cell_of(0, 0), seg = 32, i;
        gbatch *rb = gb_get(cell, GT_M_ROSE, GT_LOD_ALL), *cb = gb_get(cell, GT_M_COBBLE, GT_LOD_ALL);
        gbatch *pb = gb_get(cell, GT_M_PAVE, GT_LOD_ALL);
        float up[3] = { 0, 1, 0 }, c[3] = { 0, KERB, 0 };
        int f = gv(rb, c, up, 0xFFFFFFu, 0.5f, 0.5f);
        rb->v[f].chart = ground_chart[cell];
        for (i = 0; i <= seg; i++) {
            float a = 2 * GT_PI * i / seg, p[3];
            int v;
            v3(p, ROSE_R * cosf(a), KERB, ROSE_R * sinf(a));
            v = gv(rb, p, up, 0xFFFFFFu, 0.5f + 0.5f * cosf(a), 0.5f + 0.5f * sinf(a));
            rb->v[v].chart = ground_chart[cell];
            if (i > 0)
                gtri(rb, f, v, v - 1);
        }
        for (i = 0; i < seg; i++) {     /* rim to the square: each segment out to the square's edge along its angle */
            float a0 = 2 * GT_PI * i / seg, a1 = 2 * GT_PI * (i + 1) / seg, p[4][3], uv[4][2];
            float s0 = ROSE_R / fmaxf(fabsf(cosf(a0)), fabsf(sinf(a0))), s1 = ROSE_R / fmaxf(fabsf(cosf(a1)), fabsf(sinf(a1)));
            int j, path = 0;
            float am = 0.5f * (a0 + a1);
            v3(p[0], ROSE_R * cosf(a0), KERB, ROSE_R * sinf(a0));
            v3(p[1], s0 * cosf(a0), KERB, s0 * sinf(a0));
            v3(p[2], s1 * cosf(a1), KERB, s1 * sinf(a1));
            v3(p[3], ROSE_R * cosf(a1), KERB, ROSE_R * sinf(a1));
            /* (the paths come in on the axes: those wedges are slabs) */
            if (fabsf(sinf(am)) * ROSE_R < PATH_W || fabsf(cosf(am)) * ROSE_R < PATH_W)
                path = 1;
            for (j = 0; j < 4; j++) {
                uv[j][0] = p[j][0] / (path ? 2.0f : 4.0f);
                uv[j][1] = p[j][2] / (path ? 2.0f : 4.0f);
            }
            gquad(path ? pb : cb, p[0], p[3], p[2], p[1], (const float (*)[2])(float[4][2]){ { uv[0][0], uv[0][1] },
                  { uv[3][0], uv[3][1] }, { uv[2][0], uv[2][1] }, { uv[1][0], uv[1][1] } },
                  path ? 0xFFEAD2u : 0xFFFFFFu, ground_chart[cell]);
        }
    }
}

/* a raised round planter: a stone rim, flowers heaped in it; far: plainer */
static void planter(float x, float z, float r, uint32_t flowers_tint)
{
    float stone[4], fl[4], c[3], rr[3], y = KERB;
    int lod;
    props_uv(PR_PAVING, stone);
    props_uv(PR_FLOWERS, fl);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        int n = lod == GT_LOD_NEAR ? 10 : 6, k;
        if (lod == GT_LOD_NEAR)
            occ_begin(OCC_SOFT);
        v3(c, x, 0, z);
        g_prism(b, c, r, y, y + 0.55f, n, 0.1f, 0xF2E8DAu, stone, 0);
        if (lod == GT_LOD_NEAR) {       /* the rim's top: a ring */
            for (k = 0; k < n; k++) {
                float a0 = 0.1f + 2 * GT_PI * k / n, a1 = 0.1f + 2 * GT_PI * (k + 1) / n, p[4][3];
                v3(p[0], x + r * cosf(a0), y + 0.55f, z + r * sinf(a0));
                v3(p[1], x + (r - 0.28f) * cosf(a0), y + 0.55f, z + (r - 0.28f) * sinf(a0));
                v3(p[2], x + (r - 0.28f) * cosf(a1), y + 0.55f, z + (r - 0.28f) * sinf(a1));
                v3(p[3], x + r * cosf(a1), y + 0.55f, z + r * sinf(a1));
                gquad_r(b, p[0], p[1], p[2], p[3], stone, 0xFFF8EEu);
            }
        }
        v3(c, x, y + 0.45f, z);
        v3(rr, r - 0.22f, lod == GT_LOD_NEAR ? 0.62f : 0.55f, r - 0.22f);
        g_dome(b, c, rr, n, lod == GT_LOD_NEAR ? 3 : 1, flowers_tint, fl);
        if (lod == GT_LOD_NEAR)
            occ_end();
    }
}

/* a market stall facing yaw: a counter, crates of fruit on it, posts, a striped pitched canopy */
static void stall(float x, float z, float yaw, int stripe)
{
    float wood[4], crate[4], fruit[4], aw[4], white[4], lo[3], hi[3], y = KERB;
    int lod;
    props_uv(PR_WOOD, wood);
    props_uv(PR_CRATE, crate);
    props_uv(PR_FRUIT, fruit);
    props_uv(PR_AWNING0 + stripe, aw);
    props_uv(PR_WHITE, white);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        float c = cosf(yaw), s = sinf(yaw), p[6][3];
        int k;
        if (lod == GT_LOD_NEAR)
            occ_begin(OCC_SOFT);
        v3(lo, x - 1.25f, y, z - 0.5f);
        v3(hi, x + 1.25f, y + 0.92f, z + 0.5f);
        g_box_yaw(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, wood, x, z, yaw);
        if (lod == GT_LOD_NEAR) {
            for (k = 0; k < 3; k++) {   /* crates: their sides slatted, their tops fruit */
                float cx = x - 0.8f + k * 0.8f;
                v3(lo, cx - 0.33f, y + 0.92f, z - 0.15f - 0.25f);
                v3(hi, cx + 0.33f, y + 1.16f, z - 0.15f + 0.25f);
                g_box_yaw(b, lo, hi, 1 | 2 | 16 | 32, 0xFFFFFFu, crate, x, z, yaw);
                v3(lo, cx - 0.31f, y + 1.17f, z - 0.15f - 0.23f);
                v3(hi, cx + 0.31f, y + 1.17f, z - 0.15f + 0.23f);
                g_box_yaw(b, lo, hi, 8, 0xFFFFFFu, fruit, x, z, yaw);
            }
            for (k = 0; k < 4; k++) {   /* posts */
                float px0 = x + (k & 1 ? 1.15f : -1.25f), pz0 = z + (k & 2 ? 0.45f : -0.55f);
                v3(lo, px0, y, pz0);
                v3(hi, px0 + 0.1f, y + (k & 2 ? 2.0f : 2.4f), pz0 + 0.1f);
                g_box_yaw(b, lo, hi, 1 | 2 | 16 | 32, 0xE8E0D4u, white, x, z, yaw);
            }
        }
        /* the canopy: from a ridge over the back down to the front (-z in the stall's frame faces its customers) */
        {
            float q[4][3], fy = y + 2.0f, ry = y + 2.55f, back = 0.6f, front = -0.85f;
            for (k = 0; k < 4; k++) {
                float a = (k == 1 || k == 2) ? 1.45f : -1.45f, d = k >= 2 ? back : front, hh = k >= 2 ? ry : fy;
                v3(q[k], x + a * c - d * s, hh, z + a * s + d * c);
            }
            gquad_r(b, q[1], q[0], q[3], q[2], aw, 0xFFFFFFu);
            gquad_r(b, q[0], q[1], q[2], q[3], aw, 0xD8D0D0u);       /* underneath */
            if (lod == GT_LOD_NEAR) {    /* the valance */
                memcpy(p[0], q[0], 12), memcpy(p[1], q[1], 12), memcpy(p[2], q[1], 12), memcpy(p[3], q[0], 12);
                p[0][1] -= 0.28f, p[1][1] -= 0.28f;
                {
                    float vu[4] = { aw[0], lerpf(aw[1], aw[3], 0.72f), aw[2], aw[3] };
                    gquad_r(b, p[0], p[1], p[2], p[3], vu, 0xFFFFFFu);
                    gquad_r(b, p[1], p[0], p[3], p[2], vu, 0xD8D0D0u);
                }
            }
        }
        if (lod == GT_LOD_NEAR)
            occ_end();
    }
}

/* a cafe table under a parasol, two chairs */
static void cafe_table(float x, float z, int stripe)
{
    float white[4], metal[4], para[4], wood[4], c[3], lo[3], hi[3], y = KERB;
    int lod, k;
    props_uv(PR_WHITE, white);
    props_uv(PR_METAL, metal);
    props_uv(PR_PARASOL, para);
    props_uv(PR_WOOD, wood);
    (void)stripe;
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        int n = lod == GT_LOD_NEAR ? 8 : 6;
        if (lod == GT_LOD_NEAR)
            occ_begin(OCC_SOFT);
        v3(c, x, 0, z);
        g_prism(b, c, 0.45f, y + 0.70f, y + 0.76f, n, 0, 0xF6F2EAu, white, 1);
        g_prism(b, c, 0.04f, y, y + 2.15f, 3, 0, 0xD8D8DCu, metal, 0);
        g_cone(b, c, 1.45f, y + 1.85f, y + 2.45f, n, 0.2f, 0xFFFFFFu, para, 1);
        if (lod == GT_LOD_NEAR) {
            g_prism(b, c, 0.05f, y, y + 0.70f, 3, 0.5f, 0x3A3A44u, metal, 0);
            for (k = 0; k < 2; k++) {   /* chairs either side, facing the table */
                float cx = x + (k ? 0.85f : -0.85f), bx = x + (k ? 1.08f : -1.08f);
                v3(lo, cx - 0.22f, y + 0.42f, z - 0.22f);
                v3(hi, cx + 0.22f, y + 0.47f, z + 0.22f);
                g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, wood);
                v3(lo, bx - 0.03f, y, z - 0.22f);
                v3(hi, bx + 0.03f, y + 0.95f, z + 0.22f);
                g_box(b, lo, hi, 1 | 2 | 16 | 32, 0xFFFFFFu, wood);
            }
        }
        if (lod == GT_LOD_NEAR)
            occ_end();
    }
}

/* a statue: a figure in bronze on a stone plinth */
static void statue(float x, float z)
{
    float stone[4], bronze[4], c[3], lo[3], hi[3], r[3], y = KERB;
    int lod;
    props_uv(PR_STONE, stone);
    props_uv(PR_BRONZE, bronze);
    for (lod = GT_LOD_NEAR; lod <= GT_LOD_FAR; lod++) {
        gbatch *b = props(x, z, lod);
        int n = lod == GT_LOD_NEAR ? 8 : 5;
        if (lod == GT_LOD_NEAR)
            occ_begin(OCC_SOLID);
        v3(lo, x - 0.9f, y, z - 0.9f);
        v3(hi, x + 0.9f, y + 0.35f, z + 0.9f);
        g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, stone);
        v3(lo, x - 0.6f, y + 0.35f, z - 0.6f);
        v3(hi, x + 0.6f, y + 2.0f, z + 0.6f);
        g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xF4ECE0u, stone);
        v3(c, x, 0, z);
        g_frustum(b, c, 0.38f, 0.30f, y + 2.0f, y + 3.45f, n, 0.3f, 0xFFFFFFu, bronze, 0);
        v3(c, x, y + 3.45f, z);
        v3(r, 0.30f, 0.14f, 0.30f);
        g_dome(b, c, r, n, 1, 0xFFFFFFu, bronze);
        v3(c, x, y + 3.86f, z);
        v3(r, 0.24f, 0.26f, 0.24f);
        g_blob(b, c, r, n, lod == GT_LOD_NEAR ? 4 : 2, 0xFFFFFFu, bronze, 7u, 0);
        if (lod == GT_LOD_NEAR) {        /* an arm raised, holding a lamp aloft */
            v3(lo, x + 0.22f, y + 3.1f, z - 0.08f);
            v3(hi, x + 0.38f, y + 4.25f, z + 0.08f);
            g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, bronze);
            occ_end();
        }
    }
}

static void phone_box(float x, float z)
{
    float phone[4], red[4], lo[3], hi[3], c[3], y = KERB;
    gbatch *b = props(x, z, GT_LOD_ALL);
    props_uv(PR_PHONE, phone);
    props_uv(PR_WHITE, red);
    occ_begin(OCC_SOLID);
    v3(lo, x - 0.5f, y, z - 0.5f);
    v3(hi, x + 0.5f, y + 2.4f, z + 0.5f);
    g_box(b, lo, hi, 1 | 2 | 16 | 32, 0xFFFFFFu, phone);
    v3(c, x, 0, z);
    g_cone(b, c, 0.62f, y + 2.4f, y + 2.75f, 4, GT_PI / 4, 0xD02A22u, red, 0);
    occ_end();
}

static void post_box(float x, float z)
{
    float post[4], c[3], r[3], y = KERB;
    gbatch *b = props(x, z, GT_LOD_ALL);
    props_uv(PR_POSTBOX, post);
    v3(c, x, 0, z);
    g_prism(b, c, 0.28f, y, y + 1.3f, 7, 0.2f, 0xFFFFFFu, post, 0);
    v3(c, x, y + 1.3f, z);
    v3(r, 0.30f, 0.16f, 0.30f);
    g_dome(b, c, r, 7, 1, 0xD8261Eu, post);
}

static void bollard(float x, float z)
{
    float metal[4], lo[3], hi[3], y = KERB;
    gbatch *b = props(x, z, GT_LOD_NEAR);
    props_uv(PR_WHITE, metal);
    v3(lo, x - 0.12f, y, z - 0.12f);
    v3(hi, x + 0.12f, y + 0.85f, z + 0.12f);
    g_box(b, lo, hi, 1 | 2 | 8 | 16 | 32, 0x2E3A44u, metal);
    v3(lo, x - 0.13f, y + 0.62f, z - 0.13f);
    v3(hi, x + 0.13f, y + 0.70f, z + 0.13f);
    g_box(b, lo, hi, 1 | 2 | 16 | 32, 0xE8C050u, metal);
}

/* bicycles in a rack: cut-out sides, both ways */
static void bikes(float x, float z, int n, uint32_t seed)
{
    float bike[4], metal[4], lo[3], hi[3], y = KERB;
    gbatch *b = props(x, z, GT_LOD_NEAR);
    int k;
    static const uint32_t paint[5] = { 0x3A7AE8u, 0xE84A3Au, 0x2EA85Au, 0xF0B020u, 0xC060E0u };
    props_uv(PR_BIKE, bike);
    props_uv(PR_METAL, metal);
    for (k = 0; k < n; k++) {
        float bx = x + k * 0.75f, p[4][3];
        uint32_t col = paint[hash32(seed + (uint32_t)k) % 5];
        v3(p[0], bx, y, z - 0.9f);
        v3(p[1], bx, y, z + 0.9f);
        v3(p[2], bx, y + 0.95f, z + 0.9f);
        v3(p[3], bx, y + 0.95f, z - 0.9f);
        gquad_r(b, p[0], p[1], p[2], p[3], bike, col);
        gquad_r(b, p[1], p[0], p[3], p[2], bike, col);
    }
    v3(lo, x - 0.2f, y + 0.5f, z - 0.05f);
    v3(hi, x + n * 0.75f - 0.55f, y + 0.6f, z + 0.05f);
    g_box(b, lo, hi, 8 | 16 | 32, 0xB8BCC6u, metal);
}

/* the people standing about the square (the test walks a few more along its paths) */
static const uint32_t clothes[8] = { 0xE84A3Au, 0x3A7AE8u, 0xF0B020u, 0x2EA85Au, 0xC060E0u, 0xFF8A2Au, 0x30C0C0u, 0xF4F0E8u };
static void person_at(float x, float z, float yaw, float size, uint32_t seed)
{
    gt_inst *in = inst_add(GT_IN_PERSON, x, ground_h(x, z), z, size, clothes[hash32(seed) % 8]);
    uint32_t t = clothes[hash32(seed + 1) % 8];
    in->yaw = yaw;
    in->rgb2[0] = (uint8_t)(rgb_scale(t, 0.6f) >> 16), in->rgb2[1] = (uint8_t)(rgb_scale(t, 0.6f) >> 8);
    in->rgb2[2] = (uint8_t)rgb_scale(t, 0.6f);
    in->rgb[3] = (uint8_t)(hash32(seed + 2) % 4);          /* the hair's colour */
}

static void square(void)
{
    int k;
    square_ground();
    /* the fountain */
    {
        gbatch *b = props(0, 0, GT_LOD_ALL);
        float white[4], water[4], c[3] = { 0, 0, 0 };
        props_uv(PR_WHITE, white);
        props_uv(PR_WATER, water);
        occ_begin(OCC_SOLID);
        g_prism(b, c, 3.0f, KERB, KERB + 0.65f, 14, 0, 0xE2D2B6u, white, 0);
        for (k = 0; k < 14; k++) {      /* the rim: a flat ring */
            float a0 = 2 * GT_PI * k / 14, a1 = 2 * GT_PI * (k + 1) / 14, p[4][3];
            const float uv[4][2] = { { white[0], white[3] }, { white[2], white[3] }, { white[2], white[1] }, { white[0], white[1] } };
            v3(p[0], 3.0f * cosf(a0), KERB + 0.65f, 3.0f * sinf(a0));
            v3(p[1], 2.55f * cosf(a0), KERB + 0.65f, 2.55f * sinf(a0));
            v3(p[2], 2.55f * cosf(a1), KERB + 0.65f, 2.55f * sinf(a1));
            v3(p[3], 3.0f * cosf(a1), KERB + 0.65f, 3.0f * sinf(a1));
            gquad(b, p[0], p[1], p[2], p[3], uv, 0xEEE0C6u, -1);
        }
        g_prism(b, c, 2.55f, KERB + 0.45f, KERB + 0.5f, 14, 0, 0x7AB8E8u, water, 1);
        g_prism(b, c, 0.35f, KERB + 0.5f, KERB + 1.9f, 6, 0, 0xE2D2B6u, white, 0);
        g_cone(b, c, 1.2f, KERB + 1.9f, KERB + 1.5f, 8, 0, 0xE2D2B6u, white, 0);
        g_prism(b, c, 1.2f, KERB + 1.9f, KERB + 2.0f, 8, 0, 0x7AB8E8u, water, 1);
        g_prism(b, c, 0.18f, KERB + 2.0f, KERB + 2.7f, 5, 0, 0xE2D2B6u, white, 0);
        g_cone(b, c, 0.32f, KERB + 2.7f, KERB + 3.1f, 6, 0, 0xF2C440u, white, 0);
        occ_end();
    }
    /* raised planters in the quarters, lollipop trees, lamps by the paths' ends, benches round the fountain */
    for (k = 0; k < 4; k++) {
        static const uint32_t fl[4] = { 0xFFFFFFu, 0xFFE8F0u, 0xFFF4E0u, 0xF0E8FFu };
        float sx = k & 1 ? 1.0f : -1.0f, sz = k & 2 ? 1.0f : -1.0f;
        planter(sx * 11.0f, sz * 11.0f, 2.0f, fl[k]);
        lollipop(sx * 15.8f, sz * 15.8f, 1.05f, greens[k % 6], 400u + (uint32_t)k);
        lamp(sx * 18.4f, sz * 18.4f);
        lamp(sx * 2.7f, sz * 18.4f);
    }
    lamp(-18.4f, 2.7f);
    lamp(18.4f, -2.7f);
    bench(0, 5.4f, 2);
    bench(0, -5.4f, 0);
    bench(5.4f, 0, 3);
    bench(-5.4f, 0, 1);
    /* the market: three stalls in the south-east quarter, facing the paths */
    stall(5.2f, 14.6f, GT_PI / 2, 0);
    stall(10.4f, 6.0f, GT_PI, 2);
    stall(15.4f, 9.6f, GT_PI * 0.75f, 3);
    /* the cafe in the south-west quarter, by the shops */
    cafe_table(-15.0f, 5.5f, 1);
    cafe_table(-15.4f, 10.0f, 1);
    cafe_table(-11.0f, 15.2f, 1);
    cafe_table(-6.2f, 12.4f, 1);
    /* the statue in the north-east quarter; bicycles by the east shops; a phone box and a post box */
    statue(9.8f, -6.2f);
    bikes(14.2f, -15.6f, 4, 77);
    phone_box(-17.6f, -15.0f);
    post_box(-5.6f, -17.8f);
    /* bollards across the paths' mouths */
    for (k = 0; k < 4; k++) {
        float d = SQ_HALF - 0.6f;
        int j;
        for (j = -1; j <= 1; j++) {
            float o = j * 1.1f;
            if (k == 0) bollard(o, -d);
            else if (k == 1) bollard(d, o);
            else if (k == 2) bollard(o, d);
            else bollard(-d, o);
        }
    }
    /* people: at the stalls, at the cafe's tables, by the fountain, at the phone box, by the statue */
    person_at(5.2f + 0.0f, 15.6f, -GT_PI / 2, 1.0f, 1);
    person_at(5.2f - 1.5f, 13.4f, GT_PI / 2, 0.95f, 2);
    person_at(10.4f, 4.8f, GT_PI, 1.0f, 3);
    person_at(9.0f, 7.4f, 0.3f, 0.9f, 4);
    person_at(15.6f, 8.2f, 2.2f, 1.0f, 5);
    person_at(-15.0f - 0.85f, 5.5f, 0, 0.78f, 6);
    person_at(-15.4f + 0.85f, 10.0f, GT_PI, 0.78f, 7);
    person_at(-6.2f - 0.85f, 12.4f, 0, 0.78f, 8);
    person_at(3.4f, -3.6f, 2.4f, 1.0f, 9);
    person_at(-3.2f, 3.9f, -0.8f, 0.85f, 10);
    person_at(-16.6f, -15.0f, 0, 1.0f, 11);
    person_at(11.2f, -7.8f, 1.6f, 0.95f, 12);
    person_at(-7.5f, -15.5f, 1.2f, 1.0f, 13);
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
    cone_tree(-11, -38, 1.15f, 0x4CB070u, 501);
    cone_tree(11, -38, 1.15f, 0x4CB070u, 502);
    cone_tree(-13, -60, 1.0f, 0x4CB070u, 503);
    cone_tree(13, -60, 1.0f, 0x4CB070u, 504);
    lollipop(-14, -48, 1.1f, greens[1], 505);
    lollipop(14, -49, 1.0f, greens[3], 506);
    /* houses behind the church, facing the ring road */
    {
        int i;
        for (i = 0; i < 3; i++)
            house(-13.2f + 13.2f * i, zc - half + 3.0f, 2, i == 1 ? 2 : 3, i == 2, 600u + (uint32_t)i);
    }
}

/* ---- The sky ---------------------------------------------------------------------------------------------- */
/* A dusk gradient: gold and orange low towards the sun, rose, then mauve, a deeper dusk blue overhead and away
 * from it; the horizon itself gt_horizon's (the haze's) all round. The sun's glow is the test's sprite. */
static void sky_colour(const float *d, float *out)
{
    static const float GOLD[3] = { 1.00f, 0.74f, 0.36f }, ORANGE[3] = { 1.00f, 0.60f, 0.38f }, ROSE[3] = { 0.94f, 0.58f, 0.62f };
    static const float PINK[3] = { 0.92f, 0.66f, 0.76f }, MAUVE[3] = { 0.70f, 0.60f, 0.84f }, LILAC[3] = { 0.64f, 0.62f, 0.88f };
    static const float BLUE[3] = { 0.38f, 0.46f, 0.82f }, ZEN[3] = { 0.28f, 0.36f, 0.74f };
    float el = asinf(clampf(d[1], -1, 1)) * 180 / GT_PI, t = gt_toward(d[0], d[2]), t2 = t * t, t4 = t2 * t2;
    float hz[3], low[3], mid[3], high[3];
    int k;
    gt_horizon(t, hz);
    for (k = 0; k < 3; k++) {
        low[k] = lerpf(PINK[k], lerpf(ORANGE[k], GOLD[k], t4), t2);           /* 4-10 degrees */
        mid[k] = lerpf(LILAC[k], lerpf(MAUVE[k], ROSE[k], t2), t);            /* 20 degrees */
        high[k] = lerpf(BLUE[k], lerpf(BLUE[k], MAUVE[k], 0.5f), t4);         /* 45 degrees */
        if (el <= 1.0f)
            out[k] = hz[k];
        else if (el <= 7.0f)
            out[k] = lerpf(hz[k], low[k], smooth01((el - 1.0f) / 6.0f));
        else if (el <= 20.0f)
            out[k] = lerpf(low[k], mid[k], smooth01((el - 7.0f) / 13.0f));
        else if (el <= 45.0f)
            out[k] = lerpf(mid[k], high[k], smooth01((el - 20.0f) / 25.0f));
        else
            out[k] = lerpf(high[k], ZEN[k], smooth01((el - 45.0f) / 45.0f));
        out[k] = clampf(out[k], 0, 1);
    }
}

static uint32_t pack_rgb(const float *c)
{
    return (uint32_t)(clampf(c[0], 0, 1) * 255 + 0.5f) << 16 | (uint32_t)(clampf(c[1], 0, 1) * 255 + 0.5f) << 8 |
           (uint32_t)(clampf(c[2], 0, 1) * 255 + 0.5f);
}

/* the far hills' height (degrees) round the horizon: two ranges */
static float hills_el(float az, int range)
{
    if (range == 0)
        return 1.1f + 1.3f * (0.5f + 0.5f * sinf(az * 3 + 1.0f)) + 1.0f * (0.5f + 0.5f * sinf(az * 7 + 2.0f)) +
               0.5f * (0.5f + 0.5f * sinf(az * 13 + 0.3f));
    return 0.6f + 0.9f * (0.5f + 0.5f * sinf(az * 5 + 2.6f)) + 0.6f * (0.5f + 0.5f * sinf(az * 11 + 0.7f)) +
           0.3f * (0.5f + 0.5f * sinf(az * 19 + 1.9f));
}

static void build_sky(void)
{
    /* the sectors' bands to 30 degrees (each sector's box small: they cull), then the cap to the top */
    static const float elev[] = { -30, -1, 1.5f, 4, 8, 13, 20, 30 }, cap[] = { 30, 45, 65, 90 };
    const int ne = (int)(sizeof elev / sizeof elev[0]), per = 4, nsec = NSKY - 1, na = nsec * per;
    const float R = 500.0f;
    int sec;
    for (sec = 0; sec <= nsec; sec++) {
        gbatch *b = gb_get(SKY0 + sec, GT_M_SKY, GT_LOD_ALL);
        int e, a, vid[16][28], rows = sec < nsec ? ne : 4, cols = sec < nsec ? per : na;
        const float *el_of = sec < nsec ? elev : cap;
        for (e = 0; e < rows; e++)
            for (a = 0; a <= cols; a++) {
                float el = el_of[e] * GT_PI / 180, az = 2 * GT_PI * (sec < nsec ? sec * per + a : a) / (sec < nsec ? na : cols);
                float d[3], p[3], c[3], n[3];
                v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
                v3(p, d[0] * R, d[1] * R, d[2] * R);
                v3(n, -d[0], -d[1], -d[2]);
                sky_colour(d, c);
                vid[e][a] = gv(b, p, n, pack_rgb(c), 0.5f, 0.5f);
            }
        for (e = 0; e + 1 < rows; e++)
            for (a = 0; a < cols; a++) {
                int p0 = vid[e][a], p1 = vid[e][a + 1], p2 = vid[e + 1][a + 1], p3 = vid[e + 1][a];
                if (sec == nsec && e + 1 == rows - 1)
                    gtri(b, p0, p1, p2);
                else {
                    gtri(b, p0, p1, p2);
                    gtri(b, p0, p2, p3);
                }
            }
        if (sec == nsec)
            continue;
        /* the far hills: two ranges round the horizon at "infinity" with the sky, the nearer darker; violet against
         * the sun (backlit), lilac away from it, their feet in the haze */
        {
            int range;
            for (range = 0; range < 2; range++) {
                const int hp = 6;   /* (steps a sector) */
                int first = b->nv;
                for (a = 0; a <= hp; a++) {
                    float az = 2 * GT_PI * (sec * hp + a) / (nsec * hp), el, d[3], p[3], n[3], top[3], hz[3];
                    float t = gt_toward(cosf(az), sinf(az)), rr = R * (range ? 0.97f : 0.98f);
                    int k;
                    gt_horizon(t, hz);
                    for (k = 0; k < 3; k++) {
                        static const float BACK[2][3] = { { 0.70f, 0.52f, 0.62f }, { 0.58f, 0.44f, 0.58f } };
                        static const float AWAY[2][3] = { { 0.72f, 0.62f, 0.78f }, { 0.62f, 0.56f, 0.76f } };
                        top[k] = lerpf(AWAY[range][k], BACK[range][k], t * t);
                        hz[k] = lerpf(hz[k], top[k], range ? 0.35f : 0.15f);
                    }
                    el = -0.5f * GT_PI / 180;
                    v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
                    v3(p, d[0] * rr, d[1] * rr, d[2] * rr);
                    v3(n, -d[0], 0, -d[2]);
                    gv(b, p, n, pack_rgb(hz), 0.5f, 0.5f);
                    el = hills_el(az, range) * GT_PI / 180;
                    v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
                    v3(p, d[0] * rr, d[1] * rr, d[2] * rr);
                    gv(b, p, n, pack_rgb(top), 0.5f, 0.5f);
                }
                for (a = 0; a < hp; a++) {
                    int v0 = first + 2 * a;
                    gtri(b, v0, v0 + 3, v0 + 2);
                    gtri(b, v0, v0 + 1, v0 + 3);
                }
            }
        }
    }
    /* clouds: soft-edged pictures (four shapes) on the dome, more of them towards the sun; each in two halves, its
     * colours gold and peach on the sun's side and underneath, rose and lilac away from it and on top */
    {
        static const float cl[][5] = {  /* azimuth from the sun (degrees), elevation, width, height, shape */
            { -16, 10, 38, 10, 0 }, { 16, 14, 32, 12, 1 }, { 40, 7, 44, 6, 2 }, { -46, 16, 34, 11, 3 },
            { 66, 19, 38, 11, 0 }, { -92, 11, 40, 7, 2 }, { 118, 14, 34, 11, 1 }, { 165, 9, 44, 10, 0 },
            { -140, 20, 36, 12, 3 }, { 2, 23, 42, 9, 2 }, { -30, 30, 38, 12, 0 }, { 90, 33, 42, 12, 3 },
            { -75, 26, 32, 10, 1 }, { 140, 28, 40, 9, 2 }, { -4, 5.5f, 26, 5, 3 }, { 28, 21, 30, 9, 0 },
            { -62, 6.5f, 34, 6, 1 },
        };
        float sun_az = atan2f(GT_SUN_Z, GT_SUN_X);
        int c;
        for (c = 0; c < (int)(sizeof cl / sizeof cl[0]); c++) {
            float az = sun_az + cl[c][0] * GT_PI / 180, el = cl[c][1] * GT_PI / 180, w = cl[c][2] * GT_PI / 180 * 0.5f;
            float hgt = cl[c][3] * GT_PI / 180 * 0.5f, p[9][3], d[3], right[3], up[3], uv[9][2], cu[4];
            float azn = fmodf(az + 4 * GT_PI, 2 * GT_PI);
            int shape = (int)cl[c][4], k, sec = (int)(azn / (2 * GT_PI / (NSKY - 1))) % (NSKY - 1), vi[9];
            gbatch *cb = gb_get(SKY0 + sec, GT_M_CLOUDS, GT_LOD_ALL);
            cu[0] = (shape & 1) * 0.5f, cu[1] = (shape >> 1) * 0.5f, cu[2] = cu[0] + 0.5f, cu[3] = cu[1] + 0.5f;
            v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            v3(right, -sinf(az), 0, cosf(az));
            cross3(up, right, d);
            norm3(up);
            if (up[1] < 0) { up[0] = -up[0]; up[1] = -up[1]; up[2] = -up[2]; }
            /* three rows of three: the bottom (left to right as seen), the middle, the top */
            for (k = 0; k < 9; k++) {
                float sx = (k % 3) - 1.0f, sy = (k / 3) - 1.0f;
                int j;
                for (j = 0; j < 3; j++)
                    p[k][j] = (d[j] + right[j] * sx * w + up[j] * sy * hgt) * R * 0.95f;
                uv[k][0] = lerpf(cu[0], cu[2], 0.5f + 0.5f * sx);
                uv[k][1] = lerpf(cu[1], cu[3], 0.5f - 0.5f * sy);
            }
            for (k = 0; k < 9; k++) {
                float dd[3], t, lit[3], n[3];
                memcpy(dd, p[k], 12);
                norm3(dd);
                t = gt_toward(dd[0], dd[2]);
                t = t * t * t;
                {
                    /* lit from below by the low sun: gold towards it, pink away; their tops mauve */
                    float lo_c[3], hi_c[3], f = k >= 6 ? 0.0f : k >= 3 ? 0.75f : 1.0f;
                    rgb_f(rgb_mix(0xFFA8C4u, 0xFFBE5Eu, t), lo_c);
                    rgb_f(rgb_mix(0xA896CCu, 0xB8889Cu, t), hi_c);
                    lit[0] = lerpf(hi_c[0], lo_c[0], f), lit[1] = lerpf(hi_c[1], lo_c[1], f), lit[2] = lerpf(hi_c[2], lo_c[2], f);
                }
                v3(n, -d[0], -d[1], -d[2]);
                vi[k] = gv(cb, p[k], n, pack_rgb(lit), uv[k][0], uv[k][1]);
            }
            for (k = 0; k < 2; k++) {
                int r0 = k * 3, r1 = r0 + 3;
                gtri(cb, vi[r0], vi[r1], vi[r1 + 1]);
                gtri(cb, vi[r0], vi[r1 + 1], vi[r0 + 1]);
                gtri(cb, vi[r0 + 1], vi[r1 + 1], vi[r1 + 2]);
                gtri(cb, vi[r0 + 1], vi[r1 + 2], vi[r0 + 2]);
            }
        }
    }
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

static gt_model models[GT_MODELS];

static int write_pack(const char *path, const uint8_t *sunvis)
{
    pakw *w = pakw_new(1, GT_VERSION);
    gt_head h;
    gt_cell cells[ALLCELLS];
    gt_batch *bt;
    gt_vtx *vx;
    uint16_t *ix;
    gt_sprite spr[GT_SPRITES];
    size_t nv = 0, ni = 0, i, k;
    int c, nb = 0, ntri[GT_M_COUNT];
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
    memset(ntri, 0, sizeof ntri);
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
            if (b->lod != GT_LOD_NEAR)
                ntri[b->mat] += b->ni / 3;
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
            printf("towngen: model %d: %d vertices, %d triangles\n", c, b->nv, b->ni / 3);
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
    gt_horizon(1.0f, h.fog_rgb);
    h.sun_px[0] = GT_SUN_X, h.sun_px[1] = GT_SUN_Y, h.sun_px[2] = GT_SUN_Z;
    h.sky_cell = SKY0;
    h.nsky = NSKY;
    h.ninsts = (uint32_t)ninsts;
    memcpy(h.mill, land_mill, sizeof h.mill);
    sprites_get(spr);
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
        printf("towngen: %d images, %lu bytes\n", nimages, (unsigned long)total);
        free(blob);
    }
    pakw_section(w, GT_SEC_LAMPS, lamps_out, (uint32_t)(nlamps_out * sizeof(gt_lamp)));
    pakw_section(w, GT_SEC_MODELS, models, (uint32_t)sizeof models);
    pakw_section(w, GT_SEC_SUNVIS, sunvis, GT_SV_N * GT_SV_N);
    pakw_section(w, GT_SEC_INSTS, insts, (uint32_t)(ninsts * sizeof *insts));
    pakw_section(w, GT_SEC_SPRITES, spr, (uint32_t)sizeof spr);
    printf("towngen: %d cells, %d batches, %lu vertices, %lu triangles, %d images, %d lamps, %d instances\n", ALLCELLS,
           nb, (unsigned long)nv, (unsigned long)(ni / 3), nimages, nlamps_out, ninsts);
    for (c = 0; c < GT_M_COUNT; c++)
        printf("towngen: material %d: %d triangles (all and far)\n", c, ntri[c]);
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
    /* the inner cells' ground charts: a cell's whole ground on one, sharing its page with its walls (the strips'
     * and the farmland's are gtland.c's) */
    for (c = 0; c < INNER; c++) {
        float o[3], s[3] = { 1, 0, 0 }, t[3] = { 0, 0, 1 }, n[3] = { 0, 1, 0 };
        v3(o, -78 + GT_PITCH * (c % 3), 0, -78 + GT_PITCH * (c / 3));
        ground_chart[c] = chart_new(c, o, s, t, n, GT_PITCH, GT_PITCH);
        page_w[c] = page_h[c] = 256;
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
    land_build(STRIP0, LAND0, FAR0);
    build_sky();
    models_build(models);
    charts_pack(PAGED);
    bake_init();
    bake_pages(PAGED);
    bake_vertices();
    bake_insts(insts, ninsts);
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
