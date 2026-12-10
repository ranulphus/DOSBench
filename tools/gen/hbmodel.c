/* hbmodel.c - GHARB's models (hb.h, gharb.h): the boats with lofted hulls (the ferry, the tug, three fishing
 * boats, a sloop), the container ship and its cargo, the cranes' trolley and the yard's straddle carrier, two
 * buoys. Each in its own frame (x forward, y up from the keel or the ground, z to the right), its colours unlit and
 * its alpha the paint's gloss; the test places and lights them with GL's lights each frame. */
#include "hb.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define G_HULL 72                       /* the gloss of a painted hull: some 28% of the reflection */
#define G_HOUSE 40
#define G_STEEL 26
#define G_NONE 0

static float uvp[PR_COUNT][4];
static float draft[HB_MODELS];

static gbatch *model(int id) { return gb_get(MODEL0 + id, HB_M_PROPS, HB_LOD_ALL); }

static void gloss_from(gbatch *b, int first, uint8_t g)
{
    int i;
    for (i = first; i < b->nv; i++)
        b->v[i].alpha = g;
}

/* A box in the model's frame, its faces as g_box's, glossed. */
static void mbox(gbatch *b, float x0, float y0, float z0, float x1, float y1, float z1, int faces, uint32_t rgb,
                 int what, uint8_t gloss)
{
    float lo[3], hi[3];
    int f = b->nv;
    v3(lo, x0, y0, z0);
    v3(hi, x1, y1, z1);
    g_box(b, lo, hi, faces, rgb, uvp[what]);
    gloss_from(b, f, gloss);
}

/* A deckhouse from x0 to x1, y0 to y1, z within +-hw: its sides a row of windows every ~12 m (or white), its ends
 * white or windows (front: +x), its roof white. */
static void deckhouse(gbatch *b, float x0, float x1, float y0, float y1, float hw, uint32_t rgb, int win_sides,
                      int win_front, uint8_t gloss)
{
    int f = b->nv, side, n = (int)ceilf((x1 - x0) / 12.0f), i;
    float p[4][3], uv[4][2];
    const float *w = uvp[win_sides ? PR_WINDOWS : PR_WHITE];
    mbox(b, x0, y0, -hw, x1, y1, hw, 8 | (win_front ? 0 : 2) | 1, rgb, PR_WHITE, gloss);
    if (win_front) {
        float lo[3], hi[3];
        v3(lo, x1 - 0.01f, y0, -hw);
        v3(hi, x1, y1, hw);
        g_box(b, lo, hi, 2, rgb, uvp[PR_WINDOWS]);
    }
    for (side = 0; side < 2; side++)
        for (i = 0; i < n; i++) {
            float a = x0 + (x1 - x0) * i / n, c = x0 + (x1 - x0) * (i + 1) / n, z = side ? -hw : hw;
            float ua = w[0], uc = lerpf(w[0], w[2], clampf((c - a) / 12.8f, 0.2f, 1.0f));
            if (side) {
                v3(p[0], c, y0, z), v3(p[1], a, y0, z), v3(p[2], a, y1, z), v3(p[3], c, y1, z);
            } else {
                v3(p[0], a, y0, z), v3(p[1], c, y0, z), v3(p[2], c, y1, z), v3(p[3], a, y1, z);
            }
            uv[0][0] = ua, uv[0][1] = w[3], uv[1][0] = uc, uv[1][1] = w[3];
            uv[2][0] = uc, uv[2][1] = w[1], uv[3][0] = ua, uv[3][1] = w[1];
            gquad(b, p[0], p[1], p[2], p[3], (const float (*)[2])uv, rgb, -1);
        }
    gloss_from(b, f, gloss);
}

/* an upright mast or post of n sides */
static void post(gbatch *b, float x, float z, float r, float y0, float y1, uint32_t rgb, int what, uint8_t gloss)
{
    float c[3];
    int f = b->nv;
    v3(c, x, 0, z);
    g_prism(b, c, r, y0, y1, 4, HB_PI / 4, rgb, uvp[what], 0);
    gloss_from(b, f, gloss);
}

static void member(gbatch *b, float ax, float ay, float az, float bx, float by, float bz, float r, uint32_t rgb,
                   int what, uint8_t gloss)
{
    float a[3], c[3];
    int f = b->nv;
    v3(a, ax, ay, az);
    v3(c, bx, by, bz);
    g_member(b, a, c, r, 4, rgb, uvp[what]);
    gloss_from(b, f, gloss);
}

/* a tyre hung as a fender on the hull's side at (x, y), z side */
static void tyre(gbatch *b, float x, float y, float z)
{
    float c[3], r[3];
    v3(c, x, y, z);
    v3(r, 0.45f, 0.45f, 0.16f);
    g_blob(b, c, r, 5, 2, 0x1E1E20u, uvp[PR_RUBBER], 7u, 0.0f);
}

/* ---- The boats -------------------------------------------------------------------------------------------- */
static float build_ferry(void)
{
    gbatch *b = model(HB_MOD_FERRY);
    hull_spec h = { 64, 14, 7.0f, 3.2f, 1.6f, 0.6f, 0.10f, 1.6f, 0.78f, 0.4f, 0xB23A2Au, 0x1C3C78u, 0xF4F4F2u,
                    0x9AA6A8u, 0x1C4C9Au, G_HULL, 16, 7 };
    g_hull(b, &h, uvp[PR_DECK]);
    draft[HB_MOD_FERRY] = h.draft;
    deckhouse(b, -24, 20, 7.0f, 9.8f, 6.6f, 0xF2F2F0u, 1, 0, G_HOUSE);
    deckhouse(b, -18, 15, 9.8f, 12.4f, 6.0f, 0xF2F2F0u, 1, 0, G_HOUSE);
    deckhouse(b, 8, 16, 12.4f, 14.8f, 7.2f, 0xF4F4F2u, 1, 1, G_HOUSE);           /* the bridge, its wings */
    mbox(b, -13, 12.4f, -1.4f, -9.5f, 17.6f, 1.4f, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, PR_FUNNEL, G_HOUSE);  /* the funnel */
    {
        int s;
        for (s = -1; s <= 1; s += 2) {   /* lifeboats on the upper deck, orange */
            float c[3], r[3];
            int f = b->nv;
            v3(c, -6, 11.0f, s * 6.6f);
            v3(r, 3.2f, 0.7f, 1.0f);
            g_blob(b, c, r, 8, 3, 0xF06A1Eu, uvp[PR_WHITE], 9u, 0.0f);
            v3(c, 4, 11.0f, s * 6.6f);
            g_blob(b, c, r, 8, 3, 0xF06A1Eu, uvp[PR_WHITE], 9u, 0.0f);
            gloss_from(b, f, G_HULL);
        }
    }
    post(b, 12, 0, 0.18f, 14.8f, 21.0f, 0xF2F2F0u, PR_WHITE, G_STEEL);         /* the radar mast */
    mbox(b, 11.0f, 19.6f, -1.4f, 13.0f, 19.9f, 1.4f, 63, 0x303030u, PR_METAL, G_STEEL);
    return 0.5f * h.len;
}

static float build_tug(void)
{
    gbatch *b = model(HB_MOD_TUG);
    hull_spec h = { 26, 9.5f, 4.6f, 2.8f, 1.4f, 0.5f, 0.08f, 1.0f, 0.70f, 0.5f, 0x222428u, 0xF2F2F0u, 0xD0302Au,
                    0x6E7276u, 0x222428u, G_HULL, 12, 6 };
    int k;
    g_hull(b, &h, uvp[PR_DECK]);
    draft[HB_MOD_TUG] = h.draft;
    deckhouse(b, -3, 7, 4.4f, 6.6f, 3.4f, 0xF2F2F0u, 0, 0, G_HOUSE);
    deckhouse(b, 1, 6.5f, 6.6f, 8.6f, 2.8f, 0xF2F2F0u, 1, 1, G_HOUSE);          /* the wheelhouse */
    mbox(b, -1.5f, 6.6f, -0.8f, 0.4f, 10.2f, 0.8f, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, PR_FUNNEL, G_HOUSE);
    post(b, 4.5f, 0, 0.12f, 8.6f, 13.0f, 0xF2F2F0u, PR_WHITE, G_STEEL);
    for (k = 0; k < 4; k++) {           /* tyres along both sides, a big one on the stem */
        tyre(b, -7 + 4.0f * k, 3.4f, 4.95f);
        tyre(b, -7 + 4.0f * k, 3.4f, -4.95f);
    }
    {
        float c[3], r[3];
        v3(c, 12.9f, 3.0f, 0);
        v3(r, 0.7f, 0.9f, 1.8f);
        g_blob(b, c, r, 8, 3, 0x1E1E20u, uvp[PR_RUBBER], 11u, 0.0f);
    }
    return 0.5f * h.len;
}

static float build_fish(int id, uint32_t top, uint32_t boot, uint32_t house, uint32_t rail, float len)
{
    gbatch *b = model(id);
    hull_spec h = { len, len * 0.32f, 3.0f, 1.2f, 1.3f, 0.5f, 0.16f, 1.2f, 0.66f, 0.6f, 0x9A2E24u, boot, top,
                    0x9A8060u, rail, G_HULL, 9, 5 };
    float hx = len * 0.5f, ys = 3.0f, hw = len * 0.12f;
    g_hull(b, &h, uvp[PR_WOOD]);
    draft[id] = h.draft;
    deckhouse(b, hx * 0.05f, hx * 0.45f, ys, ys + 2.3f, hw, house, 1, 1, G_HOUSE);   /* the wheelhouse forward */
    mbox(b, hx * 0.05f - 0.2f, ys + 2.2f, -hw - 0.2f, hx * 0.45f + 0.3f, ys + 2.4f, hw + 0.2f, 63, 0xE8E8E4u,
         PR_WHITE, G_HOUSE);
    post(b, hx * 0.55f, 0, 0.1f, ys, ys + 6.5f, 0xE8E8E4u, PR_WHITE, G_STEEL);       /* the mast */
    member(b, hx * 0.55f, ys + 2.0f, 0, -hx * 0.6f, ys + 3.2f, 0, 0.07f, 0xD8D4C8u, PR_WOOD, G_NONE);  /* the boom */
    /* the gantry over the stern */
    member(b, -hx * 0.80f, ys, -hw * 1.6f, -hx * 0.80f, ys + 3.4f, -hw * 1.6f, 0.08f, 0xE2E2DEu, PR_METAL, G_STEEL);
    member(b, -hx * 0.80f, ys, hw * 1.6f, -hx * 0.80f, ys + 3.4f, hw * 1.6f, 0.08f, 0xE2E2DEu, PR_METAL, G_STEEL);
    member(b, -hx * 0.80f, ys + 3.4f, -hw * 1.6f, -hx * 0.80f, ys + 3.4f, hw * 1.6f, 0.08f, 0xE2E2DEu, PR_METAL, G_STEEL);
    {
        /* nets heaped on the after deck, orange floats */
        float c[3], r[3];
        int f = b->nv;
        v3(c, -hx * 0.45f, ys + 0.25f, 0);
        v3(r, hx * 0.25f, 0.5f, hw * 0.9f);
        g_blob(b, c, r, 6, 2, 0x3A6A8Au, uvp[PR_ROPE], (uint32_t)id, 0.2f);
        gloss_from(b, f, G_NONE);
    }
    tyre(b, -hx * 0.2f, ys - 0.7f, -h.beam * 0.5f - 0.15f);       /* (the quay's side) */
    tyre(b, hx * 0.25f, ys - 0.6f, -h.beam * 0.5f - 0.1f);
    return hx;
}

/* a sail: a triangle both ways (luff along the mast from y0 to y1 at x, foot back to (x - foot, y0)) */
static void sail(gbatch *b, float x, float y0, float y1, float foot, float rake)
{
    float p[3][3], uv[3][2];
    const float *s = uvp[PR_SAIL];
    int f = b->nv;
    v3(p[0], x, y0, 0);
    v3(p[1], x - rake, y1, 0);
    v3(p[2], x - foot, y0, 0);
    uv[0][0] = s[2], uv[0][1] = s[3], uv[1][0] = s[2], uv[1][1] = s[1], uv[2][0] = s[0], uv[2][1] = s[3];
    gtri3(b, p[0], p[1], p[2], (const float (*)[2])uv, 0xFAFAF6u, -1);
    gtri3(b, p[0], p[2], p[1], (const float (*)[2])uv, 0xF0F0EAu, -1);
    gloss_from(b, f, G_NONE);
}

static float build_sail(void)
{
    gbatch *b = model(HB_MOD_SAIL);
    hull_spec h = { 9.0f, 3.0f, 1.6f, 0.55f, 0.35f, 0.2f, 0.06f, 1.7f, 0.70f, 1.0f, 0x1E3C6Eu, 0x1E3C6Eu, 0xF6F6F4u,
                    0xC8B48Cu, 0x1E4C8Eu, G_HULL, 8, 4 };
    g_hull(b, &h, uvp[PR_WOOD]);
    draft[HB_MOD_SAIL] = h.draft;
    mbox(b, -1.6f, 1.5f, -0.9f, 1.2f, 2.1f, 0.9f, 63 & ~4, 0xF2F2EEu, PR_WHITE, G_HOUSE);    /* the cabin */
    post(b, 0.8f, 0, 0.07f, 1.5f, 13.5f, 0xD8D8D8u, PR_METAL, G_STEEL);
    sail(b, 0.7f, 2.4f, 13.0f, 4.4f, 0.3f);            /* the main */
    sail(b, 4.3f, 1.6f, 12.4f, 3.4f, 3.4f);            /* the jib, from the stem to the masthead */
    return 0.5f * h.len;
}

/* ---- The container ship and its cargo -------------------------------------------------------------------- */
#define SHIP_LEN 130.0f
#define SHIP_BEAM 24.0f
#define SHIP_DEPTH 15.0f
static float build_ship(void)
{
    gbatch *b = model(HB_MOD_SHIP);
    hull_spec h = { SHIP_LEN, SHIP_BEAM, SHIP_DEPTH, 7.0f, 3.0f, 0.8f, 0.04f, 1.2f, 0.82f, 0.2f, 0x9E2A22u, 0xF2F2F0u,
                    0x2058A8u, 0x8E3A2Eu, 0xF2F2F0u, G_HULL, 18, 7 };
    g_hull(b, &h, uvp[PR_DECK]);
    draft[HB_MOD_SHIP] = draft[HB_MOD_CARGO] = h.draft;
    /* the accommodation aft: six decks and the bridge across the beam */
    deckhouse(b, -58, -46, SHIP_DEPTH, SHIP_DEPTH + 15.0f, 9.0f, 0xF4F4F2u, 1, 1, G_HOUSE);
    deckhouse(b, -56, -47, SHIP_DEPTH + 15.0f, SHIP_DEPTH + 17.6f, 12.4f, 0xF4F4F2u, 1, 1, G_HOUSE);
    mbox(b, -54, SHIP_DEPTH + 17.6f, -1.8f, -50.5f, SHIP_DEPTH + 22.0f, 1.8f, 1 | 2 | 8 | 16 | 32, 0xFFFFFFu, PR_FUNNEL, G_HOUSE);
    post(b, -48, 0, 0.25f, SHIP_DEPTH + 17.6f, SHIP_DEPTH + 24.0f, 0xF2F2F0u, PR_WHITE, G_STEEL);
    /* the forecastle */
    mbox(b, 50, SHIP_DEPTH, -10.0f, 58, SHIP_DEPTH + 2.6f, 10.0f, 1 | 8 | 16 | 32, 0x173A6Au, PR_WHITE, G_HULL);
    return 0.5f * h.len;
}

static float build_cargo(void)
{
    gbatch *b = gb_get(MODEL0 + HB_MOD_CARGO, HB_M_CONTAINER, HB_LOD_ALL);
    static const int tiers[7] = { 3, 4, 2, 4, 3, 4, 3 };
    float y0 = SHIP_DEPTH + 0.6f;
    int bay, row, t;
    for (bay = 0; bay < 7; bay++) {
        float x0 = -44.0f + 13.2f * bay, x1 = x0 + 12.2f;
        int nt = tiers[bay];
        for (row = 0; row < 9; row++) {
            float z0 = -11.0f + 2.44f * row, z1 = z0 + 2.44f;
            for (t = 0; t < nt; t++) {
                float lo[3], hi[3], uv[4];
                int liv = (int)(hash32((uint32_t)(bay * 97 + row * 13 + t)) % CONTAINER_LIVERIES), f = b->nv, faces;
                container_uv(liv, uv);
                v3(lo, x0, y0 + 2.6f * t, z0);
                v3(hi, x1, y0 + 2.6f * (t + 1), z1);
                /* its sides only on the stack's outer rows, its top on the top, its ends where the next bay is lower */
                faces = 0;
                if (row == 0) faces |= 16;
                if (row == 8) faces |= 32;
                if (t == nt - 1) faces |= 8;
                if (bay == 0 || t >= tiers[bay - 1]) faces |= 1;
                if (bay == 6 || t >= tiers[bay + 1]) faces |= 2;
                g_box(b, lo, hi, faces, 0xFFFFFFu, uv);
                gloss_from(b, f, G_STEEL);
            }
        }
    }
    return 58.0f;
}

/* ---- The terminal's machines ------------------------------------------------------------------------------ */
/* The cranes' trolley: its frame on the boom's rails, the driver's cab under it, the ropes and the spreader 18 m
 * below (yellow), with a container. Its origin at the boom's underside, x along the boom. */
static float build_trolley(void)
{
    gbatch *b = model(HB_MOD_TROLLEY);
    int s;
    mbox(b, -3.2f, -0.6f, -4.6f, 3.2f, 1.6f, 4.6f, 63, 0xE8EAEAu, PR_CRANE, G_STEEL);
    deckhouse(b, -1.4f, 1.4f, -3.4f, -0.6f, 1.2f, 0xF0F0EEu, 1, 1, G_HOUSE);    /* the cab, its glass all round */
    for (s = -1; s <= 1; s += 2) {
        member(b, -1.6f, -0.6f, s * 3.0f, -1.6f, -18.0f, s * 3.0f, 0.05f, 0x303030u, PR_METAL, G_NONE);
        member(b, 1.6f, -0.6f, s * 3.0f, 1.6f, -18.0f, s * 3.0f, 0.05f, 0x303030u, PR_METAL, G_NONE);
    }
    mbox(b, -1.3f, -18.8f, -6.2f, 1.3f, -18.0f, 6.2f, 63, 0xF2C41Eu, PR_HAZARD, G_STEEL);   /* the spreader */
    mbox(b, -1.22f, -21.4f, -6.1f, 1.22f, -18.8f, 6.1f, 63, 0x2A5A9Au, PR_METAL, G_STEEL);  /* its container */
    return 7.0f;
}

/* A straddle carrier: two lattice legs a side on wheels, the top frame, the cab high at the front, carrying a
 * container between its legs. Origin on the ground at its middle, x forward. */
static float build_straddle(void)
{
    gbatch *b = model(HB_MOD_STRADDLE);
    int s, k;
    for (s = -1; s <= 1; s += 2) {
        float z = s * 2.4f;
        mbox(b, -5.2f, 0.4f, z - 0.35f, 5.2f, 1.4f, z + 0.35f, 63, 0xF0E8D0u, PR_WHITE, G_STEEL);   /* the sill */
        for (k = -1; k <= 1; k += 2) {
            member(b, k * 4.2f, 1.4f, z, k * 3.6f, 11.6f, z, 0.32f, 0xF0E8D0u, PR_WHITE, G_STEEL);
            {
                float c[3], r[3];
                v3(c, k * 4.6f, 0.55f, z);
                v3(r, 0.55f, 0.55f, 0.35f);
                g_blob(b, c, r, 8, 3, 0x1E1E20u, uvp[PR_RUBBER], 3u, 0.0f);
            }
        }
        member(b, -4.0f, 6.0f, z, 4.0f, 6.0f, z, 0.18f, 0xF0E8D0u, PR_WHITE, G_STEEL);
        member(b, -3.9f, 6.0f, z, 3.8f, 11.4f, z, 0.14f, 0xF0E8D0u, PR_WHITE, G_STEEL);
    }
    mbox(b, -4.4f, 11.4f, -2.9f, 4.4f, 12.8f, 2.9f, 63, 0xE8C024u, PR_HAZARD, G_STEEL);       /* the top frame */
    deckhouse(b, 2.8f, 4.8f, 12.8f, 15.0f, 1.0f, 0xF0F0EEu, 1, 1, G_HOUSE);                 /* the cab */
    mbox(b, -4.2f, 12.8f, -1.6f, -1.2f, 14.4f, 1.6f, 63, 0xF0E8D0u, PR_WHITE, G_STEEL);     /* the engine */
    mbox(b, -6.1f, 4.2f, -1.22f, 6.1f, 6.8f, 1.22f, 63, 0xC23A2Au, PR_RUST, G_STEEL);       /* the box it carries */
    return 6.5f;
}

static float build_buoy(int id, uint32_t rgb, int cone)
{
    draft[id] = 0.0f;
    gbatch *b = model(id);
    float c[3], r[3];
    int f = b->nv;
    v3(c, 0, 0, 0);
    g_prism(b, c, 1.1f, -0.6f, 0.9f, 8, 0, rgb, uvp[PR_WHITE], 1);
    v3(c, 0, 0.9f, 0);
    v3(r, 0.9f, 0.25f, 0.9f);
    g_blob(b, c, r, 8, 2, rgb, uvp[PR_WHITE], 1u, 0.0f);
    member(b, 0, 1.0f, 0, 0, 3.4f, 0, 0.1f, rgb, PR_WHITE, G_STEEL);
    v3(c, 0, 0, 0);
    if (cone)
        g_cone(b, c, 0.55f, 3.2f, 4.4f, 8, 0, rgb, uvp[PR_WHITE], 1);
    else
        g_prism(b, c, 0.45f, 3.2f, 4.3f, 8, 0, rgb, uvp[PR_WHITE], 1);
    gloss_from(b, f, G_HULL);
    return 3.0f;
}

void build_models(hb_model *models)
{
    float half[HB_MODELS];
    int k, bi;
    for (k = 0; k < PR_COUNT; k++)
        props_uv(k, uvp[k]);
    half[HB_MOD_FERRY] = build_ferry();
    half[HB_MOD_TUG] = build_tug();
    half[HB_MOD_FISH0] = build_fish(HB_MOD_FISH0, 0x2E78CCu, 0xF2F2F0u, 0xF2F2EEu, 0xF2F2F0u, 15.5f);
    half[HB_MOD_FISH1] = build_fish(HB_MOD_FISH1, 0x24A070u, 0xF4D23Cu, 0xF2F2EEu, 0xF4D23Cu, 13.5f);
    half[HB_MOD_FISH2] = build_fish(HB_MOD_FISH2, 0xF4F4F0u, 0xD0322Au, 0xE0CCA8u, 0x2E6CC0u, 14.5f);
    half[HB_MOD_SAIL] = build_sail();
    half[HB_MOD_SHIP] = build_ship();
    half[HB_MOD_CARGO] = build_cargo();
    half[HB_MOD_TROLLEY] = build_trolley();
    half[HB_MOD_STRADDLE] = build_straddle();
    half[HB_MOD_BUOY_R] = build_buoy(HB_MOD_BUOY_R, 0xD02A22u, 0);
    half[HB_MOD_BUOY_G] = build_buoy(HB_MOD_BUOY_G, 0x1E9A4Au, 1);
    for (bi = 0; bi < nbatches; bi++)          /* (what no gloss was given: none) */
        if (batches[bi].cell >= MODEL0)
            for (k = 0; k < batches[bi].nv; k++)
                if (batches[bi].v[k].alpha == 255)
                    batches[bi].v[k].alpha = 0;
    for (k = 0; k < HB_MODELS; k++) {
        int i;
        float r = 0;
        for (bi = 0; bi < nbatches; bi++)
            if (batches[bi].cell == MODEL0 + k)
                for (i = 0; i < batches[bi].nv; i++) {
                    float d = sqrtf(dot3(batches[bi].v[i].p, batches[bi].v[i].p));
                    if (d > r)
                        r = d;
                }
        memset(&models[k], 0, sizeof models[k]);
        models[k].radius = r;
        models[k].half_len = half[k];
        models[k].draft = draft[k];
    }
}
