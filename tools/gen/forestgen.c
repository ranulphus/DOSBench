/* forestgen.c - GFORS's content (docs/glosbench.md): a forest valley in the early morning, made on the host and
 * written to GFORS.PAK (src/glbench/gfors.h). Deterministic: the same pack every run, on every host.
 *
 *   the land     a valley running east to west, its stream meandering down the floor over three small falls;
 *                wooded slopes with spurs and gullies; a clearing on the south side; a hiking path along the north
 *                bank, over a footbridge, through the clearing (a dry-stone wall with a stile across it) and past a
 *                ruined chapel; the detailed land in 10 x 8 chunks at three levels of detail, the far land round
 *                it to 2.6 km (ridges, the valley going on west) under a forest roof, far trees on it
 *   the things   1,800 or so trees (spruce, beech, birch), ferns, patches of grass and of meadow (instances the test
 *                draws by distance), boulders and stream stones, fallen logs, the chapel, the bridge, the wall
 *   the ground   each vertex's mix of grass, moss and rock over the litter; a macro texture over the whole detailed
 *                land: the shade under the canopy, the path, the wet banks
 *   the sky      a dome the test colours itself
 *
 *   usage: forestgen OUT.PAK */
#include "fg.h"
#include "pakw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- The plan's features -------------------------------------------------------------------------------- */
#define CLEAR_X 40.0f
#define CLEAR_Z 46.0f
#define CLEAR_R 21.0f
#define CHAPEL_X 27.5f                  /* at the clearing's west edge, by the wall */
#define CHAPEL_Z 52.0f
#define BRIDGE_X (-20.0f)
#define BRIDGE_LEN 9.4f

static float path_pts[400][3];                  /* the path's middle line, every metre or so (x, y, z) */
static int npath;
static float wall_pts[8][3];
static int nwall;
static float stile_at[3], stile_yaw;
static float bridge_a[3], bridge_b[3];
static float chapel_y;
static int chapel_set;                          /* (chapel_y found: the land flattens round it) */

/* distance from (x, z) to the path's middle line, and the path's height there */
static float path_dist(float x, float z, float *py)
{
    float best = 1e9f, by = 0;
    int i;
    for (i = 0; i + 1 < npath; i++) {
        float ax = path_pts[i][0], az = path_pts[i][2], dx = path_pts[i + 1][0] - ax, dz = path_pts[i + 1][2] - az;
        float l2 = dx * dx + dz * dz, t = l2 > 0 ? ((x - ax) * dx + (z - az) * dz) / l2 : 0, ex, ez, d;
        if (fabsf(x - ax) > 40 && fabsf(x - path_pts[i + 1][0]) > 40)
            continue;
        t = clampf(t, 0, 1);
        ex = ax + dx * t - x, ez = az + dz * t - z;
        d = ex * ex + ez * ez;
        if (d < best)
            best = d, by = path_pts[i][1] + (path_pts[i + 1][1] - path_pts[i][1]) * t;
    }
    if (py)
        *py = by;
    return sqrtf(best);
}

static float wall_dist(float x, float z)
{
    float best = 1e9f;
    int i;
    for (i = 0; i + 1 < nwall; i++) {
        float ax = wall_pts[i][0], az = wall_pts[i][2], dx = wall_pts[i + 1][0] - ax, dz = wall_pts[i + 1][2] - az;
        float l2 = dx * dx + dz * dz, t = clampf(((x - ax) * dx + (z - az) * dz) / l2, 0, 1);
        float ex = ax + dx * t - x, ez = az + dz * t - z;
        best = fminf(best, ex * ex + ez * ez);
    }
    return sqrtf(best);
}

/* ---- The land --------------------------------------------------------------------------------------------- */
/* the valley without its stream, path or flattened places */
static float valley(float x, float z)
{
    float zc = gf_stream_z(x), d = fabsf(z - zc), W = 13.0f + 5.0f * sinf(x * 0.021f + 1.0f), r = fmaxf(0, d - W);
    float wall, hum, bumps, ridges = 0, y;
    wall = r < 140 ? 0.40f * r + 0.0018f * r * r : 91.28f + 0.16f * (r - 140);
    if (z > zc)                                 /* the south side lower in the east: the sun's way up the valley */
        wall *= lerpf(1.0f, 0.55f, smoothstepf(-20, 220, x));
    else
        wall *= lerpf(1.0f, 0.85f, smoothstepf(0, 300, x));
    hum = (fbm(x / 45.0f + 100, z / 45.0f + 100, 4, 0, 11) - 0.5f) * 14.0f * smoothstepf(0, 30, r);
    bumps = (fbm(x / 9.0f + 50, z / 9.0f + 50, 3, 0, 12) - 0.5f) * 1.3f;
    if (r > 60) {                               /* far: ridges standing up out of the slopes */
        float n = fbm(x / 520.0f + 30, z / 520.0f + 30, 5, 0, 13), m = 1 - fabsf(2 * n - 1);
        float n2 = fbm(x / 170.0f + 70, z / 170.0f + 70, 4, 0, 14), m2 = 1 - fabsf(2 * n2 - 1);
        float n3 = fbm(x / 55.0f + 11, z / 55.0f + 11, 3, 0, 15), m3 = 1 - fabsf(2 * n3 - 1);
        ridges = (m * m * 150.0f + m2 * m2 * 45.0f + m3 * m3 * 14.0f - 64.0f) * smoothstepf(60, 360, r);
    }
    y = gf_floor_y(x) + wall + hum + bumps + ridges + 0.7f * smoothstepf(2, W, d);
    return y;
}

/* how far into the clearing (1 inside, 0 outside its ragged edge) */
static float clearing(float x, float z)
{
    float dx = x - CLEAR_X, dz = z - CLEAR_Z, d = sqrtf(dx * dx + dz * dz), a = atan2f(dz, dx);
    float edge = CLEAR_R + 4.0f * sinf(a * 3 + 1) + 2.5f * sinf(a * 7 + 2);
    return 1 - smoothstepf(edge - 4, edge + 3, d);
}

static float chapel_mask(float x, float z)
{
    float dx = fabsf(x - CHAPEL_X) - 7.5f, dz = fabsf(z - CHAPEL_Z) - 4.5f;
    float d = sqrtf(fmaxf(dx, 0) * fmaxf(dx, 0) + fmaxf(dz, 0) * fmaxf(dz, 0));
    return 1 - smoothstepf(0.5f, 7.0f, d);
}

/* the ground's height without the path (the path's own heights come from this) */
static float land_base(float x, float z)
{
    float y = valley(x, z), cm, km;
    cm = clearing(x, z);
    if (cm > 0) {                               /* the clearing: a bench in the slope, tipped towards the sun */
        float yc = valley(CLEAR_X, CLEAR_Z);
        float plane = yc - (x - CLEAR_X) * 0.02f + (z - CLEAR_Z) * 0.09f;
        y = lerpf(y, lerpf(plane, y, 0.3f), cm);
    }
    if (!chapel_set)
        return y;
    km = chapel_mask(x, z);
    if (km > 0)
        y = lerpf(y, chapel_y, km);
    return y;
}

static float stream_carve(float x, float z, float y)
{
    float d = fabsf(z - gf_stream_z(x)), bed = gf_floor_y(x) - 1.0f - 0.25f * (1 - smoothstepf(0, 1.5f, d));
    float t = smoothstepf(GF_STREAM_HALF - 1.1f, GF_STREAM_HALF + 1.6f, d);
    return lerpf(bed, y, t);
}

/* the ground everywhere */
static float land_h(float x, float z)
{
    float y = land_base(x, z), py, pd;
    if (npath) {
        pd = path_dist(x, z, &py);
        if (pd < 4.0f)                          /* the path cut into the slope: a bench */
            y = lerpf(py - 0.06f, y, smoothstepf(0.9f, 3.6f, pd));
    }
    return stream_carve(x, z, y);
}

static void land_normal(float x, float z, float *n)
{
    const float e = 0.8f;
    v3(n, land_h(x - e, z) - land_h(x + e, z), 2 * e, land_h(x, z - e) - land_h(x, z + e));
    norm3(n);
}

/* ---- The canopy: where the trees stand, for the ground's shade and mix -------------------------------------- */
#define COVER_N 256
static float cover[COVER_N][COVER_N];          /* over the detailed land and 40 m past it: 0 open, 1 deep shade */
static float cover_at(float x, float z)
{
    float gx = (x + GF_HALF_X + 40) / (2 * GF_HALF_X + 80) * COVER_N - 0.5f;
    float gz = (z + GF_HALF_Z + 40) / (2 * GF_HALF_Z + 80) * COVER_N - 0.5f;
    int ix = (int)floorf(gx), iz = (int)floorf(gz);
    float fx = gx - ix, fz = gz - iz;
    if (ix < 0 || iz < 0 || ix >= COVER_N - 1 || iz >= COVER_N - 1)
        return 0.6f;
    return (cover[iz][ix] * (1 - fx) + cover[iz][ix + 1] * fx) * (1 - fz) +
           (cover[iz + 1][ix] * (1 - fx) + cover[iz + 1][ix + 1] * fx) * fz;
}

/* the ground's mix at (x, z): grass, moss, rock (the rest litter) */
static void ground_mix(float x, float z, float *g, float *m, float *r)
{
    float n[3], d = fabsf(z - gf_stream_z(x)), c = cover_at(x, z), pd = path_dist(x, z, NULL);
    float noise = fbm(x / 14.0f, z / 14.0f, 3, 0, 21), steep;
    land_normal(x, z, n);
    steep = 1 - n[1];
    *g = clampf((1 - c * 1.25f) * 0.9f + (noise - 0.5f) * 0.6f, 0, 1);
    *g = fmaxf(*g, clearing(x, z));
    *g = fmaxf(*g, 0.8f * smoothstepf(2.5f, 4.0f, d) * (1 - smoothstepf(7, 13, d)));
    *g *= smoothstepf(0.7f, 1.6f, pd);          /* the path: litter and earth */
    *m = clampf((c - 0.4f) * 1.4f * smoothstepf(0.45f, 0.75f, fbm(x / 9.0f, z / 9.0f, 3, 0, 22)), 0, 1);
    *m = fmaxf(*m, 0.75f * (1 - smoothstepf(4, 7, d)) * smoothstepf(GF_STREAM_HALF - 0.5f, GF_STREAM_HALF + 0.6f, d));
    *r = clampf((steep - 0.42f) * 3.0f, 0, 1);
    *r = fmaxf(*r, 1 - smoothstepf(GF_STREAM_HALF - 1.0f, GF_STREAM_HALF + 0.2f, d));    /* the bed: stones */
    if (*g + *m + *r > 1) {
        float s = *g + *m + *r;
        *g /= s, *m /= s, *r /= s;
    }
    if (chapel_mask(x, z) > 0.5f)               /* the chapel's floor: grass and moss over rubble */
        *g = 0.5f, *m = 0.35f, *r = 0.15f;
}

/* ---- Placing -------------------------------------------------------------------------------------------- */
static gf_inst *insts;
static int ninsts, capinsts;

static gf_inst *inst_new(int kind, float x, float y, float z)
{
    gf_inst *in;
    if (ninsts == capinsts) {
        capinsts = capinsts ? capinsts * 2 : 1024;
        insts = (gf_inst *)realloc(insts, (size_t)capinsts * sizeof *insts);
    }
    in = &insts[ninsts++];
    memset(in, 0, sizeof *in);
    in->kind = (uint8_t)kind;
    v3(in->pos, x, y, z);
    return in;
}

static int chunk_of(float x, float z)
{
    int cx = (int)floorf((x + GF_HALF_X) / GF_CHUNK), cz = (int)floorf((z + GF_HALF_Z) / GF_CHUNK);
    cx = cx < 0 ? 0 : cx >= GF_CX ? GF_CX - 1 : cx;
    cz = cz < 0 ? 0 : cz >= GF_CZ ? GF_CZ - 1 : cz;
    return cz * GF_CX + cx;
}

/* where nothing big may stand: the stream, the path, the clearing, the chapel, the bridge, the wall */
static int kept_clear(float x, float z, float margin)
{
    float d = fabsf(z - gf_stream_z(x));
    if (d < GF_STREAM_HALF + 1.5f + margin * 0.5f)
        return 1;
    if (path_dist(x, z, NULL) < 2.6f + margin)
        return 1;
    if (clearing(x, z) > 0.35f)
        return 1;
    if (chapel_mask(x, z) > 0.05f || (x - CHAPEL_X) * (x - CHAPEL_X) + (z - CHAPEL_Z) * (z - CHAPEL_Z) < 15.0f * 15.0f)
        return 1;
    if (fabsf(x - BRIDGE_X) < 7 && d < 9)
        return 1;
    if (nwall && wall_dist(x, z) < 2.2f + margin * 0.5f)
        return 1;
    return 0;
}

/* ---- The story's camera: keys every GF_KEY_DT s (gfors.h), and a corridor along it kept clear -------------- */
static gf_key keys[GF_NKEYS];
static float cam_pts[2048][4];                  /* the eye every 0.4 s: x, y, z, its height over the ground */
static int ncam;

static void key(int k, float ex, float ez, float eh, float ax, float az, float ah, float fov)
{
    v3(keys[k].eye, ex, land_h(ex, ez) + eh, ez);
    v3(keys[k].at, ax, land_h(ax, az) + ah, az);
    keys[k].fov = fov;
}

static void make_camera(void)
{
    float bz = gf_stream_z(BRIDGE_X), deck = bridge_a[1];
    float ax = bridge_b[0] - bridge_a[0], az = bridge_b[2] - bridge_a[2], l = sqrtf(ax * ax + az * az);
    int i;
    ax /= l, az /= l;
    (void)bz;
    /* low by the stream in the mist below the east fall, looking downstream, the sun behind */
    key(0, 40.5f, gf_stream_z(40.5f) + 3.3f, 1.0f, 30.0f, gf_stream_z(30) + 0.6f, -0.6f, 60);
    key(1, 38.5f, gf_stream_z(38.5f) + 3.6f, 1.2f, 22.0f, gf_stream_z(22) - 1.5f, 0.2f, 60);
    /* turning to the north bank across it, lit by the sun from behind */
    key(2, 37.0f, gf_stream_z(37) + 4.4f, 1.6f, 28.0f, gf_stream_z(28) - 13.0f, 3.5f, 60);
    /* up the south bank, the forest lit from behind */
    key(3, 37.0f, 23.0f, 1.7f, 20.0f, 31.0f, 1.2f, 60);
    /* the clearing: a look east into the sun through the trees at its edge, then across the sunlit meadow */
    key(4, 36.5f, 33.0f, 1.7f, 58.0f, 35.0f, 4.0f, 60);
    key(5, 38.0f, 40.0f, 1.7f, 41.0f, 60.0f, 0.8f, 60);
    /* the chapel: its east gable full in the sun, its north wall; over the stile in the wall */
    key(6, 43.0f, 47.5f, 1.7f, 30.0f, 52.0f, 3.2f, 60);
    key(7, 37.5f, 44.8f, 1.8f, 24.0f, 50.0f, 2.2f, 60);
    key(8, 21.4f, 37.5f, 2.4f, 6.0f, 31.0f, 0.8f, 60);
    /* down through the trees to the footbridge and over it */
    key(9, 3.0f, 30.0f, 1.7f, -12.0f, 18.0f, 1.0f, 60);
    key(10, -12.0f, 21.0f, 1.7f, bridge_b[0], bridge_b[2] - 2.0f, 1.0f, 60);
    key(11, bridge_a[0] + ax * 1.0f, bridge_a[2] + az * 1.0f, deck - land_h(bridge_a[0] + ax, bridge_a[2] + az) + 1.65f,
        -32.0f, gf_stream_z(-32) - 10.0f, 1.5f, 60);
    /* on the north bank below the second fall: the fall, the bridge behind it, into the sun */
    key(12, -37.4f, gf_stream_z(-37.4f) - 4.6f, 1.5f, -34.6f, gf_stream_z(-34.6f) + 0.3f, 0.2f, 58);
    /* west along the north bank under the trees, the sun from behind; a look south across the stream, side-lit */
    key(13, -51.0f, gf_stream_z(-51) - 8.0f, 1.65f, -67.0f, gf_stream_z(-67) - 16.0f, 3.0f, 60);
    key(14, -61.0f, gf_stream_z(-61) - 8.4f, 1.65f, -60.0f, gf_stream_z(-60) + 14.0f, 3.0f, 60);
    /* up over the canopy, the misty valley going on west to the ridges, the sun behind */
    key(15, -70.0f, gf_stream_z(-70) - 5.0f, 20.0f, -165.0f, -15.0f, 0.0f, 58);
    key(16, -82.0f, gf_stream_z(-82) - 2.0f, 42.0f, -275.0f, -30.0f, -12.0f, 54);
    /* sample the eye's path (as the test interpolates it) */
    ncam = 0;
    for (i = 0; i < GF_NKEYS - 1; i++) {
        int j;
        for (j = 0; j < 6; j++) {
            float u = j / 6.0f, e[3];
            const float *p0 = keys[i > 0 ? i - 1 : 0].eye, *p1 = keys[i].eye, *p2 = keys[i + 1].eye;
            const float *p3 = keys[i + 2 < GF_NKEYS ? i + 2 : GF_NKEYS - 1].eye;
            int c;
            for (c = 0; c < 3; c++)
                e[c] = 0.5f * ((2 * p1[c]) + (-p0[c] + p2[c]) * u + (2 * p0[c] - 5 * p1[c] + 4 * p2[c] - p3[c]) * u * u +
                               (-p0[c] + 3 * p1[c] - 3 * p2[c] + p3[c]) * u * u * u);
            cam_pts[ncam][0] = e[0], cam_pts[ncam][1] = e[1], cam_pts[ncam][2] = e[2];
            cam_pts[ncam][3] = e[1] - land_h(e[0], e[2]);
            ncam++;
        }
    }
}

/* whether something of radius r and height h at (x, z) stands in the camera's way */
static int in_corridor(float x, float z, float r, float h)
{
    int i;
    for (i = 0; i < ncam; i++) {
        float dx = cam_pts[i][0] - x, dz = cam_pts[i][2] - z, d = sqrtf(dx * dx + dz * dz), hc = cam_pts[i][3];
        float need = hc > h + 2.0f ? 0.0f : r + 0.6f + (hc > 2.5f ? fminf(7.0f, (hc - 2.5f) * 0.7f) : 0);
        if (d < need)
            return 1;
    }
    return 0;
}

static void place_trees(void)
{
    rng r = { 9001 };
    const float sp = 7.2f;
    float x, z;
    int ix = 0;
    for (z = -GF_HALF_Z - 10; z < GF_HALF_Z + 10; z += sp)
        for (x = -GF_HALF_X - 10, ix = 0; x < GF_HALF_X + 10; x += sp, ix++) {
            float px = x + rng_range(&r, -0.42f, 0.42f) * sp, pz = z + rng_range(&r, -0.42f, 0.42f) * sp;
            float d = fabsf(pz - gf_stream_z(px)), keep, pick = rng_f(&r), gap, h;
            int kind;
            gf_inst *in;
            if (kept_clear(px, pz, 0) || in_corridor(px, pz, 7.2f, 26.0f))
                continue;
            {                                   /* the clearing's gap towards the sun: it lies in full sun */
                float hx = GF_SUN_X, hz = GF_SUN_Z, hl = sqrtf(hx * hx + hz * hz), ax, pr;
                hx /= hl, hz /= hl;
                ax = (px - CLEAR_X) * hx + (pz - CLEAR_Z) * hz;
                pr = fabsf((px - CLEAR_X) * hz - (pz - CLEAR_Z) * hx);
                if (ax > 0 && ax < 85.0f && pr < CLEAR_R * 0.85f + ax * 0.12f)
                    continue;
            }
            gap = fbm(px / 38.0f, pz / 38.0f, 3, 0, 31);
            keep = d < 16 ? 0.55f : 0.86f;
            keep *= smoothstepf(0.28f, 0.42f, gap);  /* glades: light pockets */
            keep *= 1 - 0.7f * smoothstepf(0, 10, CLEAR_R + 10 - sqrtf((px - CLEAR_X) * (px - CLEAR_X) +
                                                                       (pz - CLEAR_Z) * (pz - CLEAR_Z)));
            if (rng_f(&r) > keep)
                continue;
            if (d < 15 && pick < 0.6f)
                kind = GF_IN_BIRCH;
            else {
                float sprucy = clampf(0.35f + (pz < gf_stream_z(px) ? 0.25f : -0.05f) + (d - 30) / 120.0f +
                                      (fbm(px / 60.0f, pz / 60.0f, 2, 0, 32) - 0.5f) * 0.9f, 0.05f, 0.95f);
                kind = pick < sprucy ? GF_IN_SPRUCE : rng_f(&r) < 0.18f ? GF_IN_BIRCH : GF_IN_BEECH;
            }
            h = kind == GF_IN_SPRUCE ? rng_range(&r, 16, 27) : kind == GF_IN_BEECH ? rng_range(&r, 15, 23)
                                                                                   : rng_range(&r, 11, 18);
            in = inst_new(kind, px, land_h(px, pz), pz);
            in->scale = h;
            in->yaw = rng_f(&r) * 2 * FG_PI;
            in->phase = rng_f(&r);
            in->tint = (uint8_t)rng_int(&r, 256);
            in->radius = kind == GF_IN_SPRUCE ? 0.56f * h : 0.62f * h;
            in->mid = (kind == GF_IN_SPRUCE ? 0.5f : 0.58f) * h;
            {                                   /* its shade on the ground's canopy map */
                float cr = kind == GF_IN_SPRUCE ? 4.2f : kind == GF_IN_BEECH ? 6.5f : 3.8f;
                int gx0 = (int)((px - cr + GF_HALF_X + 40) / (2 * GF_HALF_X + 80) * COVER_N);
                int gz0 = (int)((pz - cr + GF_HALF_Z + 40) / (2 * GF_HALF_Z + 80) * COVER_N), gx, gz;
                for (gz = gz0; gz <= gz0 + (int)(2 * cr / ((2 * GF_HALF_Z + 80) / COVER_N)) + 1; gz++)
                    for (gx = gx0; gx <= gx0 + (int)(2 * cr / ((2 * GF_HALF_X + 80) / COVER_N)) + 1; gx++) {
                        float wx = (gx + 0.5f) / COVER_N * (2 * GF_HALF_X + 80) - GF_HALF_X - 40;
                        float wz = (gz + 0.5f) / COVER_N * (2 * GF_HALF_Z + 80) - GF_HALF_Z - 40;
                        float dd = sqrtf((wx - px) * (wx - px) + (wz - pz) * (wz - pz));
                        if (gx >= 0 && gz >= 0 && gx < COVER_N && gz < COVER_N && dd < cr)
                            cover[gz][gx] = fminf(1.0f, cover[gz][gx] + 0.55f * (1 - dd / cr));
                    }
            }
        }
}

static void place_plants(void)
{
    rng r = { 9101 };
    float x, z;
    /* ferns: under the trees, along the path and the stream */
    for (z = -GF_HALF_Z; z < GF_HALF_Z; z += 2.6f)
        for (x = -GF_HALF_X; x < GF_HALF_X; x += 2.6f) {
            float px = x + rng_range(&r, 0, 2.6f), pz = z + rng_range(&r, 0, 2.6f), d = fabsf(pz - gf_stream_z(px));
            float pd = path_dist(px, pz, NULL), want, n[3];
            gf_inst *in;
            if (d < GF_STREAM_HALF + 0.8f || pd < 1.1f || clearing(px, pz) > 0.6f || chapel_mask(px, pz) > 0.3f ||
                (nwall && wall_dist(px, pz) < 0.9f) || (fabsf(px - BRIDGE_X) < 3.5f && d < 7))
                continue;
            if (in_corridor(px, pz, 0.5f, 1.0f))
                continue;
            land_normal(px, pz, n);
            want = smoothstepf(0.45f, 0.68f, fbm(px / 18.0f, pz / 18.0f, 3, 0, 41)) * (0.35f + 0.65f * cover_at(px, pz));
            want = fmaxf(want, 0.6f * (1 - smoothstepf(2.0f, 4.5f, pd)) * smoothstepf(0.4f, 0.6f, fbm(px / 7.0f, pz / 7.0f, 2, 0, 42)));
            want = fmaxf(want, 0.4f * (1 - smoothstepf(5, 9, d)) * smoothstepf(0.35f, 0.65f, fbm(px / 6.0f, pz / 6.0f, 2, 0, 43)));
            if (n[1] < 0.75f || rng_f(&r) > want)
                continue;
            in = inst_new(GF_IN_FERN, px, land_h(px, pz) - 0.05f, pz);
            in->var = (uint8_t)(rng_f(&r) < 0.35f);
            in->scale = rng_range(&r, 0.75f, 1.3f) * (in->var ? 0.85f : 1.0f);
            in->yaw = rng_f(&r) * 2 * FG_PI;
            in->phase = rng_f(&r);
            in->tint = (uint8_t)rng_int(&r, 256);
            in->radius = 1.4f * in->scale;
            in->mid = 0.4f * in->scale;
        }
    /* patches of grass where the ground is grassy; meadow in the clearing */
    for (z = -GF_HALF_Z; z < GF_HALF_Z; z += GF_PATCH)
        for (x = -GF_HALF_X; x < GF_HALF_X; x += GF_PATCH) {
            float g, m, rk, cx = x + GF_PATCH / 2, cz = z + GF_PATCH / 2, y0, cm = clearing(cx, cz);
            gf_inst *in;
            int k;
            ground_mix(cx, cz, &g, &m, &rk);
            if (g < 0.45f || rk > 0.4f || rng_f(&r) > g)
                continue;
            if (path_dist(cx, cz, NULL) < 2.0f || chapel_mask(cx, cz) > 0.6f)
                continue;
            {                                   /* every corner grassy too */
                float g2, m2, r2;
                int q, ok = 1;
                for (q = 0; q < 4 && ok; q++) {
                    ground_mix(x + (q & 1) * GF_PATCH, z + (q >> 1) * GF_PATCH, &g2, &m2, &r2);
                    ok = g2 > 0.3f && r2 < 0.5f;
                }
                if (!ok)
                    continue;
            }
            y0 = land_h(x, z);
            in = inst_new(cm > 0.55f ? GF_IN_MEADOW : GF_IN_GRASS, x, y0, z);
            in->scale = 1;
            in->phase = rng_f(&r);
            in->tint = (uint8_t)rng_int(&r, 256);
            for (k = 0; k < 4; k++)
                in->h[k] = land_h(x + (k & 1) * GF_PATCH, z + (k >> 1) * GF_PATCH) - y0;
            in->radius = 3.2f;
            in->mid = 0.3f + 0.25f * (in->h[0] + in->h[1] + in->h[2] + in->h[3]);
        }
}

/* ---- Meshes of the land ------------------------------------------------------------------------------------ */
static uint32_t mix_rgba(float x, float z)
{
    float g, m, r;
    ground_mix(x, z, &g, &m, &r);
    return (uint32_t)(g * 255 + 0.5f) << 24 | (uint32_t)(m * 255 + 0.5f) << 16 | (uint32_t)(r * 255 + 0.5f) << 8 | 255u;
}

/* a chunk of the detailed land at level 0 (2.5 m) or 1 (5 m); level 2 (10 m) a block of 2 x 2 chunks (cx, cz even) */
static void land_chunk(int cx, int cz, int lod)
{
    fmesh *m = fm_new(GF_K_STATIC, GF_M_GROUND, 0, lod == 1 ? GF_MF_LOD1 : lod == 2 ? GF_MF_LOD2 : 0,
                      lod == 2 ? (cz / 2) * (GF_CX / 2) + cx / 2 : cz * GF_CX + cx);
    int n = lod == 0 ? 16 : lod == 1 ? 8 : 8, i, j, e;
    float x0 = -GF_HALF_X + cx * GF_CHUNK, z0 = -GF_HALF_Z + cz * GF_CHUNK, step = GF_CHUNK * (lod == 2 ? 2 : 1) / n;
    if (lod > 0)
        m->flags |= GF_MF_OCC;
    for (j = 0; j <= n; j++)
        for (i = 0; i <= n; i++) {
            float x = x0 + i * step, z = z0 + j * step, p[3], nr[3];
            v3(p, x, land_h(x, z), z);
            land_normal(x, z, nr);
            fm_v(m, p, nr, mix_rgba(x, z), 0, 0);
        }
    for (j = 0; j < n; j++)
        for (i = 0; i < n; i++) {
            int a = j * (n + 1) + i;
            /* the diagonal along the slope's fall: fewer creases across the stream */
            fm_quad(m, a, a + n + 1, a + n + 2, a + 1);
        }
    for (e = 0; e < 4; e++)                     /* skirts down each edge: no cracks between levels */
        for (i = 0; i < n; i++) {
            int a, b, base = m->nv;
            float p[3];
            switch (e) {
            case 0: a = i, b = i + 1; break;                             /* north */
            case 1: a = i * (n + 1) + n, b = (i + 1) * (n + 1) + n; break;  /* east */
            case 2: a = n * (n + 1) + i + 1, b = n * (n + 1) + i; break;    /* south */
            default: a = (i + 1) * (n + 1), b = i * (n + 1); break;          /* west */
            }
            memcpy(p, m->v[a].pos, sizeof p);
            p[1] -= 2.5f;
            fm_v(m, p, m->v[a].nrm, 0x00FF00FFu, 0, 0);
            memcpy(p, m->v[b].pos, sizeof p);
            p[1] -= 2.5f;
            fm_v(m, p, m->v[b].nrm, 0x00FF00FFu, 0, 0);
            fm_quad(m, a, base, base + 1, b);
        }
}

/* the far land: a grid denser near the middle, its cells inside the detailed land left out; raised by the forest's
 * roof (its trees' height) away from the detailed land. Its lines: the detailed land's chunk edges inside, then
 * outwards from its edge 8 m apart, a step 12% longer each time, to GF_FAR. */
static int far_coords(float *o, float half, float chunk)
{
    float tmp[64], p = half, step = 8;
    int n = 0, m = 0, i;
    while (p < GF_FAR && m < 62) {
        tmp[m++] = p;
        p += step;
        step *= 1.13f;
    }
    tmp[m++] = GF_FAR;
    for (i = m - 1; i >= 0; i--)
        o[n++] = -tmp[i];
    for (p = -half + chunk; p < half - 1; p += chunk)
        o[n++] = p;
    for (i = 0; i < m; i++)
        o[n++] = tmp[i];
    return n;
}

static float roof_h(float x, float z)
{
    float bx = fmaxf(fabsf(x) - GF_HALF_X, 0), bz = fmaxf(fabsf(z) - GF_HALF_Z, 0), b = sqrtf(bx * bx + bz * bz);
    float d = fabsf(z - gf_stream_z(x));
    return (14.0f + 6.0f * fbm(x / 30.0f, z / 30.0f, 2, 0, 51)) * smoothstepf(10, 70, b) * smoothstepf(8, 30, d);
}

/* the far land's colour (half of it neutral: the program doubles it): the forest's mix (darker spruce, lighter
 * broadleaf), clearings, rock bands where it is steep */
static uint32_t far_tint(float x, float y, float z, const float *n)
{
    float mix = smoothstepf(0.35f, 0.65f, fbm(x / 220.0f + 3, z / 220.0f, 3, 0, 81));
    float clear = smoothstepf(0.6f, 0.66f, fbm(x / 95.0f + 9, z / 95.0f, 3, 0, 82)) * smoothstepf(0.72f, 0.85f, n[1]);
    float rock = smoothstepf(0.86f, 0.72f, n[1]) * smoothstepf(0.45f, 0.8f, 0.5f + 0.5f * sinf(y * 0.11f + 6 * fbm(x / 60.0f, z / 60.0f, 2, 0, 83)));
    float rgb[3];
    float dk = fbm(x / 45.0f + 21, z / 45.0f, 2, 0, 84);        /* (groves darker and lighter) */
    rgb[0] = lerpf(0.36f, 0.62f, mix), rgb[1] = lerpf(0.42f, 0.58f, mix), rgb[2] = lerpf(0.48f, 0.40f, mix);
    rgb[0] *= 0.8f + 0.4f * dk, rgb[1] *= 0.8f + 0.4f * dk, rgb[2] *= 0.8f + 0.4f * dk;
    rgb[0] = lerpf(rgb[0], 0.95f, clear), rgb[1] = lerpf(rgb[1], 0.95f, clear), rgb[2] = lerpf(rgb[2], 0.55f, clear);
    rgb[0] = lerpf(rgb[0], 1.0f, rock), rgb[1] = lerpf(rgb[1], 1.0f, rock), rgb[2] = lerpf(rgb[2], 1.0f, rock);
    return (uint32_t)(clampf(rgb[0], 0, 1) * 255) << 24 | (uint32_t)(clampf(rgb[1], 0, 1) * 255) << 16 |
           (uint32_t)(clampf(rgb[2], 0, 1) * 255) << 8 | (uint32_t)(clampf(rock, 0, 1) * 255);
}

static void far_land(void)
{
    static float xs[160], zs[160];
    const int S = 7;
    int nx = far_coords(xs, GF_HALF_X, GF_CHUNK), nz = far_coords(zs, GF_HALF_Z, GF_CHUNK), i, j, si, sj;
    for (sj = 0; sj < S; sj++)
        for (si = 0; si < S; si++) {
            fmesh *m = fm_new(GF_K_STATIC, GF_M_FAR, 0, GF_MF_OCC, -1);
            int i0 = si * (nx - 1) / S, i1 = (si + 1) * (nx - 1) / S, j0 = sj * (nz - 1) / S, j1 = (sj + 1) * (nz - 1) / S;
            int w = i1 - i0 + 1;
            for (j = j0; j <= j1; j++)
                for (i = i0; i <= i1; i++) {
                    float x = xs[i], z = zs[j], p[3], nr[3], e = fmaxf(2.0f, (xs[i < nx - 1 ? i + 1 : i] - xs[i > 0 ? i - 1 : i]) * 0.25f);
                    int inside = fabsf(x) < GF_HALF_X - 0.1f && fabsf(z) < GF_HALF_Z - 0.1f;
                    float y = (inside ? valley(x, z) : land_h(x, z)) + roof_h(x, z);
                    v3(nr, (valley(x - e, z) + roof_h(x - e, z)) - (valley(x + e, z) + roof_h(x + e, z)), 2 * e,
                       (valley(x, z - e) + roof_h(x, z - e)) - (valley(x, z + e) + roof_h(x, z + e)));
                    norm3(nr);
                    v3(p, x, y, z);
                    fm_v(m, p, nr, far_tint(x, y, z, nr), 0, 0);
                }
            for (j = j0; j < j1; j++)
                for (i = i0; i < i1; i++) {
                    int a = (j - j0) * w + (i - i0);
                    float mx = (xs[i] + xs[i + 1]) * 0.5f, mz = (zs[j] + zs[j + 1]) * 0.5f;
                    if (fabsf(mx) < GF_HALF_X && fabsf(mz) < GF_HALF_Z)
                        continue;               /* (the detailed land's) */
                    fm_quad(m, a, a + w, a + w + 1, a + 1);
                }
            if (!m->ni) {                       /* (a sector wholly inside: none) */
                free(m->v);
                nmeshes--;
            }
        }
    /* far trees on it: cards standing out of the roof, thinning with distance */
    {
        rng r = { 9201 };
        int k, made = 0;
        fmesh *cards[16];
        for (k = 0; k < 16; k++)
            cards[k] = fm_new(GF_K_STATIC, GF_M_FARCARD, 0, GF_MF_OCC, -1);
        for (k = 0; k < 40000 && made < 1150; k++) {
            float a = rng_f(&r) * 2 * FG_PI, d = 230 + powf(rng_f(&r), 1.6f) * 1300, x = cosf(a) * d * 1.15f, z = sinf(a) * d;
            float y, h, s[3], cv, roof;
            uint32_t tint_c;
            int sec, kind, q;
            const float *cell;
            if (fabsf(x) < GF_HALF_X + 25 && fabsf(z) < GF_HALF_Z + 25)
                continue;
            roof = roof_h(x, z);
            if (roof < 8)
                continue;
            cv = fbm(x / 80.0f, z / 80.0f, 2, 0, 52);
            if (rng_f(&r) > 0.35f + cv * 0.6f)
                continue;
            y = valley(x, z) + roof * 0.35f;
            kind = rng_f(&r) < 0.62f ? 0 : 1;
            {
                static const int spr[3] = { GF_FA_FAR_SPRUCE, GF_FA_FAR_SPRUCE2, GF_FA_FAR_SPRUCE3 };
                cell = fa_cells[kind ? GF_FA_FAR_BROAD : spr[rng_int(&r, 3)]];
            }
            h = (kind ? 21.0f : 26.0f) * rng_range(&r, 0.55f, 1.5f);
            sec = ((x > 0) + 2 * (z > 0)) * 4 + (d < 500 ? 0 : d < 800 ? 1 : d < 1100 ? 2 : 3);
            {
                float tv = rng_range(&r, 0.78f, 1.12f), hue = rng_range(&r, -0.08f, 0.08f);
                tint_c = (uint32_t)(clampf(tv * (1 + hue), 0, 1) * 255) << 24 | (uint32_t)(clampf(tv, 0, 1) * 255) << 16 |
                         (uint32_t)(clampf(tv * (1 - hue), 0, 1) * 255) << 8 | 255u;
            }
            for (q = 0; q < 2; q++) {
                float ang = rng_f(&r) * FG_PI + q * FG_PI * 0.5f, p[3], nn[3] = { 0, 1, 0 };
                int b0 = cards[sec]->nv, vi;
                v3(s, cosf(ang) * h * 0.5f, 0, sinf(ang) * h * 0.5f);
                for (vi = 0; vi < 4; vi++) {
                    float sx = vi == 0 || vi == 3 ? -1.0f : 1.0f, up = vi >= 2 ? 1.0f : 0.0f;
                    v3(p, x + s[0] * sx, y + up * h, z + s[2] * sx);
                    v3(nn, -s[2] * 0.3f / h, 1, s[0] * 0.3f / h);
                    norm3(nn);
                    fm_v(cards[sec], p, nn, tint_c, sx < 0 ? cell[0] : cell[2], up > 0 ? cell[1] : cell[3]);
                }
                fm_quad(cards[sec], b0, b0 + 1, b0 + 2, b0 + 3);
            }
            made++;
        }
    }
}

/* the stream's surface: a ribbon along the stream, a piece a chunk column; foam (alpha) at the falls */
static void water(void)
{
    int cx;
    for (cx = 0; cx < GF_CX; cx++) {
        float x0 = -GF_HALF_X + cx * GF_CHUNK, x;
        fmesh *m = fm_new(GF_K_STATIC, GF_M_WATER, 0, 0, chunk_of(x0 + 1, gf_stream_z(x0 + 1)));
        const int across = 4;
        int rows = 0, i;
        static float rx[256];
        for (x = x0; x <= x0 + GF_CHUNK + 1e-3f && rows < 256; rows++) {
            rx[rows] = x;
            float zc = gf_stream_z(x), y = gf_floor_y(x) - GF_WATER_DROP, foam = 0, slope = 0;
            float half = GF_STREAM_HALF + 0.5f;
            int k;
            for (k = 0; k < GF_NFALLS; k++) {
                foam = fmaxf(foam, 1 - smoothstepf(0.2f, 2.6f, fabsf(x - gf_falls[k][0]) - (x < gf_falls[k][0] ? 0.8f : 0)));
                slope = fmaxf(slope, 1 - smoothstepf(0.0f, 1.2f, fabsf(x - gf_falls[k][0])));
            }
            for (i = 0; i <= across; i++) {
                float t = (float)i / across, z = zc - half + 2 * half * t, p[3], n[3] = { 0, 1, 0 };
                float edge = 1 - fabsf(t * 2 - 1);
                uint32_t a = (uint32_t)(clampf(foam * clampf(edge * 1.6f - 0.3f, 0, 1), 0, 1) * 255);
                uint32_t op = (uint32_t)(clampf(0.15f + 0.85f * edge, 0, 1) * 255);   /* (its depth) */
                int vi;
                v3(p, x, y, z);
                vi = fm_v(m, p, n, op << 24 | 0x00FFFF00u | a, x, z);
                fm_aux(m, vi, 0, slope, 0, 0);
            }
            {                                   /* the next row: a metre on, a tenth of one over a fall's face */
                float step = 1.0f, nx;
                for (k = 0; k < GF_NFALLS; k++)
                    if (fabsf(x + 0.5f - gf_falls[k][0]) < 1.0f)
                        step = 0.1f;
                nx = x + step;
                if (nx > x0 + GF_CHUNK && x < x0 + GF_CHUNK - 1e-3f)
                    nx = x0 + GF_CHUNK;
                x = nx;
            }
        }
        for (i = 0; i + 1 < rows; i++) {
            int k, face = 0;
            for (k = 0; k < GF_NFALLS; k++)     /* (a fall's face: its sheets instead) */
                if (rx[i] > gf_falls[k][0] - 0.13f && rx[i + 1] < gf_falls[k][0] + 0.32f)
                    face = 1;
            for (k = 0; k < across && !face; k++) {
                int a = i * (across + 1) + k;
                fm_quad(m, a, a + 1, a + across + 2, a + across + 1);
            }
        }
    }
}

static void sky(void)
{
    fmesh *m = fm_new(GF_K_STATIC, GF_M_SKY, 0, 0, -1);
    const int seg = 32, rings = 10;
    int i, j;
    for (j = 0; j <= rings; j++)
        for (i = 0; i <= seg; i++) {
            float el = -0.35f + (FG_PI * 0.5f + 0.35f) * (float)j / rings, az = (float)i / seg * 2 * FG_PI, p[3];
            el = j == rings ? FG_PI * 0.5f : el;
            v3(p, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            fm_v(m, p, p, 0xFFFFFFFFu, 0, 0);
        }
    for (j = 0; j < rings; j++)
        for (i = 0; i < seg; i++) {
            int a = j * (seg + 1) + i;
            fm_quad(m, a, a + 1, a + seg + 2, a + seg + 1);    /* (seen from inside) */
        }
}

/* ---- The far trees: two crossed cards a tree, a chunk's in one mesh (gfors.h's GF_M_TREECARD) ---------------- */
static void tree_cards(void)
{
    fmesh *mc[GF_CX * GF_CZ];
    int k;
    memset(mc, 0, sizeof mc);
    for (k = 0; k < ninsts; k++) {
        const gf_inst *in = &insts[k];
        static const int spr[3] = { GF_FA_FAR_SPRUCE, GF_FA_FAR_SPRUCE2, GF_FA_FAR_SPRUCE3 };
        int c, q, cell = in->kind == GF_IN_SPRUCE ? spr[in->tint % 3] : in->kind == GF_IN_BEECH ? GF_FA_FAR_BROAD
                                                                                              : GF_FA_FAR_BIRCH;
        float H = in->scale, W = H * (in->kind == GF_IN_SPRUCE ? 0.74f : in->kind == GF_IN_BEECH ? 0.8f : 0.6f);
        float tint = 0.82f + 0.3f * in->tint / 255.0f;
        if (in->kind > GF_IN_BIRCH)
            continue;
        c = chunk_of(in->pos[0], in->pos[2]);
        if (!mc[c])
            mc[c] = fm_new(GF_K_STATIC, GF_M_TREECARD, 0, GF_MF_CAST | GF_MF_OCC, c);
        for (q = 0; q < 2; q++) {
            float a = in->yaw + q * FG_PI / 2, sx = cosf(a) * W * 0.5f, sz = sinf(a) * W * 0.5f;
            int base = mc[c]->nv, v;
            for (v = 0; v < 4; v++) {
                float side = v == 0 || v == 3 ? -1.0f : 1.0f, up = v >= 2 ? 1.0f : 0.0f, n[3];
                const float *fc = fa_cells[cell];
                uint32_t rgba = (uint32_t)(clampf(tint, 0, 1) * 255) << 24 | (uint32_t)(clampf(tint, 0, 1) * 255) << 16 |
                                (uint32_t)(clampf(tint, 0, 1) * 255) << 8 | 255u;
                int vi;
                v3(n, -sz / W * 0.6f * side + sx / W * 0.2f, 0.75f, sx / W * 0.6f * side + sz / W * 0.2f);
                norm3(n);
                vi = fm_v(mc[c], in->pos, n, rgba, side < 0 ? fc[0] : fc[2], up > 0 ? fc[1] : fc[3]);
                fm_aux(mc[c], vi, sx * side, up * H - 0.25f, sz * side, 0);
            }
            fm_quad(mc[c], base, base + 1, base + 2, base + 3);
        }
    }
}

/* ---- The falls' sheets: several thin ribbons of water each, curving over the lip and falling to the pool ---------- */
static void falls_build(void)
{
    rng r = { 9601 };
    int f, sh, i, j;
    for (f = 0; f < GF_NFALLS; f++) {
        float xf = gf_falls[f][0], h = gf_falls[f][1], xl = xf + 0.22f;
        float ytop = gf_floor_y(xf + 0.4f) - GF_WATER_DROP, nsheet = f == 1 ? 8 : 5 + (h > 1.0f);
        fmesh *m = fm_new(GF_K_STATIC, GF_M_FALL, 0, 0, chunk_of(xf, gf_stream_z(xf)));
        for (sh = 0; sh < nsheet; sh++) {
            float zc = gf_stream_z(xf) + (sh - (nsheet - 1) * 0.5f) * 0.6f + rng_range(&r, -0.15f, 0.15f);
            float w = rng_range(&r, 1.0f, 1.5f), D = rng_range(&r, 0.32f, 0.6f) * (0.6f + 0.4f * h);
            float sag = rng_range(&r, -0.15f, 0.15f), uo = rng_f(&r), speed = rng_range(&r, 0.8f, 1.3f);
            float len = 0;
            const int NR = 9, NA = 4;
            int base = m->nv;
            float prev[3] = { 0, 0, 0 };
            for (i = 0; i <= NR; i++) {        /* row 0: lying on the upper water before the lip; then the fall */
                float t = i == 0 ? 0 : (float)(i - 1) / (NR - 1), x, y, tx, ty, nx, ny, l, along;
                if (i == 0)
                    x = xl + 0.5f, y = ytop + 0.03f, tx = -1, ty = 0;
                else {
                    x = xl - D * t, y = ytop + 0.03f - (h + 0.12f) * t * t;
                    tx = -D, ty = -2 * (h + 0.12f) * t;
                }
                l = sqrtf(tx * tx + ty * ty);
                tx /= l, ty /= l;
                nx = ty < 0 ? -ty : ty, ny = -tx;   /* (facing downstream and up) */
                if (i > 0)
                    len += sqrtf((x - prev[0]) * (x - prev[0]) + (y - prev[1]) * (y - prev[1]));
                prev[0] = x, prev[1] = y;
                along = i == 0 ? 0.35f : i == NR ? 0.0f : 0.85f - 0.25f * t;
                for (j = 0; j <= NA; j++) {
                    float a = (float)j / NA, side = (a - 0.5f) * w, p[3], n[3], edge = sinf(FG_PI * a);
                    uint32_t alpha;
                    int vi;
                    v3(p, x, y - sag * edge * t, zc + side);
                    v3(n, nx, ny, 0);
                    norm3(n);
                    alpha = (uint32_t)(clampf(along * powf(edge, 0.7f), 0, 1) * 255);
                    vi = fm_v(m, p, n, 0xFFFFFF00u | alpha, uo + a * w * 0.8f, len * 0.9f);
                    fm_aux(m, vi, speed, 0, 0, 0);
                }
            }
            for (i = 0; i < NR; i++)
                for (j = 0; j < NA; j++) {
                    int a = base + i * (NA + 1) + j;
                    fm_quad(m, a, a + 1, a + NA + 2, a + NA + 1);
                }
        }
        {                                       /* the pool: fans of foam streaming out from the fall's foot */
            float ybot = gf_floor_y(xf - 0.5f) - GF_WATER_DROP + 0.02f;
            fmesh *fm = fm_new(GF_K_STATIC, GF_M_FOAM, 0, 0, chunk_of(xf, gf_stream_z(xf)));
            int nf = f == 1 ? 9 : 6, k;
            for (k = 0; k < nf; k++) {
                float a = (k - (nf - 1) * 0.5f) / nf * 0.9f + rng_range(&r, -0.1f, 0.1f), len = rng_range(&r, 2.0f, 3.6f);
                float w = rng_range(&r, 0.8f, 1.4f), x0 = xf - 0.3f, z0 = gf_stream_z(xf) + rng_range(&r, -1.0f, 1.0f);
                float dx = -cosf(a), dz = sinf(a), sx = -dz, sz = dx, uo = rng_f(&r), spd = rng_range(&r, 0.5f, 0.9f);
                int base = fm->nv, q, row;
                for (row = 0; row <= 3; row++)
                    for (q = 0; q <= 2; q++) {
                        float t = row / 3.0f, u = q / 2.0f, p[3], n[3] = { 0, 1, 0 }, edge = sinf(FG_PI * u);
                        float alpha = clampf((1 - t * t) * edge * 1.3f * (0.6f + 0.4f * smoothstepf(0.0f, 0.3f, t)), 0, 1);
                        int vi;
                        v3(p, x0 + dx * len * t + sx * (u - 0.5f) * w * (1 + t), ybot + 0.01f * k, z0 + dz * len * t + sz * (u - 0.5f) * w * (1 + t));
                        vi = fm_v(fm, p, n, 0xFFFFFF00u | (uint32_t)(alpha * 255), uo + u * w * 0.6f, t * len * 0.7f);
                        fm_aux(fm, vi, spd, 0, 0, 0);
                    }
                for (row = 0; row < 3; row++)
                    for (q = 0; q < 2; q++) {
                        int a2 = base + row * 3 + q;
                        fm_quad(fm, a2, a2 + 1, a2 + 4, a2 + 3);
                    }
            }
        }
    }
}

/* ---- Mist banks: soft sheets low over the stream, out along the valley far to the west -------------------------- */
static void mist_build(void)
{
    rng r = { 9701 };
    fmesh *m = fm_new(GF_K_STATIC, GF_M_MIST, 0, 0, -1);
    float x;
    for (x = 120.0f; x > -900.0f; x -= rng_range(&r, 6.0f, 10.0f)) {
        float far = x < -GF_HALF_X ? (-GF_HALF_X - x) / 300.0f : x < -40 ? 0.2f : 0, sx = 16.0f + 14.0f * far;
        float sz = 11.0f + 10.0f * far, lay = (float)((int)(-x * 7) & 1);
        float z = gf_stream_z(x) + rng_range(&r, -3.0f, 3.0f), y = gf_floor_y(x) + 1.6f + 1.6f * lay + 3.0f * far;
        float dz = gf_stream_z(x + 1) - gf_stream_z(x - 1), a = atan2f(dz, 2.0f) + rng_range(&r, -0.2f, 0.2f);
        float ca = cosf(a), sa = sinf(a), strength = clampf(rng_range(&r, 0.45f, 0.8f) * (1 + 1.2f * far), 0, 1);
        int b = m->nv, q;
        for (q = 0; q < 4; q++) {
            float u = q == 1 || q == 2 ? 1.0f : 0.0f, v = q >= 2 ? 1.0f : 0.0f, lx = (u - 0.5f) * 2 * sx, lz = (v - 0.5f) * 2 * sz;
            float p[3], n[3] = { 0, 1, 0 };
            v3(p, x + lx * ca - lz * sa, y, z + lx * sa + lz * ca);
            fm_v(m, p, n, 0xFFFFFF00u | (uint32_t)(strength * 255), u, v);
        }
        fm_quad(m, b, b + 3, b + 2, b + 1);
    }
}

/* the falls' lip stones (each side of the lip) and stones round their pools */
static void fall_stones(fmesh *(*rocks_in)(float, float, int))
{
    rng r = { 9801 };
    int f, k;
    fmesh *foam = fm_new(GF_K_STATIC, GF_M_FOAM, 0, 0, -1);
    for (f = 0; f < GF_NFALLS; f++) {
        float xf = gf_falls[f][0], h = gf_falls[f][1];
        for (k = 0; k < 9; k++) {
            float side = k & 1 ? 1.0f : -1.0f, x, z, s, c[3], rad[3], wl;
            if (k < 4) {                        /* the lip's sides */
                x = xf + rng_range(&r, 0.1f, 0.9f);
                z = gf_stream_z(x) + side * rng_range(&r, 2.1f, 2.7f);
                s = rng_range(&r, 0.55f, 0.85f) * (0.7f + 0.3f * h);
            } else if (k < 6) {                 /* the pool's edge */
                x = xf - rng_range(&r, 1.6f, 3.2f);
                z = gf_stream_z(x) + side * rng_range(&r, 2.1f, 2.8f);
                s = rng_range(&r, 0.4f, 0.7f);
            } else {                            /* in the pool, the water breaking round them */
                x = xf - rng_range(&r, 1.2f, 3.5f);
                z = gf_stream_z(x) + rng_range(&r, -1.4f, 1.4f);
                s = rng_range(&r, 0.3f, 0.5f);
            }
            wl = gf_floor_y(x) - GF_WATER_DROP;
            v3(rad, s * rng_range(&r, 1.0f, 1.4f), s * rng_range(&r, 0.75f, 1.0f), s * rng_range(&r, 0.9f, 1.2f));
            v3(c, x, k < 6 ? fmaxf(land_h(x, z) - rad[1] * 0.25f, wl + rad[1] * 0.12f) : wl + rad[1] * 0.18f, z);
            rock_shape(rocks_in(x, z, 1), c, rad, rng_f(&r) * 6.28f, 1, 9 + rng_int(&r, 4), 0.7f, 0.5f, rng_u32(&r));
            {                                   /* foam round it, streaming downstream, fading to nothing at its rim */
                float fr = (rad[0] > rad[2] ? rad[0] : rad[2]) * 1.7f, uo = rng_f(&r);
                int base = foam->nv, q, row;
                for (row = 0; row <= 2; row++)
                    for (q = 0; q <= 2; q++) {
                        float u = q / 2.0f, v = row / 2.0f, p[3], n[3] = { 0, 1, 0 }, al = (q == 1 && row < 2) ? 0.95f : row == 1 && q != 1 ? 0.25f : 0.0f;
                        int vi;
                        v3(p, x + fr * 0.7f - v * fr * 2.6f, wl + 0.015f, z + (u - 0.5f) * fr * 2);
                        vi = fm_v(foam, p, n, 0xFFFFFF00u | (uint32_t)(al * 255), uo + u * fr, v * fr * 1.5f);
                        fm_aux(foam, vi, 0.8f, 0, 0, 0);
                    }
                for (row = 0; row < 2; row++)
                    for (q = 0; q < 2; q++) {
                        int a2 = base + row * 3 + q;
                        fm_quad(foam, a2, a2 + 3, a2 + 4, a2 + 1);
                    }
            }
        }
    }
}

/* ---- Rocks and logs, the chapel, the bridge, the wall --------------------------------------------------------- */
static fmesh *rock_mesh[2][GF_CX * GF_CZ], *log_mesh[GF_CX * GF_CZ];

/* a chunk's rocks: the big ones (they cast shadows) and the small */
static fmesh *rocks_in(float x, float z, int big)
{
    int c = chunk_of(x, z);
    if (!rock_mesh[big][c])
        rock_mesh[big][c] = fm_new(GF_K_STATIC, GF_M_ROCK, 0, big ? GF_MF_CAST : 0, c);
    return rock_mesh[big][c];
}

static void place_rocks(void)
{
    rng r = { 9301 };
    int k;
    for (k = 0; k < 2600; k++) {                /* stones along the stream and in it, big ones at the falls */
        float x = rng_range(&r, -GF_HALF_X + 2, GF_HALF_X - 2), side = rng_f(&r) < 0.5f ? -1.0f : 1.0f, d, z, c[3], rad[3];
        float wet, s, fall = 0;
        int f;
        for (f = 0; f < GF_NFALLS; f++)
            fall = fmaxf(fall, 1 - smoothstepf(0.5f, 3.0f, fabsf(x - gf_falls[f][0])));
        if (rng_f(&r) > 0.02f + fall * 0.42f)
            continue;
        d = fall > 0.5f && rng_f(&r) < 0.5f ? rng_range(&r, 0, GF_STREAM_HALF) : rng_range(&r, GF_STREAM_HALF - 1.4f, GF_STREAM_HALF + 2.2f);
        z = gf_stream_z(x) + side * d;
        if (fabsf(x - BRIDGE_X) < 2.0f || in_corridor(x, z, 0.8f, 1.0f) || (fall > 0.3f && d < GF_STREAM_HALF - 0.4f))
            continue;
        s = fall > 0.5f ? rng_range(&r, 0.45f, 1.0f) : rng_range(&r, 0.18f, 0.7f);
        v3(rad, s * rng_range(&r, 0.9f, 1.5f), s * rng_range(&r, 0.5f, 0.85f), s * rng_range(&r, 0.8f, 1.3f));
        v3(c, x, fmaxf(land_h(x, z), gf_floor_y(x) - 1.0f) - rad[1] * 0.15f, z);
        if (fall > 0.5f)                        /* the falls' lip */
            c[1] = fmaxf(c[1], gf_floor_y(x) - GF_WATER_DROP + rad[1] * 0.15f);
        wet = 1 - smoothstepf(0.0f, 0.6f, c[1] + rad[1] * 0.3f - (gf_floor_y(x) - GF_WATER_DROP));
        wet = fmaxf(wet, 0.55f * (1 - smoothstepf(GF_STREAM_HALF, GF_STREAM_HALF + 1.5f, d)));
        rock_shape(rocks_in(x, z, s > 0.7f), c, rad, rng_f(&r) * 6.28f, s > 0.9f ? 2 : 1, s > 0.7f ? 4 + rng_int(&r, 3) : 0,
                   0.35f * (1 - wet), wet, rng_u32(&r));
    }
    for (k = 0; k < 900; k++) {                 /* mossy boulders on the slopes, in clusters */
        float x = rng_range(&r, -GF_HALF_X + 3, GF_HALF_X - 3), z = rng_range(&r, -GF_HALF_Z + 3, GF_HALF_Z - 3);
        float n = fbm(x / 30.0f, z / 30.0f, 2, 0, 61), s, c[3], rad[3], nr[3];
        if (rng_f(&r) > smoothstepf(0.55f, 0.75f, n) * 0.22f || kept_clear(x, z, 0.5f) || in_corridor(x, z, 2.0f, 2.0f))
            continue;
        land_normal(x, z, nr);
        s = rng_range(&r, 0.5f, 1.6f);
        v3(rad, s * rng_range(&r, 1.0f, 1.6f), s * rng_range(&r, 0.55f, 0.9f), s * rng_range(&r, 0.9f, 1.4f));
        v3(c, x, land_h(x, z) + rad[1] * 0.15f, z);
        rock_shape(rocks_in(x, z, s > 0.8f), c, rad, rng_f(&r) * 6.28f, s > 1.3f ? 2 : 1, 5 + rng_int(&r, 4), 0.85f, 0,
                   rng_u32(&r));
    }
    {                                           /* boulders by the path, a few, for scale */
        static const float at[][4] = { { -104, 0, 2.6f, 1.1f }, { -72, 0, -2.8f, 0.9f }, { -48, 0, 3.0f, 1.3f },
                                       { -2, 0, -2.9f, 1.0f }, { 84, 0, 3.2f, 1.2f } };
        for (k = 0; k < (int)(sizeof at / sizeof at[0]); k++) {
            float x = at[k][0], py, pd, z, c[3], rad[3];
            int i, best = 0;
            float bd = 1e9f;
            for (i = 0; i < npath; i++)
                if (fabsf(path_pts[i][0] - x) < bd)
                    bd = fabsf(path_pts[i][0] - x), best = i;
            z = path_pts[best][2] + at[k][2];
            pd = path_dist(x, z, &py);
            (void)pd;
            v3(rad, at[k][3] * 1.3f, at[k][3] * 0.8f, at[k][3]);
            v3(c, x, land_h(x, z) + rad[1] * 0.1f, z);
            rock_shape(rocks_in(x, z, 1), c, rad, k * 1.3f, 2, 7, 0.8f, 0, 777u + (uint32_t)k);
        }
    }
    {                                           /* outcrops: big angular rocks jutting from the slopes near the walk */
        static const float oc[][5] = { { -60, -21.0f, 3.2f, 1.9f, 0.4f }, { -38, -11.0f, 2.6f, 1.5f, 1.7f },
                                       { -80, -29.0f, 3.6f, 2.2f, 2.6f }, { 8, 24.0f, 2.4f, 1.6f, 0.9f },
                                       { 52, 32.0f, 2.8f, 1.7f, 2.2f }, { 31, 22.0f, 2.2f, 1.4f, 0.2f },
                                       { -12, 30.0f, 2.6f, 1.8f, 1.1f } };
        for (k = 0; k < (int)(sizeof oc / sizeof oc[0]); k++) {
            float x = oc[k][0], z = oc[k][1], c[3], rad[3];
            if (kept_clear(x, z, 0) || in_corridor(x, z, oc[k][2], 2.5f))
                continue;
            v3(rad, oc[k][2], oc[k][3], oc[k][2] * 0.8f);
            v3(c, x, land_h(x, z) + oc[k][3] * 0.05f, z);
            rock_shape(rocks_in(x, z, 1), c, rad, oc[k][4], 2, 8, 0.9f, 0, 9900u + (uint32_t)k);
        }
    }
}

static void place_logs(void)
{
    rng r = { 9401 };
    int k, made = 0;
    for (k = 0; k < 400 && made < 22; k++) {
        float x = rng_range(&r, -170, 170), z = rng_range(&r, -140, 140), a = rng_f(&r) * FG_PI, len = rng_range(&r, 4, 9);
        float p0[3], p1[3], rr = rng_range(&r, 0.18f, 0.32f);
        int c;
        if (kept_clear(x, z, 1.5f) || kept_clear(x + cosf(a) * len, z + sinf(a) * len, 1.5f) ||
            in_corridor(x, z, 1.0f, 1.0f) || in_corridor(x + cosf(a) * len, z + sinf(a) * len, 1.0f, 1.0f))
            continue;
        v3(p0, x, land_h(x, z) + rr * 0.6f, z);
        v3(p1, x + cosf(a) * len, land_h(x + cosf(a) * len, z + sinf(a) * len) + rr * 0.6f, z + sinf(a) * len);
        c = chunk_of(x, z);
        if (!log_mesh[c])
            log_mesh[c] = fm_new(GF_K_STATIC, GF_M_LOG, 0, GF_MF_CAST, c);
        log_add(log_mesh[c], p0, p1, rr, rng_u32(&r));
        made++;
    }
    {                                           /* one beside the path near the start, one by the stream */
        float p0[3], p1[3];
        int c;
        v3(p0, -95, 0, gf_stream_z(-95) - 12.5f);
        v3(p1, -88, 0, gf_stream_z(-88) - 14.0f);
        p0[1] = land_h(p0[0], p0[2]) + 0.2f, p1[1] = land_h(p1[0], p1[2]) + 0.2f;
        c = chunk_of(p0[0], p0[2]);
        if (!log_mesh[c])
            log_mesh[c] = fm_new(GF_K_STATIC, GF_M_LOG, 0, GF_MF_CAST, c);
        log_add(log_mesh[c], p0, p1, 0.32f, 4242);
    }
}

/* the path: control points (x, offset from the stream or z), smoothed into path_pts */
static void make_path(void)
{
    float ctl[64][2], sdir[2];
    int n = 0, i, k;
    float x;
    for (x = -140; x <= -28; x += 9)
        ctl[n][0] = x, ctl[n++][1] = gf_stream_z(x) - 8.0f - 2.0f * sinf(x * 0.07f);
    {                                           /* the bridge, square across the stream */
        float zc = gf_stream_z(BRIDGE_X), dz = (gf_stream_z(BRIDGE_X + 0.5f) - gf_stream_z(BRIDGE_X - 0.5f));
        float l = sqrtf(1 + dz * dz);
        sdir[0] = 1 / l, sdir[1] = dz / l;      /* along the stream */
        v3(bridge_a, BRIDGE_X + sdir[1] * BRIDGE_LEN * 0.5f, 0, zc - sdir[0] * BRIDGE_LEN * 0.5f);
        v3(bridge_b, BRIDGE_X - sdir[1] * BRIDGE_LEN * 0.5f, 0, zc + sdir[0] * BRIDGE_LEN * 0.5f);
        ctl[n][0] = bridge_a[0] - 2.0f, ctl[n++][1] = bridge_a[2] - 3.5f;
        ctl[n][0] = bridge_a[0], ctl[n++][1] = bridge_a[2] - 0.4f;
        ctl[n][0] = bridge_b[0], ctl[n++][1] = bridge_b[2] + 0.4f;
        ctl[n][0] = bridge_b[0] - 0.5f, ctl[n++][1] = bridge_b[2] + 4.0f;
    }
    {
        static const float rest[][2] = { { -14, 21 }, { -3, 27 }, { 9, 32.5f }, { 21.5f, 37.6f }, { 33, 42.2f },
                                          { 45, 44.8f }, { 56, 44.2f }, { 66, 43.0f }, { 77, 43.4f }, { 89, 46.0f },
                                          { 102, 50.5f }, { 116, 55.0f }, { 132, 58.0f }, { 150, 60.0f }, { 175, 63.0f },
                                          { 205, 66.0f } };
        for (i = 0; i < (int)(sizeof rest / sizeof rest[0]); i++)
            ctl[n][0] = rest[i][0], ctl[n++][1] = rest[i][1];
    }
    npath = 0;
    for (i = 0; i + 1 < n; i++) {               /* Catmull-Rom through the control points */
        const float *p0 = ctl[i > 0 ? i - 1 : 0], *p1 = ctl[i], *p2 = ctl[i + 1], *p3 = ctl[i + 2 < n ? i + 2 : n - 1];
        float seg = sqrtf((p2[0] - p1[0]) * (p2[0] - p1[0]) + (p2[1] - p1[1]) * (p2[1] - p1[1]));
        int m = (int)ceilf(seg / 1.2f);
        for (k = 0; k < m && npath < 400; k++) {
            float t = (float)k / m, t2 = t * t, t3 = t2 * t, xy[2];
            int c;
            for (c = 0; c < 2; c++)
                xy[c] = 0.5f * ((2 * p1[c]) + (-p0[c] + p2[c]) * t + (2 * p0[c] - 5 * p1[c] + 4 * p2[c] - p3[c]) * t2 +
                                (-p0[c] + 3 * p1[c] - 3 * p2[c] + p3[c]) * t3);
            path_pts[npath][0] = xy[0], path_pts[npath][2] = xy[1];
            npath++;
        }
    }
    path_pts[npath][0] = ctl[n - 1][0], path_pts[npath][2] = ctl[n - 1][1], npath++;
    /* its heights: the ground's, smoothed along it (over the bridge: the deck's) */
    {
        static float raw[400];
        for (i = 0; i < npath; i++)
            raw[i] = land_base(path_pts[i][0], path_pts[i][2]);
        for (i = 0; i < npath; i++) {
            float s = 0, w = 0;
            for (k = -4; k <= 4; k++) {
                int j = i + k < 0 ? 0 : i + k >= npath ? npath - 1 : i + k;
                s += raw[j] * (5 - abs(k)), w += 5 - abs(k);
            }
            path_pts[i][1] = s / w;
        }
    }
    bridge_a[1] = land_base(bridge_a[0], bridge_a[2]), bridge_b[1] = land_base(bridge_b[0], bridge_b[2]);
    {
        float deck = fmaxf(fmaxf(bridge_a[1], bridge_b[1]), gf_floor_y(BRIDGE_X) + 0.5f);
        bridge_a[1] = bridge_b[1] = deck;
        for (i = 0; i < npath; i++) {           /* the path rises onto the deck */
            float dx = path_pts[i][0] - BRIDGE_X, dz = path_pts[i][2] - gf_stream_z(BRIDGE_X);
            float d = sqrtf(dx * dx + dz * dz);
            path_pts[i][1] = lerpf(deck, path_pts[i][1], smoothstepf(BRIDGE_LEN * 0.5f, BRIDGE_LEN * 0.5f + 5, d));
        }
    }
    {                                           /* the wall: across the path at the stile, the clearing's west side */
        float px = 21.5f, pz = 37.6f, dx = 33 - 9, dz = 42.2f - 32.5f, l = sqrtf(dx * dx + dz * dz), wx, wz;
        dx /= l, dz /= l;
        wx = -dz, wz = dx;
        nwall = 6;
        for (i = 0; i < nwall; i++) {
            float s = -15 + 42.0f * i / (nwall - 1), bend = 0.004f * s * s;
            v3(wall_pts[i], px + wx * s + dx * bend, 0, pz + wz * s + dz * bend);
        }
        v3(stile_at, px, 0, pz);
        stile_yaw = atan2f(dz, dx);
    }
}

/* ---- The macro texture ------------------------------------------------------------------------------------ */
static void macro(void)
{
    gimage *im = &images[GF_T_MACRO];
    int x, y;
    im->w = im->h = 1024, im->bpp = 3, im->flags = GF_IMG_MIPMAP | GF_IMG_CLAMP | GF_IMG_DXT;
    im->px = (uint8_t *)malloc(1024 * 1024 * 3);
    for (y = 0; y < 1024; y++)
        for (x = 0; x < 1024; x++) {
            float wx = -GF_HALF_X + (x + 0.5f) / 1024 * 2 * GF_HALF_X, wz = -GF_HALF_Z + (y + 0.5f) / 1024 * 2 * GF_HALF_Z;
            float c = cover_at(wx, wz), d = fabsf(wz - gf_stream_z(wx)), pd = path_dist(wx, wz, NULL);
            float n = fbm(wx / 25.0f, wz / 25.0f, 4, 0, 71), w = fbm(wx / 60.0f, wz / 60.0f, 2, 0, 72), rgb[3], k;
            float ao = 1.0f - 0.45f * smoothstepf(0.1f, 1.0f, c), wet = 1 - smoothstepf(GF_STREAM_HALF, GF_STREAM_HALF + 2.5f, d);
            float bed = 1 - smoothstepf(GF_STREAM_HALF - 0.6f, GF_STREAM_HALF + 0.3f, d);
            float path = 1 - smoothstepf(0.55f, 1.25f, pd + (n - 0.5f) * 0.8f);
            int j;
            rgb[0] = rgb[1] = rgb[2] = ao * (0.9f + 0.2f * n);
            rgb[0] *= 1.0f + 0.08f * (w - 0.5f), rgb[2] *= 1.0f - 0.08f * (w - 0.5f);
            k = 1 - 0.3f * wet;
            rgb[0] *= k, rgb[1] *= k, rgb[2] *= k;
            for (j = 0; j < 3; j++)                     /* (the bed open to the sky: not the canopy's shade) */
                rgb[j] = lerpf(rgb[j], 1.0f, bed * 0.6f);
            rgb[0] *= 1 - 0.06f * bed, rgb[1] *= 1 - 0.08f * bed, rgb[2] *= 1 - 0.22f * bed;     /* the bed: green-brown */
            k = 1 - 0.18f * (1 - smoothstepf(0.0f, 1.7f, d)) * (0.7f + 0.6f * fbm(wx / 3.0f, wz / 3.0f, 2, 0, 73));
            rgb[0] *= k, rgb[1] *= k, rgb[2] *= k;      /* its deeper channel darker, in pools */
            if (clearing(wx, wz) > 0)
                for (j = 0; j < 3; j++)
                    rgb[j] *= 1 - 0.04f * clearing(wx, wz);
            /* the path: trodden earth and grit, lighter and greyer */
            rgb[0] = lerpf(rgb[0], 1.12f, path * 0.8f), rgb[1] = lerpf(rgb[1], 1.02f, path * 0.8f);
            rgb[2] = lerpf(rgb[2], 0.92f, path * 0.8f);
            for (j = 0; j < 3; j++)
                im->px[(y * 1024 + x) * 3 + j] = (uint8_t)(clampf(rgb[j] * 0.75f, 0, 1) * 255 + 0.5f);
        }
}

/* ---- The pack --------------------------------------------------------------------------------------------- */
static int write_pack(const char *path)
{
    pakw *w = pakw_new(1, GF_VERSION);
    gf_head h;
    gf_mesh *mt = (gf_mesh *)calloc((size_t)nmeshes, sizeof *mt);
    gf_vtx *vx;
    uint16_t *ix;
    long nv = 0, ni = 0, total = 0;
    int k;
    uint8_t *blob;
    gf_image *hd;
    for (k = 0; k < nmeshes; k++)
        nv += meshes[k].nv, ni += meshes[k].ni;
    vx = (gf_vtx *)malloc((size_t)nv * sizeof *vx);
    ix = (uint16_t *)malloc((size_t)ni * sizeof *ix + 2);
    nv = ni = 0;
    for (k = 0; k < nmeshes; k++) {
        const fmesh *m = &meshes[k];
        gf_mesh *o = &mt[k];
        int i, j;
        o->first_vertex = (uint32_t)nv, o->nverts = (uint32_t)m->nv, o->first_index = (uint32_t)ni;
        o->nindices = (uint32_t)m->ni;
        o->kind = (uint8_t)m->kind, o->mat = (uint8_t)m->mat, o->model = (uint8_t)m->model, o->flags = (uint8_t)m->flags;
        o->chunk = (int16_t)m->chunk;
        for (j = 0; j < 3; j++)
            o->lo[j] = 1e9f, o->hi[j] = -1e9f;
        for (i = 0; i < m->nv; i++)
            for (j = 0; j < 3; j++) {
                o->lo[j] = fminf(o->lo[j], m->v[i].pos[j]);
                o->hi[j] = fmaxf(o->hi[j], m->v[i].pos[j]);
            }
        if (!m->nv)
            for (j = 0; j < 3; j++)
                o->lo[j] = o->hi[j] = 0;
        memcpy(vx + nv, m->v, (size_t)m->nv * sizeof *vx);
        memcpy(ix + ni, m->ix, (size_t)m->ni * sizeof *ix);
        nv += m->nv, ni += m->ni;
    }
    memset(&h, 0, sizeof h);
    h.version = GF_VERSION;
    h.nmeshes = (uint32_t)nmeshes, h.nverts = (uint32_t)nv, h.nindices = (uint32_t)ni, h.ninsts = (uint32_t)ninsts;
    v3(h.sun, GF_SUN_X, GF_SUN_Y, GF_SUN_Z);
    memcpy(h.fa, fa_cells, sizeof h.fa);
    v3(h.chapel, CHAPEL_X, chapel_y, CHAPEL_Z), h.chapel[3] = 0;
    v3(h.bridge, (bridge_a[0] + bridge_b[0]) * 0.5f, bridge_a[1], (bridge_a[2] + bridge_b[2]) * 0.5f);
    h.bridge[3] = atan2f(bridge_b[2] - bridge_a[2], bridge_b[0] - bridge_a[0]);
    memcpy(h.stile, stile_at, sizeof stile_at), h.stile[3] = stile_yaw;
    pakw_section(w, GF_SEC_HEAD, &h, sizeof h);
    pakw_section(w, GF_SEC_MESHES, mt, (uint32_t)(nmeshes * sizeof *mt));
    pakw_section(w, GF_SEC_VERTS, vx, (uint32_t)(nv * sizeof *vx));
    pakw_section(w, GF_SEC_INDICES, ix, (uint32_t)(ni * sizeof *ix));
    for (k = 0; k < GF_T_COUNT; k++)
        total += (long)images[k].w * images[k].h * images[k].bpp;
    blob = (uint8_t *)malloc((size_t)total + GF_T_COUNT * sizeof(gf_image));
    hd = (gf_image *)blob;
    total = GF_T_COUNT * (long)sizeof(gf_image);
    for (k = 0; k < GF_T_COUNT; k++) {
        long n = (long)images[k].w * images[k].h * images[k].bpp;
        hd[k].w = (uint16_t)images[k].w, hd[k].h = (uint16_t)images[k].h;
        hd[k].bpp = (uint8_t)images[k].bpp, hd[k].flags = (uint8_t)images[k].flags, hd[k].pad = 0;
        hd[k].offset = (uint32_t)total;
        memcpy(blob + total, images[k].px, (size_t)n);
        total += n;
    }
    pakw_section(w, GF_SEC_IMAGES, blob, (uint32_t)total);
    pakw_section(w, GF_SEC_INSTS, insts, (uint32_t)(ninsts * sizeof *insts));
    pakw_section(w, GF_SEC_CAMERA, keys, (uint32_t)sizeof keys);
    printf("forestgen: %d meshes, %ld vertices, %ld triangles, %d instances, %ld bytes of images\n", nmeshes, nv,
           ni / 3, ninsts, total);
    return pakw_write(w, path);
}

int main(int argc, char **argv)
{
    int cx, cz, lod, k, counts[GF_IN_KINDS] = { 0 };
    if (argc != 2) {
        fprintf(stderr, "usage: forestgen OUT.PAK\n");
        return 2;
    }
    paint_textures();
    chapel_y = land_base(CHAPEL_X, CHAPEL_Z) - 0.3f;
    chapel_set = 1;
    make_path();
    make_camera();
    place_trees();
    place_plants();
    for (k = 0; k < ninsts; k++)
        counts[insts[k].kind]++;
    printf("forestgen: %d spruce, %d beech, %d birch, %d ferns, %d grass patches, %d meadow patches\n", counts[0],
           counts[1], counts[2], counts[3], counts[4], counts[5]);
    models_build();
    tree_cards();
    for (cz = 0; cz < GF_CZ; cz++)
        for (cx = 0; cx < GF_CX; cx++)
            for (lod = 0; lod < 3; lod++)
                if (lod < 2 || (!(cx & 1) && !(cz & 1)))
                    land_chunk(cx, cz, lod);
    far_land();
    water();
    sky();
    place_rocks();
    fall_stones(rocks_in);
    falls_build();
    mist_build();
    place_logs();
    {
        fmesh *stone = fm_new(GF_K_STATIC, GF_M_STONE, 0, GF_MF_CAST | GF_MF_OCC, chunk_of(CHAPEL_X, CHAPEL_Z));
        fmesh *wood = fm_new(GF_K_STATIC, GF_M_WOOD, 0, GF_MF_CAST, chunk_of(BRIDGE_X, gf_stream_z(BRIDGE_X)));
        fmesh *wood2 = fm_new(GF_K_STATIC, GF_M_WOOD, 0, GF_MF_CAST, chunk_of(stile_at[0], stile_at[2]));
        fmesh *wall = fm_new(GF_K_STATIC, GF_M_WALL, 0, GF_MF_CAST, chunk_of(stile_at[0], stile_at[2]));
        fmesh *wood3 = fm_new(GF_K_STATIC, GF_M_WOOD, 0, GF_MF_CAST, chunk_of(CHAPEL_X, CHAPEL_Z));
        fmesh *leafy = fm_new(GF_K_STATIC, GF_M_LEAFY, 0, 0, chunk_of(CHAPEL_X, CHAPEL_Z));
        float sy;
        chapel_add(stone, wood3, leafy, CHAPEL_X, chapel_y, CHAPEL_Z, 0, land_h);
        bridge_add(wood, bridge_a, bridge_b, 1.25f);
        wall_add(wall, (const float (*)[3])wall_pts, nwall, 0.8f, land_h);
        sy = land_h(stile_at[0], stile_at[2]);
        stile_at[1] = sy;
        stile_add(wood2, stile_at, stile_yaw, 0.8f + 0.25f);
    }
    macro();
    if (write_pack(argv[1]) != 0)
        return 1;
    return 0;
}
