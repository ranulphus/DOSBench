/* gfprog.h - GFORS's ARB vertex and fragment programs (t_forest.c; docs/glosbench.md). Text only, no GL: a host tool
 * can run them through a card's compiler. Each fragment program family has a full variant and a cheaper one (one
 * shadow sample, fewer textures and terms) for a card whose native limits the full one passes
 * (GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB 0 at load: the R300 family's 64 ALU instructions, say).
 *
 * Their parameters (program.env, set once a frame unless said):
 *   vertex     0-3 the shadow map's matrix (world to its s, t, r), 4 the eye, 5 towards the sun, 6 the wind (x and z
 *              amplitude, time, flutter), 7 the mist's plane (y over it: dot with (x, y, z, 1)), 8 the mist (-1/its
 *              fall, its density at the plane, the haze, -1/ln 2), 9 the mist's cool colour, 10 its warm one less the
 *              cool, 11 the grass's fade (end, 1/(end - start)), 12 the motes' box (side, 1/side, time, size),
 *              13 and 14 the camera's right and up, 15 the water's flow (two uv offsets), 16 the far trees'
 *              cards' growth (from, 1/over), 17 the mist at the eye (2^(-h/fall) of its height h over the plane, h,
 *              ln 2/fall), 19 the falls' streaks' scroll (time x speed), 20 the light shafts' light (the sun's, by
 *              their gain)
 *              locals 0-15: an instanced draw's 8 instances (0-7: x, y, z, scale; 8-15: cos yaw, sin yaw, phase,
 *              tint), a patch's (0-7: x, y, z, phase; 8-15: its corners' heights)
 *   fragment   0 towards the sun, 1 its light, 2 the sky's, 3 the ground's bounce, 4-7 the shadow samples' offsets,
 *              8 the shadow compare (K, 1 + K bias, 1/4), 9 the water's body, 10 the leaves' light through them,
 *              11 the horizon's cool, 12 its warm less the cool, 13 the zenith, 14 the sun's glow, 15 its disc,
 *              16 the god rays' sun (u, v, spread), 17 their tint, 18 a fill light under every surface's (nothing
 *              goes black) */
#ifndef GFPROG_H
#define GFPROG_H

enum {
    GF_VP_GROUND, GF_VP_SOLID, GF_VP_BARK, GF_VP_LEAF, GF_VP_GRASS, GF_VP_WATER, GF_VP_FAR, GF_VP_SKY, GF_VP_DEPTH,
    GF_VP_DEPTH_INST, GF_VP_POST, GF_VP_MOTE, GF_VP_CARD, GF_VP_CARD_DEPTH, GF_VP_SHAFT, GF_VP_SPRAY, GF_VP_SLEAF,
    GF_VP_FALL, GF_VP_MIST, GF_VP_COUNT
};
enum {
    GF_FP_GROUND, GF_FP_SOLID, GF_FP_LEAF, GF_FP_WATER,        /* the families with a cheaper variant (lite) */
    GF_FP_FAR, GF_FP_FARCARD, GF_FP_SKY, GF_FP_SUNMASK, GF_FP_BLUR, GF_FP_COMP, GF_FP_MOTE, GF_FP_SHAFT, GF_FP_SPRAY,
    GF_FP_FALL, GF_FP_MIST, GF_FP_COUNT
};
#define GF_FP_LITE_FAMILIES 4

/* A program's text: vertex program v, or fragment program f (lite: its cheaper variant, where it has one). */
const char *gf_vp_text(int v);
const char *gf_fp_text(int f, int lite);
const char *gf_vp_name(int v);
const char *gf_fp_name(int f);

#endif
