/* canyongen.c - GCANY's content (src/glbench/gcany.h, docs/glosbench.md): a desert canyon at midday, made on the
 * host by code, deterministic, CC0. The land (cgterrain.c), the props along the river (cgmodel.c), the light
 * (cgbake.c), the textures (cgpaint.c); here the plants, the sky, a check that the flight clears the land, and
 * the pack.
 *
 *   canyongen OUT.PAK [MAP.PPM]   (MAP: a top-down picture of the land, the river and the flight, to check them) */
#include "cg.h"
#include "pakw.h"
#include "dgk/base.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ranch_yard(float x, float z);
float river_s_at(int q);
float river_d_at(int q);
int chunk_canyon(int c);
extern float mill_hub[4];

/* ---- The plants ------------------------------------------------------------------------------------------- */
static int flat_sand(float x, float z, int want_kind)
{
    int i = (int)((x + GC_HALF) / GC_STEP + 0.5f), j = (int)((z + GC_HALF) / GC_STEP + 0.5f);
    float n[3];
    if (i < 1 || j < 1 || i >= GC_GRID - 1 || j >= GC_GRID - 1)
        return 0;
    normal_at(x, z, n);
    if (n[1] < 0.86f)
        return 0;
    if (want_kind >= 0)
        return gkind[(size_t)j * GC_GRID + i] == want_kind;
    return gkind[(size_t)j * GC_GRID + i] == GK_SAND || gkind[(size_t)j * GC_GRID + i] == GK_BENCH;
}

static void plant(int kind, float x, float z, float size)
{
    float y = height_at(x, z);
    gc_inst *in;
    if (ranch_yard(x, z) && kind != GC_IN_COTTONWOOD)
        return;
    in = inst_add(kind, x, y - 0.15f * size * (kind == GC_IN_SAGE ? 1 : 0.3f), z, size);
    in->flip = (uint8_t)(hash32((uint32_t)(x * 7 + z * 13)) & 1);
}

static void plants_place(void)
{
    rng r = { 9001u };
    int k;
    float sp;
    /* the approach: a corridor of sage, saguaros, prickly pear and junipers about the flight's line, thickest near
     * it (never under it: the craft is 12 m up) */
    for (k = 0; k < 700; k++) {
        float t = rng_range(&r, -1.0f, 7.0f), p[3], f[3], u[3], side, x, z;
        float pick = rng_f(&r), off;
        int kind;
        gc_plane_at(t < 0 ? 0 : t, p, f, u, &sp);
        if (t < 0)
            p[0] += f[0] * t * sp, p[2] += f[2] * t * sp;
        off = rng_range(&r, -1, 1);
        side = off * fabsf(off) * 300.0f;
        x = p[0] - f[2] * side + rng_range(&r, -10, 10);
        z = p[2] + f[0] * side + rng_range(&r, -10, 10);
        kind = pick < 0.34f ? GC_IN_SAGE : pick < 0.48f ? GC_IN_SAGE2 : pick < 0.62f ? GC_IN_SAGUARO : pick < 0.70f ? GC_IN_SAGUARO2
             : pick < 0.80f ? GC_IN_PEAR : pick < 0.88f ? GC_IN_BARREL : GC_IN_JOSHUA;
        if (!flat_sand(x, z, GK_SAND))
            continue;
        if ((kind == GC_IN_SAGUARO || kind == GC_IN_JOSHUA) && fabsf(side) < 9)
            continue;
        plant(kind, x, z, kind == GC_IN_SAGE || kind == GC_IN_SAGE2 ? rng_range(&r, 0.8f, 1.5f)
                          : kind == GC_IN_PEAR ? rng_range(&r, 0.9f, 1.7f) : kind == GC_IN_BARREL ? rng_range(&r, 0.6f, 1.1f)
                          : kind == GC_IN_SAGUARO ? rng_range(&r, 4.5f, 9.0f) : kind == GC_IN_SAGUARO2 ? rng_range(&r, 2.0f, 3.6f)
                          : rng_range(&r, 3.0f, 5.0f));
    }
    /* clusters on the plateau: a juniper or two with sage and rabbitbrush round them; more on the canyon's north
     * side about the climb's end (the closing shots look over it) */
    for (k = 0; k < 300; k++) {
        float cx = rng_range(&r, -GC_HALF + 30, GC_HALF - 30), cz = rng_range(&r, -GC_HALF + 30, GC_HALF - 30);
        if (k >= 220) {
            float p[3], f[3], u[3];
            gc_plane_at(rng_range(&r, 29.0f, 35.0f), p, f, u, &sp);
            cx = p[0] + rng_range(&r, -160, 160), cz = p[2] + rng_range(&r, -160, 160);
        }
        int j, n = 3 + rng_int(&r, 6);
        if (!flat_sand(cx, cz, GK_SAND))
            continue;
        for (j = 0; j < n; j++) {
            float x = cx + rng_range(&r, -14, 14), z = cz + rng_range(&r, -14, 14), pick = rng_f(&r);
            int kind = j < 2 && pick < 0.7f ? GC_IN_JOSHUA : pick < 0.6f ? GC_IN_SAGE : GC_IN_SAGE2;
            if (!flat_sand(x, z, -1))
                continue;
            plant(kind, x, z, kind == GC_IN_JOSHUA ? rng_range(&r, 2.8f, 5.2f) : rng_range(&r, 0.9f, 1.7f));
        }
    }
    /* the plateau and the benches elsewhere: junipers and sage, sparse */
    for (k = 0; k < 1500; k++) {
        float x = rng_range(&r, -GC_HALF + 20, GC_HALF - 20), z = rng_range(&r, -GC_HALF + 20, GC_HALF - 20);
        int kind = rng_f(&r) < 0.55f ? GC_IN_JOSHUA : GC_IN_SAGE;
        if (!flat_sand(x, z, -1))
            continue;
        plant(kind, x, z, kind == GC_IN_JOSHUA ? rng_range(&r, 2.6f, 4.6f) : rng_range(&r, 0.9f, 1.6f));
    }
    /* the river's green: cottonwoods along its banks and over the floodplains, willow-scrub sage */
    for (k = 0; k < 1400; k++) {
        float s = rng_range(&r, 900, 2500), x, z, dx, dz, d = rng_range(&r, 12, 90) * (rng_f(&r) < 0.5f ? -1 : 1);
        int i, j, kd;
        gc_river_at(s, &x, &z, &dx, &dz);
        x += dz * d, z -= dx * d;
        i = (int)((x + GC_HALF) / GC_STEP + 0.5f), j = (int)((z + GC_HALF) / GC_STEP + 0.5f);
        if (i < 1 || j < 1 || i >= GC_GRID - 1 || j >= GC_GRID - 1)
            continue;
        kd = gkind[(size_t)j * GC_GRID + i];
        if (kd != GK_FLOOD && kd != GK_BANK)
            continue;
        if (fabsf(d) > 24 && rng_f(&r) < 0.6f)     /* thinner away from the water */
            continue;
        {   /* (clear of the flight in the gorge: the craft is 15 m over the water, a cottonwood up to 13 m) */
            float sd;
            int clear = 1, m;
            for (m = 0; m < 141 && clear; m++) {
                float p[3], f[3], u[3];
                gc_plane_at(m * 0.25f, p, f, u, &sp);
                if ((p[0] - x) * (p[0] - x) + (p[2] - z) * (p[2] - z) < 11 * 11 && p[1] < height_at(x, z) + 16)
                    clear = 0;
            }
            (void)sd;
            if (!clear)
                continue;
        }
        {   /* (out of the fixed cameras' faces) */
            float cx, cz, ddx, ddz, best = 1e9f;
            int cam;
            for (cam = 0; cam < 2; cam++) {
                float sp2 = cam ? GC_S_TRESTLE + GC_CAM_TRESTLE_ALONG : GC_S_ARCH + GC_CAM_ARCH_ALONG;
                float lf = cam ? GC_CAM_TRESTLE_LEFT : GC_CAM_ARCH_LEFT, dd;
                gc_river_at(sp2, &cx, &cz, &ddx, &ddz);
                cx += ddz * lf, cz -= ddx * lf;
                dd = (cx - x) * (cx - x) + (cz - z) * (cz - z);
                if (dd < best)
                    best = dd;
            }
            if (best < 26.0f * 26.0f)
                continue;
        }
        if (rng_f(&r) < 0.72f)
            plant(GC_IN_COTTONWOOD, x, z, rng_range(&r, 7.0f, 12.5f));
        else
            plant(GC_IN_SAGE, x, z, rng_range(&r, 1.2f, 2.2f));
    }
    /* the plants' light: the sun and sky at their middles */
    for (k = 0; k < ninsts; k++) {
        gc_inst *in = &insts[k];
        float p[3], n[3] = { 0, 1, 0 }, sun, sky;
        v3(p, in->pos[0], in->pos[1] + in->size * 0.55f, in->pos[2]);
        sun = sun_blocked(p) ? 0.0f : 1.0f;
        sky = sky_seen(p, n);
        in->sun = (uint8_t)(sun * 255);
        in->sky = (uint8_t)(clampf(sky, 0, 1) * 255);
    }
    printf("canyongen: %d plants\n", ninsts);
}

/* ---- The sky: deep blue overhead, paling to a hazy horizon; a few cumulus -------------------------------------- */
static void sky_colour(const float *d, float *out)
{
    static const float ZEN[3] = { 0.12f, 0.30f, 0.76f }, HIGH[3] = { 0.20f, 0.42f, 0.86f }, MID[3] = { 0.38f, 0.60f, 0.92f };
    static const float LOW[3] = { 0.58f, 0.74f, 0.94f }, HZ[3] = { GC_HAZE_R, GC_HAZE_G, GC_HAZE_B };
    float el = asinf(clampf(d[1], -1, 1)) * 180 / CG_PI, sunc = d[0] * GC_SUN_X + d[1] * GC_SUN_Y + d[2] * GC_SUN_Z;
    int k;
    for (k = 0; k < 3; k++) {
        if (el <= 0.5f)
            out[k] = HZ[k] * (el < -3 ? 0.97f : 1.0f);
        else if (el <= 6)
            out[k] = lerpf(HZ[k], LOW[k], smooth01((el - 0.5f) / 5.5f));
        else if (el <= 20)
            out[k] = lerpf(LOW[k], MID[k], smooth01((el - 6) / 14));
        else if (el <= 45)
            out[k] = lerpf(MID[k], HIGH[k], smooth01((el - 20) / 25));
        else
            out[k] = lerpf(HIGH[k], ZEN[k], smooth01((el - 45) / 45));
        (void)sunc;                     /* (no glow towards the sun: the dome's large triangles would show in it) */
        out[k] = clampf(out[k], 0, 1);
    }
}

static void sky_build(void)
{
    static const float elev[] = { -40, 0.5f, 6, 18, 34 }, cap[] = { 34, 58, 90 };
    const int ne = (int)(sizeof elev / sizeof elev[0]), per = 2, nsec = NSKY - 1, na = nsec * per;
    const float R = 500.0f;
    int sec;
    for (sec = 0; sec <= nsec; sec++) {
        cbatch *b = cb_get(SKY0 + sec, GC_M_SKY, GC_LOD_ALL);
        int e, a, vid[8][36], rows = sec < nsec ? ne : 3, cols = sec < nsec ? per : na;
        const float *el_of = sec < nsec ? elev : cap;
        for (e = 0; e < rows; e++)
            for (a = 0; a <= cols; a++) {
                float el = el_of[e] * CG_PI / 180, az = 2 * CG_PI * (sec < nsec ? sec * per + a : a) / (sec < nsec ? na : cols);
                float d[3], p[3], c[3], n[3];
                v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
                v3(p, d[0] * R, d[1] * R, d[2] * R);
                v3(n, -d[0], -d[1], -d[2]);
                sky_colour(d, c);
                vid[e][a] = cv(b, p, n, c, 0.5f, 0.5f);
                b->v[vid[e][a]].lit = 1;
            }
        for (e = 0; e + 1 < rows; e++)
            for (a = 0; a < cols; a++) {
                int p0 = vid[e][a], p1 = vid[e][a + 1], p2 = vid[e + 1][a + 1], p3 = vid[e + 1][a];
                if (sec == nsec && e + 1 == rows - 1)
                    ctri(b, p0, p2, p1);    /* (the top row: to the apex, p2 and p3 alike) */
                else {
                    ctri(b, p0, p2, p1);
                    ctri(b, p0, p3, p2);
                }
            }
    }
    /* the cumulus: soft pictures on the dome, flat-bottomed, low over the horizon */
    {
        static const float cl[][4] = {  /* azimuth (degrees), elevation, width, height */
            { 20, 7, 26, 9 }, { 75, 12, 20, 8 }, { 130, 6, 30, 8 }, { 175, 15, 18, 7 }, { 215, 9, 24, 8 },
            { 260, 5, 34, 9 }, { 300, 11, 22, 8 }, { 340, 17, 16, 6 }, { 100, 24, 14, 5 }, { 240, 21, 16, 6 },
        };
        int c;
        for (c = 0; c < (int)(sizeof cl / sizeof cl[0]); c++) {
            float az = cl[c][0] * CG_PI / 180, el = cl[c][1] * CG_PI / 180, w = cl[c][2] * CG_PI / 360, h = cl[c][3] * CG_PI / 180;
            float d[3], right[3], up[3], p[4][3], col[3], n[3];
            int sec = (int)(fmodf(az + 4 * CG_PI, 2 * CG_PI) / (2 * CG_PI / nsec)) % nsec, k, v0;
            cbatch *cb = cb_get(SKY0 + sec, GC_M_CLOUD, GC_LOD_ALL);
            v3(d, cosf(el) * cosf(az), sinf(el), cosf(el) * sinf(az));
            v3(right, -sinf(az), 0, cosf(az));
            cross3(up, right, d);
            if (up[1] < 0)
                up[0] = -up[0], up[1] = -up[1], up[2] = -up[2];
            for (k = 0; k < 4; k++) {
                float sx = (k == 1 || k == 2) ? 1.0f : -1.0f, sy = k >= 2 ? 1.0f : -0.25f;
                int j;
                for (j = 0; j < 3; j++)
                    p[k][j] = (d[j] + right[j] * sx * w + up[j] * sy * h) * R * 0.96f;
            }
            v3(col, 1, 1, 1);
            v3(n, -d[0], -d[1], -d[2]);
            v0 = cv(cb, p[0], n, col, c & 1 ? 1.0f : 0.0f, 1);
            cv(cb, p[1], n, col, c & 1 ? 0.0f : 1.0f, 1);
            cv(cb, p[2], n, col, c & 1 ? 0.0f : 1.0f, 0);
            cv(cb, p[3], n, col, c & 1 ? 1.0f : 0.0f, 0);
            for (k = 0; k < 4; k++)
                cb->v[v0 + k].lit = 1;
            ctri(cb, v0, v0 + 2, v0 + 1);
            ctri(cb, v0, v0 + 3, v0 + 2);
        }
    }
}

/* ---- The flight's clearance --------------------------------------------------------------------------------- */
static void check_flight(void)
{
    float t, worst = 1e9f, wt = 0, sp;
    for (t = 0; t <= GC_FRAMES / GC_FPS; t += 0.04f) {
        float p[3], f[3], u[3], g, s, d;
        gc_plane_at(t, p, f, u, &sp);
        g = p[1] - height_at(p[0], p[2]);
        /* and across: the walls either side within 6 m */
        {
            float gl = p[1] - height_at(p[0] - f[2] * 6, p[2] + f[0] * 6), gr = p[1] - height_at(p[0] + f[2] * 6, p[2] - f[0] * 6);
            if (gl < g) g = gl;
            if (gr < g) g = gr;
        }
        if (g < worst)
            worst = g, wt = t;
        s = gc_river_nearest(p[0], p[2], &d);
        if (fmodf(t + 0.001f, 1.0f) < 0.04f)
            printf("canyongen: flight t=%4.1f (%7.1f %6.1f %7.1f) river s=%6.0f d=%5.0f clear %5.1f m\n", t, p[0], p[1], p[2], s, d, g);
    }
    printf("canyongen: the flight's least clearance: %.1f m at t=%.2f%s\n", worst, wt, worst < 4 ? " (TOO CLOSE)" : "");
    /* and from what stands in the canyon: the craft's nose, tail, fin, wing tips and wheels to the casters (the
     * arch, the hoodoos, the trestle's deck, the buildings) and the cut-outs (the trestle's lattices, fences) */
    {
        static const float pts[9][3] = { { 0, 0, 0 }, { 2.8f, 0, 0 }, { -4.0f, 0.3f, 0 }, { -3.9f, 1.4f, 0 }, { 0.3f, 1.2f, -4.7f },
                                         { 0.3f, 1.2f, 4.7f }, { 0.05f, -0.4f, -4.4f }, { 0.05f, -0.4f, 4.4f }, { 0.6f, -1.3f, 0 } };
        float least = 1e9f, lt = 0;
        int what = 0;
        for (t = 0; t <= GC_FRAMES / GC_FPS; t += 0.04f) {
            float p[3], f[3], u[3], r[3];
            int k, j, m;
            gc_plane_at(t, p, f, u, &sp);
            cross3(r, f, u);
            norm3(r);
            for (k = 0; k < 9; k++) {
                float q[3], d;
                for (m = 0; m < 3; m++)
                    q[m] = p[m] + f[m] * pts[k][0] + u[m] * pts[k][1] + r[m] * pts[k][2];
                d = casters_dist(q, 40.0f);
                if (d < least)
                    least = d, lt = t, what = 0;
                for (j = 0; j < nquads; j++) {
                    const gc_quad *g = &quads[j];
                    if (fabsf(g->p[0][0] - q[0]) > 60 || fabsf(g->p[0][2] - q[2]) > 60)
                        continue;
                    d = fminf(tri_dist(q, g->p[0], g->p[1], g->p[2]), tri_dist(q, g->p[0], g->p[2], g->p[3]));
                    if (d < least)
                        least = d, lt = t, what = 1;
                }
            }
        }
        printf("canyongen: the craft's least clearance from the props: %.1f m at t=%.2f (%s)%s\n", least, lt,
               what ? "a cut-out" : "a caster", least < 3 ? " (TOO CLOSE)" : "");
    }
}

/* ---- A map, to look at the layout ---------------------------------------------------------------------------- */
static void write_map(const char *path)
{
    const int N = 1024;
    FILE *f = fopen(path, "wb");
    uint8_t *img;
    int i, j;
    float t, sp;
    if (!f)
        return;
    img = (uint8_t *)malloc((size_t)N * N * 3);
    for (j = 0; j < N; j++)
        for (i = 0; i < N; i++) {
            size_t q = (size_t)(j * (GC_GRID - 1) / N) * GC_GRID + (size_t)(i * (GC_GRID - 1) / N);
            float h = hgt[q], l[3], alb[3];
            int k;
            ground_albedo((int)(q % GC_GRID), (int)(q / GC_GRID), alb);
            memcpy(l, &grid_light[q * 3], sizeof l);
            for (k = 0; k < 3; k++)
                img[((size_t)j * N + i) * 3 + k] = (uint8_t)(clampf(alb[k] * l[k] * 0.9f, 0, 1) * 255);
            if (h < GC_WATER_Y)
                img[((size_t)j * N + i) * 3] = 40, img[((size_t)j * N + i) * 3 + 1] = 110, img[((size_t)j * N + i) * 3 + 2] = 120;
        }
    for (t = 0; t < 35; t += 0.02f) {
        float p[3], fw[3], u[3];
        int x, y;
        gc_plane_at(t, p, fw, u, &sp);
        x = (int)((p[0] + GC_HALF) / (2 * GC_HALF) * N), y = (int)((p[2] + GC_HALF) / (2 * GC_HALF) * N);
        if (x >= 0 && y >= 0 && x < N && y < N) {
            uint8_t *o = &img[((size_t)y * N + x) * 3];
            o[0] = 255, o[1] = (uint8_t)(fmodf(t, 5) < 0.1f ? 255 : 0), o[2] = 255;
        }
    }
    for (i = 0; i < ninsts; i++) {
        int x = (int)((insts[i].pos[0] + GC_HALF) / (2 * GC_HALF) * N), y = (int)((insts[i].pos[2] + GC_HALF) / (2 * GC_HALF) * N);
        if (x >= 0 && y >= 0 && x < N && y < N) {
            uint8_t *o = &img[((size_t)y * N + x) * 3];
            o[0] = 20, o[1] = (uint8_t)(insts[i].kind == GC_IN_COTTONWOOD ? 200 : 110), o[2] = 30;
        }
    }
    for (i = 0; i < ntrack; i++) {
        int x = (int)((track[i][0] + GC_HALF) / (2 * GC_HALF) * N), y = (int)((track[i][2] + GC_HALF) / (2 * GC_HALF) * N);
        if (x >= 0 && y >= 0 && x < N && y < N) {
            uint8_t *o = &img[((size_t)y * N + x) * 3];
            o[0] = 60, o[1] = 40, o[2] = 30;
        }
    }
    fprintf(f, "P6\n%d %d\n255\n", N, N);
    fwrite(img, 1, (size_t)N * N * 3, f);
    fclose(f);
    free(img);
}

/* ---- The pack ------------------------------------------------------------------------------------------------- */
static int cmp_batch(const void *a, const void *b)
{
    const cbatch *x = (const cbatch *)a, *y = (const cbatch *)b;
    if (x->cell != y->cell)
        return x->cell - y->cell;
    if (x->mat != y->mat)
        return x->mat - y->mat;
    if (x->lod != y->lod)
        return x->lod - y->lod;
    return x->part - y->part;
}

static void put_vtx(gc_vtx *o, const cvert *v)
{
    memcpy(o->pos, v->p, 12);
    memcpy(o->nrm, v->n, 12);
    o->rgba[0] = (uint8_t)(clampf(v->alb[0], 0, 1) * 255 + 0.5f);
    o->rgba[1] = (uint8_t)(clampf(v->alb[1], 0, 1) * 255 + 0.5f);
    o->rgba[2] = (uint8_t)(clampf(v->alb[2], 0, 1) * 255 + 0.5f);
    o->rgba[3] = v->alpha;
    memcpy(o->uv0, v->uv, 8);
    o->uv1[0] = o->uv1[1] = 0;
}

static gc_model models[GC_MODELS];

/* a batch over 65535 vertices is split (16-bit indices): triangles moved to a new batch of the same kind */
static void split_big(void)
{
    int b, nb0 = nbatches;
    for (b = 0; b < nb0; b++) {
        cbatch *bt = &batches[b];
        if (bt->nv <= 60000)
            continue;
        fprintf(stderr, "canyongen: batch of cell %d has %d vertices: too many\n", bt->cell, bt->nv);
        exit(1);
    }
}

static int write_pack(const char *path, const float *sun_y)
{
    pakw *w = pakw_new(1, GC_VERSION);
    gc_head h;
    gc_cell cells[ALLCELLS];
    gc_batch *bt;
    gc_vtx *vx;
    uint16_t *ix;
    gc_sprite spr[GC_IN_KINDS];
    size_t nv = 0, ni = 0, i, k;
    int c, nb = 0, mtri[GC_M_COUNT], ntri_lod[3] = { 0, 0, 0 };
    split_big();
    qsort(batches, (size_t)nbatches, sizeof *batches, cmp_batch);
    for (i = 0; i < (size_t)nbatches; i++)
        nv += (size_t)batches[i].nv, ni += (size_t)batches[i].ni;
    bt = (gc_batch *)calloc((size_t)nbatches, sizeof *bt);
    vx = (gc_vtx *)calloc(nv, sizeof *vx);
    ix = (uint16_t *)calloc(ni, sizeof *ix);
    nv = ni = 0;
    memset(cells, 0, sizeof cells);
    memset(mtri, 0, sizeof mtri);
    for (c = 0; c < ALLCELLS; c++) {
        cells[c].kind = (uint8_t)(c < RING0 || c >= MESAC0 ? GC_CELL_CORE : c < SKY0 ? GC_CELL_RING : GC_CELL_SKY);
        if (c >= MESAC0)
            cells[c].canyon = 3;
        cells[c].first_batch = (uint32_t)nb;
        v3(cells[c].min, 1e9f, 1e9f, 1e9f);
        v3(cells[c].max, -1e9f, -1e9f, -1e9f);
        v3(cells[c].lmin, 1e9f, 1e9f, 1e9f);
        v3(cells[c].lmax, -1e9f, -1e9f, -1e9f);
        for (i = 0; i < (size_t)nbatches; i++) {
            cbatch *b = &batches[i];
            if (b->cell != c || !b->ni)
                continue;
            bt[nb].material = (uint8_t)b->mat;
            bt[nb].lod = (uint8_t)b->lod;
            bt[nb].flags = (uint8_t)b->part;
            bt[nb].first_vertex = (uint32_t)nv;
            bt[nb].nverts = (uint32_t)b->nv;
            bt[nb].first_index = (uint32_t)ni;
            bt[nb].nindices = (uint32_t)b->ni;
            mtri[b->mat] += b->ni / 3;
            ntri_lod[b->lod] += b->ni / 3;
            for (k = 0; k < (size_t)b->nv; k++) {
                int j;
                put_vtx(&vx[nv + k], &b->v[k]);
                for (j = 0; j < 3; j++) {
                    if (b->v[k].p[j] < cells[c].min[j]) cells[c].min[j] = b->v[k].p[j];
                    if (b->v[k].p[j] > cells[c].max[j]) cells[c].max[j] = b->v[k].p[j];
                    /* (a canyon segment's LOD box: the canyon itself, below the rim) */
                    if (c < STRIP0 || c >= RING0 || b->v[k].p[1] < -3.0f) {
                        if (b->v[k].p[j] < cells[c].lmin[j]) cells[c].lmin[j] = b->v[k].p[j];
                        if (b->v[k].p[j] > cells[c].lmax[j]) cells[c].lmax[j] = b->v[k].p[j];
                    }
                }
                if (c < NCORE)
                    cells[c].canyon = (uint8_t)chunk_canyon(c);
                else if (c < RING0)
                    cells[c].canyon = 2;    /* (a segment of the canyon's strip: the test's occlusion check) */
            }
            memcpy(ix + ni, b->ix, (size_t)b->ni * 2);
            nv += (size_t)b->nv;
            ni += (size_t)b->ni;
            nb++;
            cells[c].nbatch++;
        }
        if (c >= STRIP0 && c < RING0)
            memcpy(cells[c].rim, seg_rims[c - STRIP0], sizeof cells[c].rim);
        if (cells[c].lmin[0] > cells[c].lmax[0]) {
            memcpy(cells[c].lmin, cells[c].min, 12);
            memcpy(cells[c].lmax, cells[c].max, 12);
        }
    }
    for (c = 0; c < GC_MODELS; c++)
        for (i = 0; i < (size_t)nbatches; i++) {
            cbatch *b = &batches[i];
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
    h.version = GC_VERSION;
    h.ncells = ALLCELLS;
    h.nbatches = (uint32_t)nb;
    h.nverts = (uint32_t)nv;
    h.nindices = (uint32_t)ni;
    h.nimages = GC_T_COUNT;
    h.ninsts = (uint32_t)ninsts;
    h.nquads = (uint32_t)nquads;
    h.ntrack = (uint32_t)ntrack;
    h.lod_dist = 120.0f;
    h.vfar_dist = 650.0f;
    h.track_step = GC_TRACK_STEP;
    memcpy(h.mill, mill_hub, sizeof h.mill);
    sprites_get(spr);
    pakw_section(w, GC_SEC_HEAD, &h, sizeof h);
    pakw_section(w, GC_SEC_CELLS, cells, (uint32_t)sizeof cells);
    pakw_section(w, GC_SEC_BATCHES, bt, (uint32_t)(nb * sizeof *bt));
    pakw_section(w, GC_SEC_VERTS, vx, (uint32_t)(nv * sizeof *vx));
    pakw_section(w, GC_SEC_INDICES, ix, (uint32_t)(ni * sizeof *ix));
    {
        size_t total = (size_t)GC_T_COUNT * sizeof(gc_image), off;
        uint8_t *blob;
        for (c = 0; c < GC_T_COUNT; c++)
            total += (size_t)images[c].w * images[c].h * images[c].bpp;
        blob = (uint8_t *)calloc(total, 1);
        off = (size_t)GC_T_COUNT * sizeof(gc_image);
        for (c = 0; c < GC_T_COUNT; c++) {
            gc_image gi;
            size_t sz = (size_t)images[c].w * images[c].h * images[c].bpp;
            memset(&gi, 0, sizeof gi);
            gi.w = (uint16_t)images[c].w, gi.h = (uint16_t)images[c].h;
            gi.bpp = (uint8_t)images[c].bpp, gi.flags = (uint8_t)images[c].flags;
            gi.offset = (uint32_t)off;
            memcpy(blob + (size_t)c * sizeof gi, &gi, sizeof gi);
            memcpy(blob + off, images[c].px, sz);
            off += sz;
        }
        pakw_section(w, GC_SEC_IMAGES, blob, (uint32_t)total);
        printf("canyongen: %d images, %lu bytes\n", GC_T_COUNT, (unsigned long)total);
        free(blob);
    }
    pakw_section(w, GC_SEC_MODELS, models, (uint32_t)sizeof models);
    pakw_section(w, GC_SEC_INSTS, insts, (uint32_t)(ninsts * sizeof *insts));
    pakw_section(w, GC_SEC_QUADS, quads, (uint32_t)(nquads * sizeof *quads));
    pakw_section(w, GC_SEC_SPRITES, spr, (uint32_t)sizeof spr);
    {
        gc_ground *g = (gc_ground *)malloc((size_t)GC_GR_N * GC_GR_N * sizeof *g);
        uint8_t *kd = (uint8_t *)malloc((size_t)GC_GR_N * GC_GR_N);
        int gi, gj;
        for (gj = 0; gj < GC_GR_N; gj++)
            for (gi = 0; gi < GC_GR_N; gi++) {
                size_t q = (size_t)(gj * 2) * GC_GRID + (size_t)(gi * 2), o = (size_t)gj * GC_GR_N + gi;
                int kk = gkind[q];
                g[o].y = (int16_t)lrintf(clampf(hgt[q], -3000, 3000) * 10);
                g[o].sun_y = (int16_t)lrintf(clampf(sun_y[o], -3000, 3000) * 10);
                kd[o] = (uint8_t)(kk == GK_SAND || kk == GK_ROAD ? GC_GK_SAND : kk == GK_BED ? GC_GK_WATER
                                  : kk == GK_FLOOD || kk == GK_BANK ? GC_GK_GRASS : GC_GK_ROCK);
            }
        pakw_section(w, GC_SEC_GROUND, g, (uint32_t)((size_t)GC_GR_N * GC_GR_N * sizeof *g));
        pakw_section(w, GC_SEC_KINDS, kd, (uint32_t)((size_t)GC_GR_N * GC_GR_N));
        free(g);
        free(kd);
    }
    pakw_section(w, GC_SEC_TRACK, track, (uint32_t)(ntrack * 3 * sizeof(float)));
    {
        int cat[4][3], b2;
        memset(cat, 0, sizeof cat);
        for (b2 = 0; b2 < nb; b2++) {
            int cc;
            for (cc = 0; cc < ALLCELLS; cc++)
                if (b2 >= (int)cells[cc].first_batch && b2 < (int)(cells[cc].first_batch + cells[cc].nbatch))
                    break;
            cat[cc < NCORE ? 0 : cc < RING0 ? 1 : cc < SKY0 ? 2 : 3][bt[b2].lod] += (int)bt[b2].nindices / 3;
        }
        printf("canyongen: triangles (all/near/far): core %d/%d/%d, strip %d/%d/%d, ring %d/%d/%d, sky %d\n",
               cat[0][0], cat[0][1], cat[0][2], cat[1][0], cat[1][1], cat[1][2], cat[2][0], cat[2][1], cat[2][2], cat[3][0]);
    }
    printf("canyongen: %d cells, %d batches, %lu vertices, %lu triangles (near %d, far %d, all %d), %d plants, %d cut-out quads\n",
           ALLCELLS, nb, (unsigned long)nv, (unsigned long)(ni / 3), ntri_lod[GC_LOD_NEAR], ntri_lod[GC_LOD_FAR],
           ntri_lod[GC_LOD_ALL], ninsts, nquads);
    for (c = 0; c < GC_M_COUNT; c++)
        printf("canyongen: material %d: %d triangles\n", c, mtri[c]);
    free(bt);
    free(vx);
    free(ix);
    return pakw_write(w, path);
}

int main(int argc, char **argv)
{
    float *light, *sun_y;
    if (argc < 2) {
        fprintf(stderr, "usage: canyongen OUT.PAK [MAP.PPM]\n");
        return 2;
    }
    paint_textures();
    terrain_build();
    /* the ranch's yard is bare earth */
    {
        int i, j;
        for (j = 0; j < GC_GRID; j++)
            for (i = 0; i < GC_GRID; i++) {
                size_t q = (size_t)j * GC_GRID + i;
                if (gkind[q] == GK_FLOOD && ranch_yard(-GC_HALF + i * GC_STEP, -GC_HALF + j * GC_STEP))
                    gkind[q] = GK_ROAD;
            }
    }
    ring_build();
    /* the props first: they cast shadows on the land */
    arch_build();
    hoodoos_build();
    trestle_build(track, ntrack);
    ranch_build();
    occluders_ready();
    light = (float *)malloc((size_t)GC_GRID * GC_GRID * 3 * sizeof *light);
    sun_y = (float *)malloc((size_t)GC_GR_N * GC_GR_N * sizeof *sun_y);
    bake_grid(light, sun_y);
    terrain_meshes(light);
    river_ribbon();
    sandbars();
    track_build();                      /* (on the meshes: after them) */
    plants_place();
    {   /* the cut-outs' colours: the light where they stand */
        int k, j;
        for (k = 0; k < nquads; k++) {
            float p[3] = { 0, 0, 0 }, l[3], n[3] = { 0, 1, 0 };
            for (j = 0; j < 4; j++)
                p[0] += quads[k].p[j][0] / 4, p[1] += quads[k].p[j][1] / 4, p[2] += quads[k].p[j][2] / 4;
            bake_point(p, n, l);
            for (j = 0; j < 3; j++)
                l[j] *= quads[k].rgba[j] / 255.0f;
            gc_fit(l);
            for (j = 0; j < 3; j++)
                quads[k].rgba[j] = (uint8_t)(l[j] * 255 + 0.5f);
        }
    }
    sky_build();
    {
        static gc_model ms[GC_MODELS];
        models_build(ms);
        memcpy(models, ms, sizeof ms);
    }
    bake_vertices();
    check_flight();
    if (argc > 2)
        write_map(argv[2]);
    if (write_pack(argv[1], sun_y) != 0)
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
        printf("canyongen: %s %ld bytes, hash %08lx\n", argv[1], total, (unsigned long)crc);
    }
    return 0;
}
