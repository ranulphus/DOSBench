/* fgmodel.c - GFORS's models (fg.h): three trees (a spruce, a beech, a birch) at three levels of detail, each a bark
 * part (trunk and branches: tubes over the bark atlas) and a leaf part (cards from the foliage atlas), unit height;
 * a fern; patches of grass and of meadow (4 m square, their tufts on the ground the test lays them on); and the
 * static pieces the valley places: rocks, fallen logs, the ruined chapel, the footbridge, the dry-stone wall and
 * its stile.
 *
 * Vertex colours: bark and stone tint (RGB) and ambient occlusion (A); leaves the same. aux: a model's (slot 0, its
 * sway, its phase, its moss); a static mesh's (0, its wetness, 0, its moss). */
#include "fg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float UP[3] = { 0, 1, 0 };

static uint32_t rgba_of(float r, float g, float b, float a)
{
    uint32_t R = (uint32_t)(clampf(r, 0, 1) * 255 + 0.5f), G = (uint32_t)(clampf(g, 0, 1) * 255 + 0.5f);
    uint32_t B = (uint32_t)(clampf(b, 0, 1) * 255 + 0.5f), A = (uint32_t)(clampf(a, 0, 1) * 255 + 0.5f);
    return R << 24 | G << 16 | B << 8 | A;
}

/* a unit vector perpendicular to d */
static void perp(float *o, const float *d)
{
    const float x[3] = { 1, 0, 0 }, z[3] = { 0, 0, 1 };
    cross3(o, d, fabsf(d[1]) < 0.9f ? UP : (fabsf(d[0]) < 0.9f ? x : z));
    norm3(o);
}

/* turn v about the unit axis k by a radians */
static void rot(float *o, const float *v, const float *k, float a)
{
    float c = cosf(a), s = sinf(a), kv[3], d = dot3(k, v);
    int i;
    cross3(kv, k, v);
    for (i = 0; i < 3; i++)
        o[i] = v[i] * c + kv[i] * s + k[i] * d * (1 - c);
}

/* ---- Tubes: bark ---------------------------------------------------------------------------------------- */
typedef struct tube_opt {
    int sides, segs, col;               /* the bark atlas's column */
    float sway0, sway1, phase, moss;    /* sway at its start and end, its phase, moss */
    float ao0, ao1;                     /* occlusion at its ends */
    float vscale;                       /* v a metre */
    float flare;                        /* a trunk's root flare at its foot (0 none) */
    float tint;                         /* its colour's brightness (0: 1) */
} tube_opt;

/* from a to b bending through c (a quadratic), radius ra to rb */
static void tube(fmesh *m, const float *a, const float *c, const float *b, float ra, float rb, const tube_opt *o,
                 float v0)
{
    int i, k, base = m->nv;
    float ref[3], prev[3], len = 0;
    float d0[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
    norm3(d0);
    perp(ref, d0);
    memcpy(prev, a, sizeof prev);
    for (i = 0; i <= o->segs; i++) {
        float t = (float)i / o->segs, u = 1 - t, p[3], tg[3], s1[3], s2[3], r;
        int j;
        for (j = 0; j < 3; j++) {
            p[j] = u * u * a[j] + 2 * u * t * c[j] + t * t * b[j];
            tg[j] = 2 * u * (c[j] - a[j]) + 2 * t * (b[j] - c[j]);
        }
        norm3(tg);
        len += sqrtf((p[0] - prev[0]) * (p[0] - prev[0]) + (p[1] - prev[1]) * (p[1] - prev[1]) +
                     (p[2] - prev[2]) * (p[2] - prev[2]));
        memcpy(prev, p, sizeof prev);
        cross3(s1, tg, ref);                    /* the ring's frame, carried along */
        norm3(s1);
        cross3(s2, s1, tg);
        memcpy(ref, s2, sizeof ref);
        r = ra + (rb - ra) * t;
        if (o->flare > 0)
            r *= 1 + o->flare * expf(-len / (ra * 2.0f));
        for (k = 0; k <= o->sides; k++) {
            float a2 = (float)k / o->sides * 2 * FG_PI, n[3], q[3], uu;
            int vi;
            for (j = 0; j < 3; j++) {
                n[j] = s1[j] * cosf(a2) + s2[j] * sinf(a2);
                q[j] = p[j] + n[j] * r;
            }
            uu = o->col * 0.25f + 0.004f + 0.242f * (float)k / o->sides;
            {
                float tn = o->tint > 0 ? o->tint : 1.0f;
                vi = fm_v(m, q, n, rgba_of(tn, tn * 0.92f, tn * 0.86f, o->ao0 + (o->ao1 - o->ao0) * t), uu, v0 + len * o->vscale);
            }
            fm_aux(m, vi, 0, o->sway0 + (o->sway1 - o->sway0) * t, o->phase, o->moss * (1 - t));
        }
    }
    for (i = 0; i < o->segs; i++)
        for (k = 0; k < o->sides; k++) {
            int a0 = base + i * (o->sides + 1) + k, a1 = a0 + 1, b0 = a0 + o->sides + 1, b1 = b0 + 1;
            fm_quad(m, a0, a1, b1, b0);
        }
}

/* ---- Cards: foliage --------------------------------------------------------------------------------------- */
enum { ALONG_U, ALONG_V };
/* A strip of n + 1 rows: row i at centre p[i], across side[i] (half width w[i]), normal nrm[i], along t[i] (0..1
 * from the base to the tip); the cell's u (ALONG_U) or v (ALONG_V, the base at v1) along it. */
static void strip(fmesh *m, int n, const float (*p)[3], const float (*side)[3], const float *w, const float (*nrm)[3],
                  const float *t, const float *cell, int along, uint32_t col, const float *sway, const float *ao,
                  float phase)
{
    int i, base = m->nv;
    for (i = 0; i <= n; i++) {
        int s;
        for (s = -1; s <= 1; s += 2) {
            float q[3], u, v;
            int j, vi;
            for (j = 0; j < 3; j++)
                q[j] = p[i][j] + side[i][j] * w[i] * (float)s;
            if (along == ALONG_U)
                u = cell[0] + (cell[2] - cell[0]) * t[i], v = s < 0 ? cell[1] : cell[3];
            else
                v = cell[3] + (cell[1] - cell[3]) * t[i], u = s < 0 ? cell[0] : cell[2];
            vi = fm_v(m, q, nrm[i], (col & 0xFFFFFF00u) | (uint32_t)(clampf(ao[i], 0, 1) * 255 + 0.5f), u, v);
            fm_aux(m, vi, 0, sway[i], phase, 0);
        }
    }
    for (i = 0; i < n; i++)
        fm_quad(m, base + i * 2, base + i * 2 + 2, base + i * 2 + 3, base + i * 2 + 1);
}

/* a flat card: from base p along dir (length len), across side (width wid), one row */
static void card(fmesh *m, const float *p, const float *dir, const float *side, float len, float wid, const float *nrm,
                 const float *cell, int along, uint32_t col, float sway0, float sway1, float ao0, float ao1, float phase)
{
    float pp[2][3], ss[2][3], ww[2] = { wid * 0.5f, wid * 0.5f }, nn[2][3], tt[2] = { 0, 1 }, sw[2] = { sway0, sway1 };
    float aa[2] = { ao0, ao1 };
    int j;
    for (j = 0; j < 3; j++) {
        pp[0][j] = p[j], pp[1][j] = p[j] + dir[j] * len;
        ss[0][j] = ss[1][j] = side[j];
        nn[0][j] = nn[1][j] = nrm[j];
    }
    strip(m, 1, (const float (*)[3])pp, (const float (*)[3])ss, ww, (const float (*)[3])nn, tt, cell, along, col, sw, aa,
          phase);
}

/* a leaf card's normal: its own facing, but mostly out from the crown's middle (a soft, rounded crown) */
static void crown_normal(float *o, const float *p, const float *centre, const float *face, float face_k)
{
    float out[3] = { p[0] - centre[0], (p[1] - centre[1]) * 0.8f + 0.25f, p[2] - centre[2] };
    int j;
    norm3(out);
    for (j = 0; j < 3; j++)
        o[j] = out[j] + face[j] * face_k + UP[j] * 0.2f;
    norm3(o);
}

static void scale_mesh(fmesh *m, float k)
{
    int i, j;
    for (i = 0; i < m->nv; i++)
        for (j = 0; j < 3; j++)
            m->v[i].pos[j] *= k;
}

static uint32_t leaf_tint(rng *r, float base_r, float base_g, float base_b)
{
    float v = rng_range(r, 0.86f, 1.12f), h = rng_range(r, -0.06f, 0.06f);
    return rgba_of(base_r * v * (1 + h), base_g * v, base_b * v * (1 - h), 1);
}

/* ---- The spruce: a straight trunk, whorls of drooping branches carrying sprays, a conical crown ------------ */
#define SPRUCE_H 22.0f
static void spruce(int lod)
{
    fmesh *bark = fm_new(GF_K_MODEL, GF_PART_BARK, GF_MOD_SPRUCE + 3 * lod, GF_MF_CAST, -1);
    fmesh *leaf = fm_new(GF_K_MODEL, GF_PART_LEAF, GF_MOD_SPRUCE + 3 * lod, GF_MF_CAST, -1);
    rng r = { 1001u + (uint32_t)lod };
    const float H = SPRUCE_H, *cell = fa_cells[GF_FA_SPRUCE];
    float a[3] = { 0, -0.3f, 0 }, b[3] = { 0, H, 0 }, c[3] = { 0, H * 0.5f, 0 };
    tube_opt to = { 8, 12, 0, 0, 0.010f, 0, 0.0f, 0.45f, 1.0f, 0.25f, 0.45f, 0 };
    float y, crown_c[3] = { 0, H * 0.45f, 0 };
    int tier = 0;
    if (lod == 2) {                             /* two crossed cards of the whole tree */
        int k;
        const float *fc = fa_cells[GF_FA_FAR_SPRUCE];
        for (k = 0; k < 2; k++) {
            float d[3] = { 0, 1, 0 }, s[3] = { k ? 0.0f : 1.0f, 0, k ? 1.0f : 0.0f }, p[3] = { 0, -0.2f, 0 }, n[3];
            float face[3] = { k ? 1.0f : 0.0f, 0, k ? 0.0f : 1.0f };
            v3(n, face[0] * 0.3f, 0.5f, face[2] * 0.3f);
            norm3(n);
            card(leaf, p, d, s, H + 0.2f, H, n, fc, ALONG_V, rgba_of(1, 1, 1, 1), 0, 0.006f, 0.7f, 1.0f, 0);
        }
        bark->flags = 0;                        /* (no bark part: the trunk is in the card) */
        scale_mesh(leaf, 1.0f / H);
        return;
    }
    if (lod == 1)
        to.sides = 6, to.segs = 4;
    tube(bark, a, c, b, 0.34f, 0.03f, &to, 0);
    for (y = 2.2f; y < H - 0.6f; y += lod ? 1.7f : 1.05f, tier++) {
        float t = (y - 2.2f) / (H - 2.8f), L = 5.2f * powf(1 - t, 0.85f) + 0.5f, az0 = rng_f(&r) * 2 * FG_PI;
        int nb = 5, k;
        for (k = 0; k < nb; k++) {
            float az = az0 + (float)k / nb * 2 * FG_PI + rng_range(&r, -0.3f, 0.3f), droop = 0.25f + 0.25f * (1 - t);
            float out[3] = { cosf(az), 0, sinf(az) }, base[3] = { out[0] * 0.15f, y, out[2] * 0.15f }, mid[3], tip[3];
            float side[3], ph = rng_f(&r), len = L * rng_range(&r, 0.85f, 1.1f);
            int j, hk;
            v3(mid, out[0] * len * 0.5f, y - droop * len * 0.25f, out[2] * len * 0.5f);
            v3(tip, out[0] * len, y - droop * len * 0.3f + 0.15f * len * (1 - t), out[2] * len);
            if (!lod && t < 0.6f) {
                tube_opt bo = { 3, 1, 0, 0.004f, 0.022f, ph, 0, 0.5f, 0.8f, 1.0f, 0, 0 };
                float bt[3];
                for (j = 0; j < 3; j++)
                    bt[j] = mid[j] + (tip[j] - mid[j]) * 0.5f;
                tube(bark, base, mid, bt, 0.05f * len / 5.0f + 0.012f, 0.008f, &bo, 0);
            }
            cross3(side, out, UP);
            norm3(side);
            for (hk = 0; hk < (lod ? 3 : 4); hk++) {   /* two cards in a shallow V along the branch, (near) a skirt
                                                     * of sprays hanging under it, and a card upright through it
                                                     * (seen edge-on, the V's are strips: the upright one isn't) */
                int half = hk < 2 ? hk : lod ? 3 : hk;
                float tilt = half == 3 ? 1.5708f : half == 2 ? 1.35f : (half ? 1 : -1) * 0.42f, s2[3], pts[3][3], sd[3][3], wv[3];
                float nv[3][3], tv[3] = { 0, 1, 1 };
                float sw[3], ao[3], face[3];
                int i;
                rot(s2, side, out, tilt);
                cross3(face, s2, out);
                if (face[1] < 0)
                    face[0] = -face[0], face[1] = -face[1], face[2] = -face[2];
                for (i = 0; i < 3; i++) {
                    float u = 0.12f + 0.98f * tv[i], uu = 1 - u;
                    for (j = 0; j < 3; j++) {
                        /* along the branch's curve: base, mid, tip */
                        pts[i][j] = uu * uu * base[j] + 2 * uu * u * mid[j] + u * u * tip[j];
                        sd[i][j] = s2[j];
                    }
                    wv[i] = len * (lod ? 0.46f - 0.1f * tv[i] : 0.44f - 0.12f * tv[i]) + 0.3f;
                    if (half == 3)              /* (the upright card: narrower) */
                        wv[i] *= 0.6f;
                    if (half == 2) {            /* (the skirt: its top edge along the branch) */
                        wv[i] *= 0.55f;
                        for (j = 0; j < 3; j++)
                            pts[i][j] -= s2[j] * wv[i] * (s2[1] < 0 ? -0.9f : 0.9f);
                    }
                    crown_normal(nv[i], pts[i], crown_c, face, 0.4f);
                    sw[i] = 0.006f + 0.02f * tv[i] * (0.4f + t);
                    ao[i] = clampf(0.55f + 0.35f * tv[i] + 0.25f * t, 0, 1);
                }
                strip(leaf, 1, (const float (*)[3])pts, (const float (*)[3])sd, wv, (const float (*)[3])nv, tv, cell,
                      ALONG_U, leaf_tint(&r, 0.95f, 1.0f, 0.95f), sw, ao, ph);
            }
        }
    }
    {                                           /* the leader: crossed cards at the top */
        int k;
        for (k = 0; k < 2; k++) {
            float d[3] = { 0, 1, 0 }, s[3] = { k ? 0.0f : 1.0f, 0, k ? 1.0f : 0.0f }, p[3] = { 0, H - 1.8f, 0 }, n[3] = { 0.3f, 0.9f, 0.3f };
            norm3(n);
            card(leaf, p, d, s, 2.2f, 1.2f, n, cell, ALONG_U, rgba_of(1.05f, 1.1f, 1.0f, 1), 0.02f, 0.03f, 0.9f, 1.0f,
                 0.3f);
        }
    }
    (void)tier;
    scale_mesh(bark, 1.0f / H);
    scale_mesh(leaf, 1.0f / H);
}

/* ---- Broadleaves: limbs branching, leaf clusters at the twigs ---------------------------------------------- */
typedef struct grow {
    fmesh *bark, *leaf;
    rng r;
    int lod, birch, maxlevel, col;
    float crown[3], H;
} grow;

static void leaves_at(grow *g, const float *p, const float *dir, int n, float size, float phase, float level_t)
{
    int k;
    const float *cell = fa_cells[g->birch ? GF_FA_BIRCH : GF_FA_BEECH];
    for (k = 0; k < n; k++) {
        float d[3], s[3], q[3], face[3], nrm[3], up = g->birch ? -1.0f : 1.0f;
        float sz = size * rng_range(&g->r, 0.8f, 1.15f), j3[3];
        int j;
        for (j = 0; j < 3; j++)
            j3[j] = rng_range(&g->r, -1, 1);
        if (g->birch) {                         /* hanging: the cell's top at the twig */
            v3(d, dir[0] * 0.3f + j3[0] * 0.25f, -1.0f, dir[2] * 0.3f + j3[2] * 0.25f);
        } else {
            v3(d, dir[0] + j3[0] * 0.7f, dir[1] * 0.6f + 0.5f + j3[1] * 0.4f, dir[2] + j3[2] * 0.7f);
        }
        norm3(d);
        perp(s, d);
        rot(s, s, d, rng_f(&g->r) * FG_PI);
        cross3(face, s, d);
        for (j = 0; j < 3; j++)
            q[j] = p[j] + j3[j] * size * 0.35f - (up < 0 ? 0 : d[j] * sz * 0.35f);
        if (up < 0)                             /* (a hanging card runs down from its top: base at the twig) */
            for (j = 0; j < 3; j++)
                d[j] = -d[j];
        crown_normal(nrm, q, g->crown, face, 0.35f);
        {
            float dist = sqrtf((q[0] - g->crown[0]) * (q[0] - g->crown[0]) + (q[2] - g->crown[2]) * (q[2] - g->crown[2]));
            float ao = clampf(0.5f + 0.5f * dist / (g->H * 0.3f) + 0.15f * level_t, 0.45f, 1.0f);
            uint32_t col = g->birch ? leaf_tint(&g->r, 1.0f, 1.0f, 0.95f) : leaf_tint(&g->r, 1.0f, 1.0f, 1.0f);
            if (up < 0) {                       /* hanging: from the twig down: v from the cell's top */
                float base[3];
                for (j = 0; j < 3; j++)
                    base[j] = q[j] + d[j] * sz;
                for (j = 0; j < 3; j++)
                    d[j] = -d[j];
                card(g->leaf, base, d, s, sz, sz, nrm, cell, ALONG_V, col, 0.03f, 0.02f, ao, ao * 0.9f, phase);
            } else
                card(g->leaf, q, d, s, sz, sz, nrm, cell, ALONG_V, col, 0.02f, 0.035f, ao * 0.9f, ao, phase);
        }
    }
}

static void limb(grow *g, const float *a, const float *dir, float len, float r, int level, float sway0)
{
    float b[3], c[3], d[3], ph = rng_f(&g->r);
    float bend = g->birch ? (level >= 1 ? -0.25f : 0.05f) : 0.22f;      /* beech curves up, the birch's droop */
    int j, nchild, k;
    float sway1 = sway0 + (level == 0 ? 0.008f : 0.012f);
    tube_opt o = { level == 0 ? 8 : level == 1 ? 5 : 3, level == 0 ? 7 : level == 1 ? 3 : 1,
                   g->col, sway0, sway1, ph, level == 0 && !g->birch ? 0.6f : 0, level == 0 ? 0.45f : 0.8f, 1.0f,
                   level == 0 ? 0.25f : 0.5f, level == 0 ? 0.35f : 0, 0 };
    if (g->birch && level >= 1)                 /* (a birch's twigs are dark: no white threads from above) */
        o.tint = level == 1 ? 0.55f : 0.32f;
    if (g->lod == 1) {
        o.sides = o.sides > 4 ? o.sides - 2 : 3;
        o.segs = o.segs > 2 ? o.segs / 2 : 1;
    }
    for (j = 0; j < 3; j++) {
        b[j] = a[j] + dir[j] * len + UP[j] * len * bend * 0.5f;
        c[j] = a[j] + dir[j] * len * 0.5f + UP[j] * len * bend * (bend > 0 ? 0.05f : 0.3f);
    }
    if (!(g->lod == 1 && level >= 3))
        tube(g->bark, a, c, b, r, r * (level == 0 ? 0.55f : 0.45f), &o, 0);
    if (level >= g->maxlevel) {
        float t[3];
        for (j = 0; j < 3; j++)
            t[j] = b[j] - a[j];
        norm3(t);
        leaves_at(g, b, t, g->lod ? (g->birch ? 2 : 6) : (g->birch ? 5 : 7), g->lod ? (g->birch ? 2.4f : 2.6f) : (g->birch ? 1.25f : 1.35f),
                  ph, 1);
        if (!g->lod) {                          /* and along its last half */
            float m[3];
            for (j = 0; j < 3; j++)
                m[j] = a[j] + (b[j] - a[j]) * 0.6f;
            leaves_at(g, m, t, g->birch ? 3 : 3, g->birch ? 1.1f : 1.2f, ph, 0.6f);
        }
        return;
    }
    nchild = level == 0 ? (g->birch ? (g->lod ? 6 : 8) : 3) : level == 1 ? (g->birch && g->lod ? 2 : 3) : 2;
    for (k = 0; k < nchild; k++) {
        float at = level == 0 ? (g->birch ? 0.35f + 0.6f * k / nchild : 0.9f + 0.05f * k) : 0.45f + 0.5f * (k + 1) / (nchild + 1);
        float p[3], ax[3], nd[3], ang, uu = 1 - at;
        for (j = 0; j < 3; j++)
            p[j] = uu * uu * a[j] + 2 * uu * at * c[j] + at * at * b[j];
        for (j = 0; j < 3; j++)
            d[j] = b[j] - a[j];
        norm3(d);
        perp(ax, d);
        rot(ax, ax, d, (float)k / nchild * 2 * FG_PI + rng_range(&g->r, -0.5f, 0.5f) + (float)level);
        ang = g->birch ? (level == 0 ? rng_range(&g->r, 0.6f, 0.85f) : rng_range(&g->r, 0.5f, 0.9f))
                       : rng_range(&g->r, 0.45f, 0.8f);
        rot(nd, d, ax, ang);
        if (!g->birch && level == 0)
            nd[1] = fmaxf(nd[1], 0.55f);
        norm3(nd);
        limb(g, p, nd, len * (level == 0 ? (g->birch ? 0.32f - 0.12f * at : 0.62f) : 0.68f) * rng_range(&g->r, 0.85f, 1.1f),
             r * (level == 0 ? (g->birch ? 0.28f : 0.62f) : 0.55f), level + 1, sway1);
    }
    if (g->birch && level == 0)                 /* the birch's leader: twigs at its top */
        leaves_at(g, b, UP, g->lod ? 3 : 8, g->lod ? 2.0f : 1.2f, ph, 1);
}

static void broad(int species, int lod)
{
    grow g;
    int birch = species == GF_MOD_BIRCH;
    float a[3] = { 0, -0.3f, 0 }, d[3] = { 0, 1, 0 };
    memset(&g, 0, sizeof g);
    g.bark = fm_new(GF_K_MODEL, GF_PART_BARK, species + 3 * lod, GF_MF_CAST, -1);
    g.leaf = fm_new(GF_K_MODEL, GF_PART_LEAF, species + 3 * lod, GF_MF_CAST, -1);
    g.r.s = (birch ? 3001u : 2001u) + (uint32_t)lod;
    g.lod = lod, g.birch = birch, g.col = birch ? 2 : 1;
    g.H = birch ? 18.0f : 20.0f;
    v3(g.crown, 0, birch ? 11.5f : 12.5f, 0);
    if (lod == 2) {
        int k;
        const float *fc = fa_cells[birch ? GF_FA_FAR_BIRCH : GF_FA_FAR_BROAD];
        for (k = 0; k < 2; k++) {
            float dd[3] = { 0, 1, 0 }, s[3] = { k ? 0.0f : 1.0f, 0, k ? 1.0f : 0.0f }, p[3] = { 0, -0.2f, 0 }, n[3];
            v3(n, k ? 0.3f : 0.0f, 0.6f, k ? 0.0f : 0.3f);
            norm3(n);
            card(g.leaf, p, dd, s, g.H + 0.2f, g.H, n, fc, ALONG_V, rgba_of(1, 1, 1, 1), 0, 0.006f, 0.75f, 1.0f, 0);
        }
        g.bark->flags = 0;
        scale_mesh(g.leaf, 1.0f / g.H);
        return;
    }
    g.maxlevel = birch ? 2 : lod ? 2 : 3;
    if (birch) {
        float tilt[3] = { 0.05f, 1, 0.03f };
        norm3(tilt);
        limb(&g, a, tilt, g.H * 0.92f, 0.20f, 0, 0);
    } else
        limb(&g, a, d, 5.6f, 0.38f, 0, 0);
    scale_mesh(g.bark, 1.0f / g.H);
    scale_mesh(g.leaf, 1.0f / g.H);
}

/* ---- Ferns: fronds arching out of a crown (the second: fewer, longer, more upright, darker) ---------------- */
static void fern(int model, int n, float l0, float l1, float r0, float r1, float tint, uint32_t seed)
{
    fmesh *m = fm_new(GF_K_MODEL, GF_PART_LEAF, model, 0, -1);
    rng r;
    const float *cell = fa_cells[GF_FA_FERN];
    int k;
    fm_new(GF_K_MODEL, GF_PART_BARK, model, 0, -1);            /* (no bark: empty) */
    r.s = seed;
    for (k = 0; k < n; k++) {
        float az = (float)k / n * 2 * FG_PI + rng_range(&r, -0.25f, 0.25f), L = rng_range(&r, l0, l1);
        float rise = rng_range(&r, r0, r1), out[3] = { cosf(az), 0, sinf(az) }, side[3], ph = rng_f(&r);
        float pts[6][3], sd[6][3], w[6], nv[6][3], tv[6], sw[6], ao[6], roll = rng_range(&r, -0.35f, 0.35f);
        int i, j;
        cross3(side, out, UP);
        norm3(side);
        for (i = 0; i <= 5; i++) {
            float t = (float)i / 5, h = L * (rise * sinf(FG_PI * 0.85f * t) + 0.05f) - 0.02f, s2[3], f[3];
            for (j = 0; j < 3; j++)
                pts[i][j] = out[j] * L * t * (1.0f - rise * 0.35f) + UP[j] * h;
            rot(s2, side, out, roll + 0.3f * t);
            memcpy(sd[i], s2, sizeof s2);
            w[i] = 0.21f * L * (0.55f + 0.45f * sinf(FG_PI * (0.25f + 0.75f * t)));
            cross3(f, s2, out);
            if (f[1] < 0)
                f[0] = -f[0], f[1] = -f[1], f[2] = -f[2];
            for (j = 0; j < 3; j++)
                nv[i][j] = f[j] * 0.6f + UP[j] * 0.45f + out[j] * 0.3f;
            norm3(nv[i]);
            tv[i] = t;
            sw[i] = 0.30f * t * t;
            ao[i] = 0.35f + 0.6f * t;
        }
        strip(m, 5, (const float (*)[3])pts, (const float (*)[3])sd, w, (const float (*)[3])nv, tv, cell, ALONG_V,
              leaf_tint(&r, 0.80f * tint, 0.82f * tint, 0.76f * tint), sw, ao, ph);
    }
}

/* ---- Patches: 4 m square: clumps of sward cards crossing (a continuous mat of blades), tufts between them, and
 * in the meadow's flowers ----------------------------------------------------------------------------------- */
static void patch(int model, int flowers, uint32_t seed)
{
    fmesh *m = fm_new(GF_K_MODEL, GF_PART_LEAF, model, 0, -1);
    rng r;
    int k, c, nclump = flowers ? 11 : 15, ntuft = flowers ? 30 : 18;
    fm_new(GF_K_MODEL, GF_PART_BARK, model, 0, -1);            /* (no bark) */
    r.s = seed;
    for (k = 0; k < nclump; k++) {
        float cx = rng_range(&r, 0.3f, GF_PATCH - 0.3f), cz = rng_range(&r, 0.3f, GF_PATCH - 0.3f), a0 = rng_f(&r) * FG_PI;
        float hk = rng_range(&r, 0.7f, 1.25f);
        int dry = rng_f(&r) < 0.22f;
        for (c = 0; c < 3; c++) {
            float a = a0 + c * FG_PI / 3 + rng_range(&r, -0.2f, 0.2f), s[3] = { cosf(a), 0, sinf(a) };
            float p[3] = { cx + rng_range(&r, -0.15f, 0.15f), -0.05f, cz + rng_range(&r, -0.15f, 0.15f) };
            float d[3] = { 0, 1, 0 }, h = rng_range(&r, 0.22f, 0.42f) * hk, wd = rng_range(&r, 0.85f, 1.35f);
            float nrm[3] = { -s[2] * 0.3f, 1, s[0] * 0.3f }, t = rng_range(&r, 0.85f, 1.08f);
            norm3(nrm);
            card(m, p, d, s, h, wd, nrm, fa_cells[dry ? GF_FA_SWARD1 : GF_FA_SWARD0], ALONG_V,
                 rgba_of(t * rng_range(&r, 0.92f, 1.05f), t, t * rng_range(&r, 0.85f, 1.0f), 1), 0, 0.5f * h, 0.45f, 1.0f,
                 rng_f(&r));
        }
    }
    for (k = 0; k < ntuft; k++) {
        float x = rng_range(&r, 0.1f, GF_PATCH - 0.1f), z = rng_range(&r, 0.1f, GF_PATCH - 0.1f);
        float h = rng_range(&r, 0.22f, 0.5f), wd = h * rng_range(&r, 1.1f, 1.5f), az = rng_f(&r) * FG_PI, ph = rng_f(&r);
        float pick = rng_f(&r);
        int kind = flowers && pick < 0.75f ? (pick < 0.4f ? GF_FA_FLOWER0 : GF_FA_FLOWER1)
                                           : (pick < 0.85f ? GF_FA_GRASS0 : GF_FA_GRASS1);
        if (kind == GF_FA_FLOWER0 || kind == GF_FA_FLOWER1)
            h *= 1.15f;
        for (c = 0; c < 2; c++) {
            float a = az + c * FG_PI * 0.5f, s[3] = { cosf(a), 0, sinf(a) }, p[3] = { x, -0.04f, z }, d[3] = { 0, 1, 0 };
            float nrm[3] = { -s[2] * 0.25f, 1, s[0] * 0.25f };
            norm3(nrm);
            card(m, p, d, s, h, wd, nrm, fa_cells[kind], ALONG_V, leaf_tint(&r, 0.95f, 0.95f, 0.95f), 0, 0.55f * h, 0.5f,
                 1.0f, ph);
        }
    }
}

/* ---- Rocks: a displaced icosphere ------------------------------------------------------------------------ */
static float vn3(float x, float y, float z, uint32_t seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z), dx, dy, dz;
    float fx = x - ix, fy = y - iy, fz = z - iz, s = 0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy), fz = fz * fz * (3 - 2 * fz);
    for (dz = 0; dz < 2; dz++)
        for (dy = 0; dy < 2; dy++)
            for (dx = 0; dx < 2; dx++) {
                float w = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy) * (dz ? fz : 1 - fz);
                s += w * hashf((uint32_t)(ix + dx) * 73856093u ^ (uint32_t)(iy + dy) * 19349663u ^
                                   (uint32_t)(iz + dz) * 83492791u, seed);
            }
    return s;
}

void rock_add(fmesh *m, const float *c, const float *rad, float yaw, int detail, float moss, float wet, uint32_t seed)
{
    rock_shape(m, c, rad, yaw, detail, 0, moss, wet, seed);
}

/* cuts 0: a rounded stone, smooth normals; else an angular boulder: the sphere cut flat by that many planes (its
 * facets), every triangle its own normal (the facets' edges sharp), the part under the ground flattened */
void rock_shape(fmesh *m, const float *c, const float *rad, float yaw, int detail, int cuts, float moss, float wet,
                uint32_t seed)
{
    static float vt[642][3];
    static int tri[1280][3];
    int nv = 12, nt = 20, lv, i, base = m->nv;
    const float t = 1.618034f;
    static const int ico[20][3] = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 },
                                    { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 }, { 3, 9, 4 }, { 3, 4, 2 },
                                    { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 },
                                    { 8, 6, 7 }, { 9, 8, 1 } };
    float iv[12][3] = { { -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t },
                        { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
    for (i = 0; i < 12; i++) {
        memcpy(vt[i], iv[i], sizeof vt[i]);
        norm3(vt[i]);
    }
    memcpy(tri, ico, sizeof ico);
    for (lv = 0; lv < detail; lv++) {           /* each triangle into four, midpoints on the sphere */
        int nt2 = 0, k;
        static int out[1280][3];
        for (k = 0; k < nt; k++) {
            int mid[3], e;
            for (e = 0; e < 3; e++) {
                int a = tri[k][e], b = tri[k][(e + 1) % 3], f, found = -1;
                float m3[3];
                for (f = 0; f < 3; f++)
                    m3[f] = (vt[a][f] + vt[b][f]) * 0.5f;
                norm3(m3);
                for (f = 12; f < nv && found < 0; f++)
                    if (fabsf(vt[f][0] - m3[0]) + fabsf(vt[f][1] - m3[1]) + fabsf(vt[f][2] - m3[2]) < 1e-5f)
                        found = f;
                if (found < 0) {
                    memcpy(vt[nv], m3, sizeof m3);
                    found = nv++;
                }
                mid[e] = found;
            }
            out[nt2][0] = tri[k][0], out[nt2][1] = mid[0], out[nt2++][2] = mid[2];
            out[nt2][0] = tri[k][1], out[nt2][1] = mid[1], out[nt2++][2] = mid[0];
            out[nt2][0] = tri[k][2], out[nt2][1] = mid[2], out[nt2++][2] = mid[1];
            out[nt2][0] = mid[0], out[nt2][1] = mid[1], out[nt2++][2] = mid[2];
        }
        memcpy(tri, out, (size_t)nt2 * sizeof tri[0]);
        nt = nt2;
    }
    {
        float cy = cosf(yaw), sy = sinf(yaw), (*pos)[3] = (float (*)[3])malloc((size_t)nv * sizeof *pos);
        float (*nrm)[3] = (float (*)[3])calloc((size_t)nv, sizeof *nrm);
        for (i = 0; i < nv; i++) {
            float d = 0.72f + 0.45f * vn3(vt[i][0] * 1.3f + 7, vt[i][1] * 1.3f, vt[i][2] * 1.3f, seed) +
                      0.12f * vn3(vt[i][0] * 4 + 3, vt[i][1] * 4, vt[i][2] * 4, seed + 1);
            float x, y, z, u[3];
            int k;
            if (cuts) {                         /* angular: less swelling, then the cuts, each point pulled in along
                                                 * its own direction onto the nearest plane (so no facet folds over) */
                d = 0.86f + 0.22f * vn3(vt[i][0] * 1.3f + 7, vt[i][1] * 1.3f, vt[i][2] * 1.3f, seed) +
                    0.04f * vn3(vt[i][0] * 6 + 3, vt[i][1] * 6, vt[i][2] * 6, seed + 1);
                for (k = 0; k < cuts; k++) {
                    float n[3], o, dn;
                    uint32_t h = seed * 31u + (uint32_t)k * 977u;
                    v3(n, hashf(h, 1) * 2 - 1, hashf(h, 2) * 1.6f - 0.45f, hashf(h, 3) * 2 - 1);
                    norm3(n);
                    o = 0.58f + 0.3f * hashf(h, 4);
                    dn = dot3(vt[i], n);
                    if (dn > 1e-3f && o / dn < d)
                        d = o / dn;
                }
                if (vt[i][1] < -1e-3f && -0.35f / vt[i][1] < d)     /* (a flat foot) */
                    d = -0.35f / vt[i][1];
                for (k = 0; k < 3; k++)
                    u[k] = vt[i][k] * d;
                x = u[0] * rad[0], y = u[1] * rad[1], z = u[2] * rad[2];
            } else {
                x = vt[i][0] * rad[0] * d, y = vt[i][1] * rad[1] * d, z = vt[i][2] * rad[2] * d;
                if (y > rad[1] * 0.55f)         /* a flatter top */
                    y = rad[1] * 0.55f + (y - rad[1] * 0.55f) * 0.5f;
            }
            pos[i][0] = c[0] + x * cy - z * sy, pos[i][1] = c[1] + y, pos[i][2] = c[2] + x * sy + z * cy;
        }
        for (i = 0; i < nt; i++) {              /* smooth normals from the faces */
            float e1[3], e2[3], fn[3];
            int j;
            for (j = 0; j < 3; j++)
                e1[j] = pos[tri[i][1]][j] - pos[tri[i][0]][j], e2[j] = pos[tri[i][2]][j] - pos[tri[i][0]][j];
            cross3(fn, e1, e2);             /* (outward: the icosahedron's triangles run anticlockwise from outside) */
            for (j = 0; j < 3; j++)
                nrm[tri[i][0]][j] += fn[j], nrm[tri[i][1]][j] += fn[j], nrm[tri[i][2]][j] += fn[j];
        }
        if (cuts) {                             /* flat: each triangle its own three vertices and normal */
            float tint = 1.05f + 0.22f * hashf(seed, 7);
            for (i = 0; i < nt; i++) {
                float e1[3], e2[3], fn[3];
                int j, q, order[3] = { 0, 1, 2 };
                for (j = 0; j < 3; j++)
                    e1[j] = pos[tri[i][1]][j] - pos[tri[i][0]][j], e2[j] = pos[tri[i][2]][j] - pos[tri[i][0]][j];
                cross3(fn, e1, e2);
                if (norm3(fn) < 1e-7f)
                    continue;
                for (q = 0; q < 3; q++) {
                    const float *pp = pos[tri[i][order[q]]];
                    float ao = clampf(0.62f + 0.5f * (pp[1] - (c[1] - rad[1] * 0.4f)) / rad[1], 0.6f, 1.0f), uu, vv;
                    int vi;
                    if (fabsf(fn[1]) > fabsf(fn[0]) && fabsf(fn[1]) > fabsf(fn[2]))     /* (uv by the facing) */
                        uu = pp[0] * 0.7f, vv = pp[2] * 0.7f;
                    else if (fabsf(fn[0]) > fabsf(fn[2]))
                        uu = pp[2] * 0.7f, vv = -pp[1] * 0.7f;
                    else
                        uu = pp[0] * 0.7f, vv = -pp[1] * 0.7f;
                    vi = fm_v(m, pp, fn, rgba_of(tint * 1.12f, tint * 1.12f, tint * 1.06f, ao), uu, vv);
                    fm_aux(m, vi, 0, wet, 0, moss);
                }
                fm_tri(m, m->nv - 3, m->nv - 2, m->nv - 1);
            }
        } else {
            for (i = 0; i < nv; i++) {
                float ao = clampf(0.6f + 0.5f * (pos[i][1] - (c[1] - rad[1] * 0.4f)) / (rad[1] * 1.0f), 0.6f, 1.0f);
                float tint = 0.9f + 0.2f * hashf(seed, 7);
                int vi;
                norm3(nrm[i]);
                vi = fm_v(m, pos[i], nrm[i], rgba_of(tint * 1.15f, tint * 1.13f, tint * 1.08f, ao),
                          (pos[i][0] + pos[i][2]) * 0.8f, -pos[i][1] * 0.8f + (pos[i][0] - pos[i][2]) * 0.25f);
                fm_aux(m, vi, 0, wet, 0, moss);
            }
            for (i = 0; i < nt; i++)
                fm_tri(m, base + tri[i][0], base + tri[i][1], base + tri[i][2]);
        }
        free(pos);
        free(nrm);
    }
}

/* ---- Logs ----------------------------------------------------------------------------------------------- */
void log_add(fmesh *m, const float *a, const float *b, float r, uint32_t seed)
{
    float c[3], d[3];
    int j;
    tube_opt o = { 8, 3, 1, 0, 0, 0, 0.85f, 0.55f, 0.75f, 0.5f, 0, 0 };
    for (j = 0; j < 3; j++)
        c[j] = (a[j] + b[j]) * 0.5f + (j == 1 ? 0.05f : 0), d[j] = b[j] - a[j];
    tube(m, a, c, b, r, r * 0.8f, &o, hashf(seed, 3));
    norm3(d);
    {                                           /* broken ends: a cone of splinters */
        int e;
        for (e = 0; e < 2; e++) {
            const float *p = e ? b : a;
            float s1[3], s2[3], tip[3], rr = e ? r * 0.8f : r, dir = e ? 1.0f : -1.0f, n[3];
            int k, ci, base = m->nv;
            perp(s1, d);
            cross3(s2, d, s1);
            for (j = 0; j < 3; j++)
                tip[j] = p[j] + d[j] * dir * rr * 0.6f;
            for (j = 0; j < 3; j++)
                n[j] = d[j] * dir;
            ci = fm_v(m, tip, n, rgba_of(0.9f, 0.75f, 0.6f, 0.8f), 0.76f, 0.1f);
            fm_aux(m, ci, 0, 0, 0, 0);
            for (k = 0; k <= 8; k++) {
                float an = (float)k / 8 * 2 * FG_PI, q[3], jag = 0.7f + 0.3f * hashf(seed + (uint32_t)e, (uint32_t)k % 8);
                int vi;
                for (j = 0; j < 3; j++)
                    q[j] = p[j] + (s1[j] * cosf(an) + s2[j] * sinf(an)) * rr + d[j] * dir * rr * 0.6f * (1 - jag);
                vi = fm_v(m, q, n, rgba_of(0.85f, 0.7f, 0.55f, 0.8f), 0.76f + 0.2f * (float)k / 8, 0.3f);
                fm_aux(m, vi, 0, 0, 0, 0);
            }
            for (k = 0; k < 8; k++)
                if (e)
                    fm_tri(m, ci, base + 1 + k, base + 2 + k);
                else
                    fm_tri(m, ci, base + 2 + k, base + 1 + k);
        }
    }
}

/* ---- Boxes (the chapel's courses, planks) ----------------------------------------------------------------- */
/* A box along axis ax (unit, horizontal) from s0 to s1, across (perpendicular, horizontal) from w0 to w1, height y0
 * to y1, at origin o; faces (bit 0 -s end, 1 +s end, 2 -w side, 3 +w side, 4 top, 5 bottom). uv: planar, metres
 * over usz (u) and vsz (v), with u offset uoff; colour col; aux wet/moss. */
static void box(fmesh *m, const float *o, const float *ax, float s0, float s1, float w0, float w1, float y0, float y1,
                int faces, float usz, float vsz, float uoff, uint32_t col, float moss, int along_v)
{
    float across[3] = { -ax[2], 0, ax[0] }, corner[8][3];
    int k, j;
    for (k = 0; k < 8; k++) {
        float s = k & 1 ? s1 : s0, w = k & 2 ? w1 : w0, y = k & 4 ? y1 : y0;
        for (j = 0; j < 3; j++)
            corner[k][j] = o[j] + ax[j] * s + across[j] * w + (j == 1 ? y : 0);
    }
    {
        /* per face: 4 corners anticlockwise from outside, the normal, and its (u, v) axes in metres */
        static const int f[6][4] = { { 0, 2, 6, 4 }, { 3, 1, 5, 7 }, { 1, 0, 4, 5 }, { 2, 3, 7, 6 }, { 4, 6, 7, 5 },
                                     { 0, 1, 3, 2 } };
        for (k = 0; k < 6; k++) {
            float n[3], e1[3], e2[3];
            int base = m->nv, q;
            if (!(faces >> k & 1))
                continue;
            for (j = 0; j < 3; j++)
                e1[j] = corner[f[k][1]][j] - corner[f[k][0]][j], e2[j] = corner[f[k][3]][j] - corner[f[k][0]][j];
            cross3(n, e1, e2);
            norm3(n);
            for (q = 0; q < 4; q++) {
                const float *p = corner[f[k][q]];
                float u, v, ls = dot3(p, ax), lw = dot3(p, across);
                int vi;
                if (k >= 4)                     /* tops and bottoms: along and across */
                    u = ls / usz, v = lw / vsz;
                else if (k >= 2)                /* the sides: along and up */
                    u = ls / usz, v = -p[1] / vsz;
                else                            /* the ends: across and up */
                    u = lw / usz, v = -p[1] / vsz;
                if (along_v) {
                    float tmp = u;
                    u = v, v = tmp;
                }
                vi = fm_v(m, p, n, col, u + uoff, v);
                fm_aux(m, vi, 0, 0, 0, n[1] > 0.5f ? moss : moss * 0.3f);
            }
            fm_quad(m, base, base + 1, base + 2, base + 3);
        }
    }
}

/* ---- The ruined chapel: rubble walls as columns (a heightfield along each wall, its openings cut out of it), the
 * gables showing the fallen roof's line, a pointed east window with the stumps of its tracery, a round-headed west
 * door, small windows; fallen blocks and roof timbers, gravestones; ivy and grass on the walls (the leafy mesh) --- */
typedef struct opening { float s0, s1, sill, spring; int pointed; } opening;

/* the top of an opening (above the floor) a distance dist from its middle; -1 outside it */
static float opening_top(const opening *o, float dist)
{
    float h = 0.5f * (o->s1 - o->s0);
    if (dist >= h)
        return -1;
    if (o->pointed)                             /* two-centred: each side an arc of radius the span, from the other
                                                 * springing point */
        return o->spring + sqrtf(fmaxf(0, 4 * h * h - (dist + h) * (dist + h)));
    return o->spring + sqrtf(fmaxf(0, h * h - dist * dist));
}

/* a quad p[4] (in order round it) wound to face n; uv per corner; ao by height over ybase; moss on it */
/* the same weathered: its top corners (2, 3) darkened by streak (rain running down from a wall's top or a sill), its
 * corners near the ground green and dark (damp, moss) */
static void quadw(fmesh *m, const float (*p)[3], const float *n, const float (*uv)[2], float ybase, float moss,
                  float streak)
{
    float e1[3], e2[3], c[3];
    int k, b = m->nv;
    for (k = 0; k < 3; k++)
        e1[k] = p[1][k] - p[0][k], e2[k] = p[3][k] - p[0][k];
    cross3(c, e1, e2);
    for (k = 0; k < 4; k++) {
        float ao = 0.62f + 0.38f * smoothstepf(ybase, ybase + 1.6f, p[k][1]), d = k >= 2 ? 1 - streak : 1.0f;
        float base = 1 - smoothstepf(ybase + 0.1f, ybase + 0.9f, p[k][1]);
        int vi = fm_v(m, p[k], n, rgba_of(d * (1 - 0.32f * base), d * (1 - 0.18f * base), d * (1 - 0.42f * base), ao),
                      uv[k][0], uv[k][1]);
        fm_aux(m, vi, 0, 0, 0, moss);
    }
    if (dot3(c, n) >= 0)
        fm_quad(m, b, b + 1, b + 2, b + 3);
    else
        fm_quad(m, b, b + 3, b + 2, b + 1);
}

static void quadn(fmesh *m, const float (*p)[3], const float *n, const float (*uv)[2], float ybase, float moss)
{
    quadw(m, p, n, uv, ybase, moss, 0);
}

/* intervals: up to 4 [lo, hi) pieces */
typedef struct ivl { float lo[4], hi[4]; int n; } ivl;

static void ivl_minus(const float lo, const float hi, const ivl *b, ivl *out)
{
    float a0 = lo;
    int k;
    out->n = 0;
    for (k = 0; k < b->n && a0 < hi; k++) {
        if (b->hi[k] <= a0 || b->lo[k] >= hi)
            continue;
        if (b->lo[k] > a0 && out->n < 4)
            out->lo[out->n] = a0, out->hi[out->n++] = b->lo[k];
        a0 = fmaxf(a0, b->hi[k]);
    }
    if (a0 < hi && out->n < 4)
        out->lo[out->n] = a0, out->hi[out->n++] = hi;
}

typedef float (*top_fn)(float s);
static float top_north(float s) { return 3.45f + 0.25f * sinf(s * 1.3f) - 2.3f * smoothstepf(5.8f, 7.0f, s) * (1 - smoothstepf(8.6f, 9.6f, s)); }
static float top_south(float s) { return 3.3f + 0.2f * sinf(s * 1.7f) - 1.1f * (1 - smoothstepf(0.0f, 3.5f, s)); }
static float top_east(float s)  { return 3.5f + 3.3f * (1 - fabsf(s - 3.5f) / 3.5f) - 0.6f * smoothstepf(5.1f, 5.5f, s) * (1 - smoothstepf(5.9f, 6.3f, s)) - 0.35f * (1 - smoothstepf(0.0f, 0.5f, fabsf(s - 3.5f))); }
static float top_west(float s)  { float roof = 3.5f + 3.3f * (1 - fabsf(s - 3.5f) / 3.5f); return fminf(roof, s < 3.0f ? roof : 2.4f + 0.35f * sinf(s * 2.1f) + 1.8f * (1 - smoothstepf(3.0f, 3.9f, s))); }

/* a wall from a to b (its middle line at the floor's height cy), thickness T, from y0 up to cy + top(s) less
 * the openings; grass on its top into leafy */
static void ruin_wall(fmesh *m, fmesh *leafy, const float *a, const float *b, float T, float cy, float y0, top_fn top,
                      const opening *op, int nop, uint32_t seed, float uoff)
{
    float ax[3] = { b[0] - a[0], 0, b[2] - a[2] }, len = norm3(ax), nn[3], bnd[160], hb[160];
    static ivl col[160], colr[160], coll[160];
    int nb = 0, i, k, j;
    rng r;
    r.s = seed;
    v3(nn, -ax[2], 0, ax[0]);
    for (i = 0; i <= (int)(len / 0.3f); i++)    /* the columns' edges: every 0.3 m, the openings' sides, finer in them */
        bnd[nb++] = len * i / (int)(len / 0.3f);
    for (k = 0; k < nop; k++)
        for (j = 0; j <= 12 && nb < 158; j++)
            bnd[nb++] = op[k].s0 + (op[k].s1 - op[k].s0) * j / 12.0f;
    for (i = 1; i < nb; i++)                    /* sort, drop near duplicates */
        for (j = i; j > 0 && bnd[j] < bnd[j - 1]; j--) {
            float t = bnd[j];
            bnd[j] = bnd[j - 1], bnd[j - 1] = t;
        }
    for (i = 1, j = 1; i < nb; i++)
        if (bnd[i] - bnd[j - 1] > 0.02f)
            bnd[j++] = bnd[i];
    nb = j;
#define P(o, s_, w_, y_) v3(o, a[0] + ax[0] * (s_) + nn[0] * (w_), (y_), a[2] + ax[2] * (s_) + nn[2] * (w_))
    for (i = 0; i < nb; i++) {                  /* the top at each column edge: the profile, broken a little */
        float jit = hashf(seed, (uint32_t)(bnd[i] * 37.0f + 0.5f));
        hb[i] = cy + top(bnd[i]) + (jit - 0.5f) * 0.22f - (jit > 0.88f ? 0.3f : 0);
    }
    for (i = 0; i + 1 < nb; i++) {              /* each column's solid pieces (up to its higher edge) */
        float sm = 0.5f * (bnd[i] + bnd[i + 1]), ht = fmaxf(hb[i], hb[i + 1]);
        ivl cut;
        cut.n = 0;
        for (k = 0; k < nop; k++) {
            float t = opening_top(&op[k], fabsf(sm - 0.5f * (op[k].s0 + op[k].s1)));
            if (t >= 0 && cut.n < 4)
                cut.lo[cut.n] = cy + op[k].sill, cut.hi[cut.n++] = cy + t;
        }
        ivl_minus(y0, fmaxf(ht, y0 + 0.3f), &cut, &col[i]);
    }
    for (i = 0; i + 1 < nb; i++) {
        float s0 = bnd[i], s1 = bnd[i + 1];
        for (k = 0; k < col[i].n; k++) {
            float ya = col[i].lo[k], yb = col[i].hi[k], q[4][3], uv[4][2], n[3], tn[3];
            int side, istop = k == col[i].n - 1 && yb >= fmaxf(hb[i], hb[i + 1]) - 1e-3f;
            float y0e = istop ? hb[i] : yb, y1e = istop ? hb[i + 1] : yb;       /* (the top piece slopes) */
            for (side = -1; side <= 1; side += 2) {     /* the faces: rain streaks down from their tops */
                float st = (0.12f + 0.35f * hashf(seed + (uint32_t)side, (uint32_t)(s0 * 41.0f + 3))) *
                           (k < col[i].n - 1 ? 1.4f : 1.0f);
                P(q[0], s0, side * T * 0.5f, ya), P(q[1], s1, side * T * 0.5f, ya);
                P(q[2], s1, side * T * 0.5f, y1e), P(q[3], s0, side * T * 0.5f, y0e);
                uv[0][0] = uv[3][0] = (uoff + s0) * 0.5f, uv[1][0] = uv[2][0] = (uoff + s1) * 0.5f;
                uv[0][1] = uv[1][1] = -ya * 0.5f, uv[2][1] = -y1e * 0.5f, uv[3][1] = -y0e * 0.5f;
                v3(n, nn[0] * side, 0, nn[2] * side);
                quadw(m, (const float (*)[3])q, n, (const float (*)[2])uv, y0, 0.3f, clampf(st, 0, 0.6f));
            }
            P(q[0], s0, -T * 0.5f, y0e), P(q[1], s1, -T * 0.5f, y1e), P(q[2], s1, T * 0.5f, y1e), P(q[3], s0, T * 0.5f, y0e);
            uv[0][0] = uv[3][0] = (uoff + s0) * 0.5f, uv[1][0] = uv[2][0] = (uoff + s1) * 0.5f;
            uv[0][1] = uv[1][1] = -T * 0.25f, uv[2][1] = uv[3][1] = T * 0.25f;
            v3(tn, -ax[0] * (y1e - y0e), s1 - s0, -ax[2] * (y1e - y0e));
            norm3(tn);
            quadn(m, (const float (*)[3])q, tn, (const float (*)[2])uv, y0, 0.95f);
            yb = 0.5f * (y0e + y1e);
            if (ya > y0 + 0.01f) {              /* an opening's head: its underside */
                float dn[3] = { 0, -1, 0 };
                P(q[0], s0, -T * 0.5f, ya), P(q[1], s1, -T * 0.5f, ya), P(q[2], s1, T * 0.5f, ya), P(q[3], s0, T * 0.5f, ya);
                quadn(m, (const float (*)[3])q, dn, (const float (*)[2])uv, y0, 0.2f);
            }
            if (k == col[i].n - 1 && yb - cy > 0.6f && rng_f(&r) < 0.45f) {      /* grass on the top */
                float gp[3], gs[3], d[3] = { 0, 1, 0 }, gn[3] = { 0, 1, 0 }, h = rng_range(&r, 0.12f, 0.3f), rot_ = rng_range(&r, -0.4f, 0.4f);
                P(gp, 0.5f * (s0 + s1), rng_range(&r, -T * 0.3f, T * 0.3f), yb - 0.03f);
                v3(gs, ax[0] * cosf(rot_) - nn[0] * sinf(rot_), 0, ax[2] * cosf(rot_) - nn[2] * sinf(rot_));
                card(leafy, gp, d, gs, h, rng_range(&r, 0.35f, 0.6f), gn, fa_cells[rng_f(&r) < 0.3f ? GF_FA_SWARD1 : GF_FA_SWARD0],
                     ALONG_V, rgba_of(0.95f, 0.95f, 0.9f, 1), 0, 0, 0.8f, 1.0f, 0);
            }
        }
    }
    for (i = 0; i + 1 < nb; i++) {              /* the top pieces cut to the shared edges' heights for the sides */
        if (col[i].n)
            colr[i] = col[i], coll[i] = col[i], colr[i].hi[col[i].n - 1] = fminf(colr[i].hi[col[i].n - 1], hb[i + 1]),
            coll[i].hi[col[i].n - 1] = fminf(coll[i].hi[col[i].n - 1], hb[i]);
        else
            colr[i] = col[i], coll[i] = col[i];
    }
    for (i = 0; i + 2 <= nb; i++) {             /* the sides: where a column stands above its neighbour */
        int last = i + 2 == nb;
        for (k = 0; k < 2; k++) {               /* k 0: this column's +s face over the next; 1: the next's -s face */
            const ivl *me = k ? &coll[i + 1] : &colr[i], *other = k ? &colr[i] : &coll[i + 1];
            ivl none, *oth = (ivl *)other;
            float sx = bnd[i + 1], n[3];
            int q_;
            if (last && k == 1)
                continue;
            none.n = 0;
            if (last)
                oth = &none, sx = bnd[nb - 1];
            v3(n, ax[0] * (k ? -1.0f : 1.0f), 0, ax[2] * (k ? -1.0f : 1.0f));
            for (q_ = 0; q_ < me->n; q_++) {
                ivl ex;
                int e;
                ivl_minus(me->lo[q_], me->hi[q_], oth, &ex);
                for (e = 0; e < ex.n; e++) {
                    float q[4][3], uv[4][2];
                    P(q[0], sx, -T * 0.5f, ex.lo[e]), P(q[1], sx, T * 0.5f, ex.lo[e]);
                    P(q[2], sx, T * 0.5f, ex.hi[e]), P(q[3], sx, -T * 0.5f, ex.hi[e]);
                    uv[0][0] = uv[3][0] = -T * 0.25f + uoff, uv[1][0] = uv[2][0] = T * 0.25f + uoff;
                    uv[0][1] = uv[1][1] = -ex.lo[e] * 0.5f, uv[2][1] = uv[3][1] = -ex.hi[e] * 0.5f;
                    quadn(m, (const float (*)[3])q, n, (const float (*)[2])uv, y0, 0.3f);
                }
            }
        }
    }
    {                                           /* the wall's first end */
        float q[4][3], uv[4][2], n[3] = { -ax[0], 0, -ax[2] };
        for (k = 0; k < coll[0].n; k++) {
            P(q[0], 0, -T * 0.5f, coll[0].lo[k]), P(q[1], 0, T * 0.5f, coll[0].lo[k]);
            P(q[2], 0, T * 0.5f, coll[0].hi[k]), P(q[3], 0, -T * 0.5f, coll[0].hi[k]);
            uv[0][0] = uv[3][0] = 0, uv[1][0] = uv[2][0] = T * 0.5f;
            uv[0][1] = uv[1][1] = -coll[0].lo[k] * 0.5f, uv[2][1] = uv[3][1] = -coll[0].hi[k] * 0.5f;
            quadn(m, (const float (*)[3])q, n, (const float (*)[2])uv, y0, 0.3f);
        }
    }
#undef P
}

/* a stone bar between p0 and p1, its section w across (along e1) by d through (along e2) */
static void bar(fmesh *m, const float *p0, const float *p1, const float *e2, float w, float d, float ybase)
{
    float ax[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, e1[3], len = norm3(ax);
    int f, k;
    cross3(e1, ax, e2);
    norm3(e1);
    for (f = 0; f < 4; f++) {                   /* four long faces */
        float a1 = f == 0 ? 1.0f : f == 2 ? -1.0f : 0, a2 = f == 1 ? 1.0f : f == 3 ? -1.0f : 0, n[3], q[4][3], uv[4][2];
        float o0[3], o1[3];
        for (k = 0; k < 3; k++) {
            n[k] = e1[k] * a1 + e2[k] * a2;
            o0[k] = e1[k] * (a1 * w * 0.5f + a2 * 0) + e2[k] * (a2 * d * 0.5f);
        }
        for (k = 0; k < 3; k++) {               /* the face's two edges: offsets from the bar's axis */
            float s1 = f == 0 || f == 2 ? a1 * w * 0.5f : 0, s2 = f == 1 || f == 3 ? a2 * d * 0.5f : 0;
            float t1 = f == 0 || f == 2 ? d * 0.5f : w * 0.5f;
            const float *tv = f == 0 || f == 2 ? e2 : e1;
            o0[k] = e1[k] * s1 + e2[k] * s2 - tv[k] * t1;
            o1[k] = e1[k] * s1 + e2[k] * s2 + tv[k] * t1;
        }
        for (k = 0; k < 3; k++) {
            q[0][k] = p0[k] + o0[k], q[1][k] = p0[k] + o1[k], q[2][k] = p1[k] + o1[k], q[3][k] = p1[k] + o0[k];
        }
        uv[0][0] = uv[3][0] = 0.3f * f, uv[1][0] = uv[2][0] = 0.3f * f + 0.07f;
        uv[0][1] = uv[1][1] = 0, uv[2][1] = uv[3][1] = len * 0.5f;
        quadn(m, (const float (*)[3])q, n, (const float (*)[2])uv, ybase, 0.4f);
    }
}

/* a gravestone: a slab w wide, h tall, t thick, its top rounded, at foot (its base sunk), facing yaw, leaning */
static void gravestone(fmesh *m, const float *foot, float yaw, float w, float h, float t, float lean)
{
    float prof[16][2], fwd[3] = { cosf(yaw), 0, sinf(yaw) }, side[3] = { -sinf(yaw), 0, cosf(yaw) }, upv[3];
    int n = 0, k, f;
    v3(upv, fwd[0] * sinf(lean), cosf(lean), fwd[2] * sinf(lean));
    prof[n][0] = -w * 0.5f, prof[n++][1] = -0.2f;
    prof[n][0] = w * 0.5f, prof[n++][1] = -0.2f;
    for (k = 0; k <= 8; k++) {                  /* the right side up, round the top */
        float a = FG_PI * k / 8;
        prof[n][0] = cosf(a) * w * 0.5f, prof[n++][1] = h - w * 0.5f + sinf(a) * w * 0.5f;
    }
    for (f = -1; f <= 1; f += 2) {              /* front and back: fans */
        float n3[3] = { fwd[0] * f, 0, fwd[2] * f };
        int b = m->nv;
        for (k = 0; k < n; k++) {
            float p[3];
            int vi, j;
            for (j = 0; j < 3; j++)
                p[j] = foot[j] + side[j] * prof[k][0] + upv[j] * prof[k][1] + fwd[j] * t * 0.5f * f;
            vi = fm_v(m, p, n3, rgba_of(0.92f, 0.92f, 0.88f, 0.75f + 0.25f * prof[k][1] / h), prof[k][0] * 0.5f + 0.3f,
                      -prof[k][1] * 0.5f);
            fm_aux(m, vi, 0, 0, 0, 0.6f);
        }
        for (k = 1; k + 1 < n; k++)
            if (f > 0)
                fm_tri(m, b, b + k, b + k + 1);
            else
                fm_tri(m, b, b + k + 1, b + k);
    }
    for (k = 0; k < n; k++) {                   /* the edge round it */
        const float *pa = prof[k], *pb = prof[(k + 1) % n];
        float q[4][3], uv[4][2], e[3], nn[3];
        int j;
        for (j = 0; j < 3; j++) {
            q[0][j] = foot[j] + side[j] * pa[0] + upv[j] * pa[1] - fwd[j] * t * 0.5f;
            q[1][j] = foot[j] + side[j] * pb[0] + upv[j] * pb[1] - fwd[j] * t * 0.5f;
            q[2][j] = foot[j] + side[j] * pb[0] + upv[j] * pb[1] + fwd[j] * t * 0.5f;
            q[3][j] = foot[j] + side[j] * pa[0] + upv[j] * pa[1] + fwd[j] * t * 0.5f;
            e[j] = side[j] * (pb[1] - pa[1]) - upv[j] * (pb[0] - pa[0]);
        }
        v3(nn, e[0], e[1], e[2]);
        if (norm3(nn) < 1e-6f)
            continue;
        uv[0][0] = uv[1][0] = 0, uv[2][0] = uv[3][0] = t;
        uv[0][1] = uv[3][1] = -pa[1] * 0.5f, uv[1][1] = uv[2][1] = -pb[1] * 0.5f;
        quadn(m, (const float (*)[3])q, nn, (const float (*)[2])uv, foot[1], 0.5f);
    }
}

/* ivy climbing a wall's face from the ground: a card from the foot (the cell's bottom at the ground) up to h, a second
 * above it for a tall one, each turned a little about the wall's normal (ragged), standing just off the face */
static void ivy_climb(fmesh *leafy, const float *foot, const float *n, const float *ax, float h, float w, rng *r)
{
    const float *cell = fa_cells[GF_FA_IVY];
    float y = 0, hh = h > 2.4f ? h * 0.6f : h;
    int k, q, j;
    for (k = 0; k < (h > 2.4f ? 2 : 1); k++) {
        float a = rng_range(r, -0.18f, 0.18f), u[3], v[3], cc[3], off = 0.04f + 0.02f * k, nrm[3], ww = w * (k ? 0.75f : 1.0f);
        int b = leafy->nv;
        for (j = 0; j < 3; j++) {
            u[j] = ax[j] * cosf(a) + UP[j] * sinf(a);
            v[j] = -ax[j] * sinf(a) + UP[j] * cosf(a);
            cc[j] = foot[j] + n[j] * off + UP[j] * y + ax[j] * rng_range(r, -0.15f, 0.15f);
            nrm[j] = n[j] + UP[j] * 0.3f;
        }
        norm3(nrm);
        for (q = 0; q < 4; q++) {
            float su = q == 1 || q == 2 ? 1.0f : -1.0f, top = q >= 2 ? 1.0f : 0.0f, p[3];
            int vi;
            for (j = 0; j < 3; j++)
                p[j] = cc[j] + u[j] * ww * 0.5f * su + v[j] * (top * hh - 0.08f);
            vi = fm_v(leafy, p, nrm, leaf_tint(r, 0.78f, 0.82f, 0.86f) | 0xFFu, su < 0 ? cell[0] : cell[2],
                      top > 0 ? cell[1] : cell[3]);
            fm_aux(leafy, vi, 0, 0, 0, 0);
        }
        fm_quad(leafy, b, b + 1, b + 2, b + 3);
        y += hh * 0.75f;
        hh = h - y + 0.2f;
    }
}

/* grass and nettles along a wall's foot from a to b (on the ground), out on the side n */
static void wall_weeds(fmesh *leafy, const float *a, const float *b, const float *n, float (*ground)(float, float), rng *r)
{
    float ax[3] = { b[0] - a[0], 0, b[2] - a[2] }, len = norm3(ax), s;
    for (s = 0.2f; s < len - 0.2f; s += rng_range(r, 0.45f, 0.9f)) {
        float p[3], d[3] = { 0, 1, 0 }, gn[3] = { n[0] * 0.3f, 1, n[2] * 0.3f }, h, rot_ = rng_range(r, -0.3f, 0.3f), sd[3];
        int nettle = rng_f(r) < 0.3f, j;
        for (j = 0; j < 3; j++)
            p[j] = a[j] + ax[j] * s + n[j] * rng_range(r, 0.12f, 0.35f);
        p[1] = ground(p[0], p[2]) - 0.04f;
        norm3(gn);
        v3(sd, ax[0] * cosf(rot_) + n[0] * sinf(rot_), 0, ax[2] * cosf(rot_) + n[2] * sinf(rot_));
        h = nettle ? rng_range(r, 0.5f, 0.85f) : rng_range(r, 0.25f, 0.45f);
        card(leafy, p, d, sd, h, nettle ? h * 0.8f : rng_range(r, 0.6f, 1.0f), gn,
             fa_cells[nettle ? GF_FA_GRASS1 : (rng_f(r) < 0.3f ? GF_FA_SWARD1 : GF_FA_SWARD0)], ALONG_V,
             rgba_of(0.95f, 0.95f, 0.9f, 1), 0, 0, 0.6f, 1.0f, 0);
        if (nettle) {                           /* (crossed) */
            v3(sd, -sd[2], 0, sd[0]);
            card(leafy, p, d, sd, h, h * 0.8f, gn, fa_cells[GF_FA_GRASS1], ALONG_V, rgba_of(0.95f, 0.95f, 0.9f, 1), 0, 0,
                 0.6f, 1.0f, 0);
        }
    }
}

void chapel_add(fmesh *m, fmesh *wood, fmesh *leafy, float cx, float cy, float cz, float yaw,
                float (*ground)(float, float))
{
    const float L = 13.0f, W = 7.0f, T = 0.75f, y0 = cy - 0.35f;
    float ca = cosf(yaw), sa = sinf(yaw);
    int k;
    rng r = { 6101 };
#define LOC(o, x_, y_, z_) v3(o, cx + (x_) * ca - (z_) * sa, (y_), cz + (x_) * sa + (z_) * ca)
    {
        float a[3], b[3];
        opening nwin = { 3.0f, 3.7f, 1.6f, 2.35f, 0 };
        opening swin[2] = { { 3.6f, 4.4f, 1.5f, 2.55f, 1 }, { 9.0f, 9.8f, 1.5f, 2.55f, 1 } };
        opening ewin = { 2.6f, 4.4f, 1.4f, 3.2f, 1 };
        opening door = { 2.85f, 4.15f, -0.6f, 1.85f, 0 };
        LOC(a, -L * 0.5f, 0, -(W - T) * 0.5f), LOC(b, L * 0.5f, 0, -(W - T) * 0.5f);
        ruin_wall(m, leafy, a, b, T, cy, y0, top_north, &nwin, 1, 6201, 0.0f);
        LOC(a, -L * 0.5f, 0, (W - T) * 0.5f), LOC(b, L * 0.5f, 0, (W - T) * 0.5f);
        ruin_wall(m, leafy, a, b, T, cy, y0, top_south, swin, 2, 6202, 0.7f);
        LOC(a, (L - T) * 0.5f, 0, -W * 0.5f), LOC(b, (L - T) * 0.5f, 0, W * 0.5f);
        ruin_wall(m, leafy, a, b, T, cy, y0, top_east, &ewin, 1, 6203, 1.3f);
        LOC(a, -(L - T) * 0.5f, 0, -W * 0.5f), LOC(b, -(L - T) * 0.5f, 0, W * 0.5f);
        ruin_wall(m, leafy, a, b, T, cy, y0, top_west, &door, 1, 6204, 2.1f);
    }
    {                                           /* the east window's tracery: a mullion, a Y, one arm broken */
        float xe = (L - T) * 0.5f, p0[3], p1[3], e2[3] = { ca, 0, sa }, arm[4][2] = { { 0, 3.75f }, { 0.25f, 4.05f },
                                                                                       { 0.45f, 4.35f }, { 0.55f, 4.55f } };
        int sd, j;
        LOC(p0, xe, cy + 1.4f, 0), LOC(p1, xe, cy + 3.75f, 0);
        bar(m, p0, p1, e2, 0.14f, 0.24f, y0);
        for (sd = -1; sd <= 1; sd += 2)
            for (j = 0; j < (sd < 0 ? 3 : 1); j++) {
                LOC(p0, xe, cy + arm[j][1], sd * arm[j][0]), LOC(p1, xe, cy + arm[j + 1][1], sd * arm[j + 1][0]);
                bar(m, p0, p1, e2, 0.11f, 0.22f, y0);
            }
    }
    {                                           /* fallen blocks round the broken north wall, and inside */
        for (k = 0; k < 24; k++) {
            float s = rng_range(&r, -5.5f, 5.5f), w = rng_range(&r, -5.2f, 2.0f), yaw2 = rng_f(&r) * FG_PI;
            float bl = rng_range(&r, 0.3f, 0.6f), bw = rng_range(&r, 0.22f, 0.36f), bh = rng_range(&r, 0.16f, 0.28f);
            float o[3], ax[3] = { cosf(yaw2), 0, sinf(yaw2) };
            if (rng_f(&r) < 0.55f)
                s = rng_range(&r, 0.5f, 3.6f), w = rng_range(&r, -5.0f, -3.9f);      /* (under the north wall's gap) */
            LOC(o, s, 0, w);
            o[1] = ground(o[0], o[2]) - 0.1f;
            box(m, o, ax, -bl / 2, bl / 2, -bw / 2, bw / 2, 0, bh, 0x1F, 2.0f, 2.0f, rng_f(&r), rgba_of(1, 1, 1, 0.75f),
                0.9f, 0);
        }
    }
    {                                           /* the roof's timbers, fallen in: leaning from the north wall's top */
        static const float tb[3][6] = { { -3.5f, 3.3f, -2.9f, -1.2f, 0.15f, 1.6f }, { -0.5f, 3.4f, -2.9f, 1.4f, 0.12f, 1.2f },
                                        { 3.8f, 0.2f, 2.4f, 5.6f, 0.2f, -0.6f } };
        tube_opt o = { 5, 1, 3, 0, 0, 0, 0.2f, 0.7f, 0.9f, 0.5f, 0, 0 };
        for (k = 0; k < 3; k++) {
            float a[3], b[3], c[3];
            int j;
            LOC(a, tb[k][0], cy + tb[k][1], tb[k][2]), LOC(b, tb[k][3], cy + tb[k][4], tb[k][5]);
            for (j = 0; j < 3; j++)
                c[j] = 0.5f * (a[j] + b[j]);
            tube(wood, a, c, b, 0.11f, 0.1f, &o, 0.2f * k);
        }
    }
    {                                           /* gravestones in the grass south of it */
        static const float gs[3][5] = { { -2.5f, 5.8f, 0.55f, 0.85f, 0.10f }, { 0.4f, 6.4f, 0.5f, 0.7f, -0.14f },
                                        { 3.6f, 5.6f, 0.6f, 0.95f, 0.05f } };
        for (k = 0; k < 3; k++) {
            float f[3];
            LOC(f, gs[k][0], 0, gs[k][1]);
            f[1] = ground(f[0], f[2]);
            gravestone(m, f, yaw + FG_PI * 0.5f + gs[k][4] * 0.5f, gs[k][2], gs[k][3], 0.12f, gs[k][4]);
        }
    }
    {                                           /* ivy climbing from the ground: the north wall, the gables */
        float n[3], ax[3], f[3];
        for (k = 0; k < 6; k++) {
            float sx = -5.6f + k * 2.1f + rng_range(&r, -0.5f, 0.5f);
            if (sx > -0.4f && sx < 3.2f)        /* (the gap in it) */
                continue;
            v3(n, sa, 0, -ca), v3(ax, ca, 0, sa);
            LOC(f, sx, 0, -W * 0.5f);
            f[1] = ground(f[0], f[2]);
            ivy_climb(leafy, f, n, ax, rng_range(&r, 1.6f, 3.4f), rng_range(&r, 1.5f, 2.2f), &r);
        }
        for (k = 0; k < 2; k++) {               /* the east gable's corners */
            v3(n, ca, 0, sa), v3(ax, -sa, 0, ca);
            LOC(f, L * 0.5f, 0, (k ? 1.0f : -1.0f) * rng_range(&r, 2.4f, 3.0f));
            f[1] = ground(f[0], f[2]);
            ivy_climb(leafy, f, n, ax, rng_range(&r, 1.8f, 3.4f), rng_range(&r, 1.0f, 1.4f), &r);
        }
        for (k = 0; k < 3; k++) {               /* the west gable */
            v3(n, -ca, 0, -sa), v3(ax, -sa, 0, ca);
            LOC(f, -L * 0.5f, 0, -2.8f + k * 2.6f + rng_range(&r, -0.4f, 0.4f));
            if (fabsf(-2.8f + k * 2.6f) < 0.8f)
                continue;
            f[1] = ground(f[0], f[2]);
            ivy_climb(leafy, f, n, ax, rng_range(&r, 1.6f, 3.6f), rng_range(&r, 1.1f, 1.6f), &r);
        }
    }
    {                                           /* grass and nettles along the walls' feet, both sides */
        static const float wl[4][4] = { { -1, -1, 1, -1 }, { -1, 1, 1, 1 }, { 1, -1, 1, 1 }, { -1, -1, -1, 1 } };
        int side;
        for (k = 0; k < 4; k++)
            for (side = -1; side <= 1; side += 2) {
                float a[3], b[3], n[3], dx, dz, l;
                LOC(a, wl[k][0] * (L - T) * 0.5f, 0, wl[k][1] * (W - T) * 0.5f);
                LOC(b, wl[k][2] * (L - T) * 0.5f, 0, wl[k][3] * (W - T) * 0.5f);
                dx = b[0] - a[0], dz = b[2] - a[2], l = sqrtf(dx * dx + dz * dz);
                v3(n, -dz / l * side, 0, dx / l * side);
                {
                    float o = T * 0.5f, a2[3], b2[3];
                    int j;
                    for (j = 0; j < 3; j++)
                        a2[j] = a[j] + n[j] * o, b2[j] = b[j] + n[j] * o;
                    wall_weeds(leafy, a2, b2, n, ground, &r);
                }
            }
    }
#undef LOC
}

/* ---- The footbridge: two log beams, a plank deck, posts and rails ------------------------------------------ */
void bridge_add(fmesh *m, const float *a, const float *b, float width)
{
    float ax[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, len, h[3], across[3];
    int k, j, n;
    tube_opt beam = { 7, 3, 0, 0, 0, 0, 0.3f, 0.6f, 0.6f, 0.5f, 0, 0 };
    len = norm3(ax);
    v3(h, ax[0], 0, ax[2]);
    norm3(h);
    v3(across, -h[2], 0, h[0]);
    for (k = -1; k <= 1; k += 2) {              /* the beams, under the deck's edges */
        float p0[3], p1[3], c[3];
        for (j = 0; j < 3; j++) {
            p0[j] = a[j] - ax[j] * 0.8f + across[j] * k * width * 0.38f - (j == 1 ? 0.2f : 0);
            p1[j] = b[j] + ax[j] * 0.8f + across[j] * k * width * 0.38f - (j == 1 ? 0.2f : 0);
            c[j] = (p0[j] + p1[j]) * 0.5f - (j == 1 ? 0.06f : 0);
        }
        tube(m, p0, c, p1, 0.17f, 0.15f, &beam, 0);
    }
    n = (int)(len / 0.27f);
    for (k = 0; k <= n; k++) {                  /* planks across */
        float o[3], s = (float)k / n * len, wob = 0.03f * hashf((uint32_t)k, 9);
        for (j = 0; j < 3; j++)
            o[j] = a[j] + ax[j] * s;
        box(m, o, across, -width * 0.5f - wob, width * 0.5f + wob, -0.12f, 0.12f, -0.02f, 0.05f, 0x3F & ~32, 1.6f, 0.25f,
            0.75f + 0.0625f * (float)(k % 3) + 0.03f, rgba_of(1, 1, 1, 0.9f), 0.25f, 1);
    }
    for (k = -1; k <= 1; k += 2) {              /* posts and a rail each side */
        float r0[3], r1[3], rc[3];
        int p;
        for (p = 0; p < 4; p++) {
            float o[3], s = (float)p / 3 * len;
            for (j = 0; j < 3; j++)
                o[j] = a[j] + ax[j] * s + across[j] * k * (width * 0.5f + 0.06f);
            box(m, o, h, -0.06f, 0.06f, -0.06f, 0.06f, -0.25f, 1.0f, 0x1F, 0.25f, 1.6f, 0.82f, rgba_of(1, 1, 1, 0.9f),
                0.2f, 1);
        }
        for (j = 0; j < 3; j++) {
            r0[j] = a[j] + across[j] * k * (width * 0.5f + 0.06f) + (j == 1 ? 0.98f : 0);
            r1[j] = b[j] + across[j] * k * (width * 0.5f + 0.06f) + (j == 1 ? 0.98f : 0);
            rc[j] = (r0[j] + r1[j]) * 0.5f - (j == 1 ? 0.03f : 0);
        }
        {
            tube_opt rail = { 5, 2, 1, 0, 0, 0, 0, 0.9f, 1.0f, 0.5f, 0, 0 };
            tube(m, r0, rc, r1, 0.05f, 0.05f, &rail, 0);
        }
    }
}

/* ---- The dry-stone wall: a battered section with coping stones along the top --------------------------------- */
void wall_add(fmesh *m, const float (*pts)[3], int n, float h, float (*ground)(float, float))
{
    int i, k;
    rng r = { 7001 };
    for (i = 0; i + 1 < n; i++) {
        float ax[3] = { pts[i + 1][0] - pts[i][0], 0, pts[i + 1][2] - pts[i][2] }, len = norm3(ax), s;
        float across[3] = { -ax[2], 0, ax[0] };
        int segs = (int)ceilf(len / 1.0f);
        for (k = 0; k < segs; k++) {
            float s0 = len * k / segs, s1 = len * (k + 1) / segs, q[4][3], y0, y1;
            int base = m->nv, side;
            v3(q[0], pts[i][0] + ax[0] * s0, 0, pts[i][2] + ax[2] * s0);
            v3(q[1], pts[i][0] + ax[0] * s1, 0, pts[i][2] + ax[2] * s1);
            y0 = ground(q[0][0], q[0][2]) - 0.25f, y1 = ground(q[1][0], q[1][2]) - 0.25f;
            for (side = -1; side <= 1; side += 2) {     /* the two battered faces */
                float bot = 0.42f, topw = 0.26f, nn[3], e1[3], e2[3], c[4][3];
                int vi, j;
                for (j = 0; j < 3; j++) {
                    c[0][j] = q[side < 0 ? 0 : 1][j] + across[j] * side * bot;
                    c[1][j] = q[side < 0 ? 1 : 0][j] + across[j] * side * bot;
                    c[2][j] = q[side < 0 ? 1 : 0][j] + across[j] * side * topw;
                    c[3][j] = q[side < 0 ? 0 : 1][j] + across[j] * side * topw;
                }
                c[0][1] = side < 0 ? y0 : y1, c[1][1] = side < 0 ? y1 : y0;
                c[2][1] = (side < 0 ? y1 : y0) + h + 0.25f, c[3][1] = (side < 0 ? y0 : y1) + h + 0.25f;
                for (j = 0; j < 3; j++)
                    e1[j] = c[1][j] - c[0][j], e2[j] = c[3][j] - c[0][j];
                cross3(nn, e1, e2);
                norm3(nn);
                base = m->nv;
                for (j = 0; j < 4; j++) {
                    float u = (dot3(c[j], ax) + 1000) / 1.5f, v = -c[j][1] / 1.5f, ao = j < 2 ? 0.55f : 1.0f;
                    vi = fm_v(m, c[j], nn, rgba_of(1, 1, 1, ao), u, v);
                    fm_aux(m, vi, 0, 0, 0, 0.35f);
                }
                fm_quad(m, base, base + 1, base + 2, base + 3);
            }
            /* the top, and coping stones set on edge along it */
            for (s = s0; s < s1 - 0.05f; s += 0.0f) {
                float w = rng_range(&r, 0.2f, 0.38f), o[3], yy = lerpf(y0, y1, (s - s0) / (s1 - s0)) + h + 0.25f;
                float tilt = rng_range(&r, -0.05f, 0.05f), hh = rng_range(&r, 0.2f, 0.32f);
                if (s + w > s1)
                    w = s1 - s;
                v3(o, pts[i][0] + ax[0] * s, yy, pts[i][2] + ax[2] * s);
                box(m, o, ax, 0.01f, w - 0.01f, -0.24f, 0.24f, -0.02f + tilt, hh, 0x3F & ~32, 1.5f, 1.5f, rng_f(&r),
                    rgba_of(1, 1, 1, 1), 0.75f, 0);
                s += w;
            }
        }
    }
}

void stile_add(fmesh *m, const float *at, float yaw, float h)
{
    float ax[3] = { cosf(yaw), 0, sinf(yaw) }, across[3] = { -ax[2], 0, ax[0] };
    int side, k, j;
    for (side = -1; side <= 1; side += 2) {     /* a step ladder each side of the wall */
        for (k = 0; k < 2; k++) {               /* the two stringers, leaning */
            float b[3], t[3], c[3];
            tube_opt o = { 4, 1, 3, 0, 0, 0, 0, 0.8f, 1.0f, 0.5f, 0, 0 };
            for (j = 0; j < 3; j++) {
                b[j] = at[j] + across[j] * side * 1.25f + ax[j] * (k ? 0.35f : -0.35f) + (j == 1 ? -0.2f : 0);
                t[j] = at[j] + across[j] * side * 0.32f + ax[j] * (k ? 0.35f : -0.35f) + (j == 1 ? h + 0.35f : 0);
                c[j] = (b[j] + t[j]) * 0.5f;
            }
            tube(m, b, c, t, 0.045f, 0.04f, &o, 0);
        }
        for (k = 1; k <= 3; k++) {              /* the treads */
            float u = (float)k / 4, o[3];
            for (j = 0; j < 3; j++)
                o[j] = at[j] + across[j] * side * (1.25f - 0.93f * u) + (j == 1 ? -0.2f + (h + 0.55f) * u : 0);
            box(m, o, ax, -0.4f, 0.4f, -0.1f, 0.1f, -0.03f, 0.03f, 0x3F & ~32, 1.6f, 0.25f, 0.81f, rgba_of(1, 1, 1, 0.9f),
                0.2f, 1);
        }
    }
    {                                           /* the plank across the top */
        float o[3];
        for (j = 0; j < 3; j++)
            o[j] = at[j] + (j == 1 ? h + 0.32f : 0);
        box(m, o, across, -0.5f, 0.5f, -0.16f, 0.16f, 0, 0.05f, 0x3F & ~32, 1.6f, 0.25f, 0.87f, rgba_of(1, 1, 1, 1), 0.2f, 1);
        for (side = -1; side <= 1; side += 2) { /* and a post to hold */
            float p[3];
            for (j = 0; j < 3; j++)
                p[j] = at[j] + ax[j] * 0.48f + across[j] * side * 0.42f;
            box(m, p, ax, -0.05f, 0.05f, -0.05f, 0.05f, -0.2f, h + 1.25f, 0x1F, 0.25f, 1.6f, 0.83f, rgba_of(1, 1, 1, 0.9f), 0.2f, 1);
        }
    }
}

void models_build(void)
{
    int lod;
    for (lod = 0; lod < 2; lod++)               /* (the far trees are cards: forestgen.c's) */
        spruce(lod);
    for (lod = 0; lod < 2; lod++)
        broad(GF_MOD_BEECH, lod);
    for (lod = 0; lod < 2; lod++)
        broad(GF_MOD_BIRCH, lod);
    fern(GF_MOD_FERN, 13, 0.9f, 1.25f, 0.45f, 0.7f, 1.0f, 4001);
    patch(GF_MOD_GRASS, 0, 8001);
    patch(GF_MOD_MEADOW, 1, 8002);
    fern(GF_MOD_FERN2, 9, 1.05f, 1.35f, 0.55f, 0.75f, 0.82f, 4002);
}
