/* gfprog.c - GFORS's ARB programs (gfprog.h): built from shared pieces, kept within the R300 family's fragment
 * limits (64 ALU instructions, 32 texture instructions, four indirections, 32 constants, eight inputs, no
 * fragment.position) and the NV30's, and without ARL (the NV cards run programs with it on the CPU). */
#include "gfprog.h"
#include <stddef.h>

/* ---- Vertex programs ---------------------------------------------------------------------------------------- */
#define VP_HEAD \
    "!!ARBvp1.0\n" \
    "ATTRIB ip = vertex.position;\n" \
    "ATTRIB in = vertex.normal;\n" \
    "ATTRIB ic = vertex.color;\n" \
    "ATTRIB iu = vertex.texcoord[0];\n" \
    "ATTRIB ia = vertex.texcoord[1];\n" \
    "PARAM mvp[4] = { state.matrix.mvp };\n" \
    "PARAM sm[4] = { program.env[0..3] };\n" \
    "PARAM eye = program.env[4];\n" \
    "PARAM sun = program.env[5];\n" \
    "PARAM wind = program.env[6];\n" \
    "PARAM mpl = program.env[7];\n" \
    "PARAM mp = program.env[8];\n" \
    "PARAM mc = program.env[9];\n" \
    "PARAM md = program.env[10];\n" \
    "TEMP wp, n, v, t, d, f;\n"

#define VP_POS \
    "DP4 result.position.x, mvp[0], wp;\n" \
    "DP4 result.position.y, mvp[1], wp;\n" \
    "DP4 result.position.z, mvp[2], wp;\n" \
    "DP4 result.position.w, mvp[3], wp;\n"

/* the shadow map's coordinates (s, t, r) and how much its shadow counts (w: 0 at the map's edge, 1 inside) */
#define VP_SHADOW \
    "DP4 t.x, sm[0], wp;\n" \
    "DP4 t.y, sm[1], wp;\n" \
    "DP4 t.z, sm[2], wp;\n" \
    "SUB d.xy, t, 0.5;\n" \
    "ABS d.xy, d;\n" \
    "MAX d.x, d.x, d.y;\n" \
    "MAD d.x, d.x, -14.0, 7.0;\n" \
    "MIN d.x, d.x, 1.0;\n" \
    "MAX t.w, d.x, 0.0;\n" \
    "MOV result.texcoord[1], t;\n"

/* the mist between the eye and wp: its colour (secondary: cool, warmer towards the sun) and its amount (f.x). Its
 * density falls off with height h over the plane, rho0 2^(-h/H): along a straight ray from height he to hp its
 * integral is rho0 L (2^(-he/H) - 2^(-hp/H)) / ((hp - he) ln2 / H), the limit rho0 L 2^(-hp/H) as they meet; plus
 * the haze. v: the unit vector from the eye. (env 17: 2^(-he/H), he, ln2/H, from the eye's height each frame) */
#define VP_MIST \
    "PARAM me = program.env[17];\n" \
    "SUB v, wp, eye;\n" \
    "DP3 d.x, v, v;\n" \
    "RSQ d.y, d.x;\n" \
    "MUL d.z, d.x, d.y;\n" \
    "MUL v.xyz, v, d.y;\n" \
    "DP4 t.x, mpl, wp;\n" \
    "MUL t.y, t.x, mp.x;\n" \
    "MIN t.y, t.y, 4.0;\n" \
    "EX2 t.y, t.y;\n" \
    "SUB t.z, t.x, me.y;\n" \
    "MUL t.z, t.z, me.z;\n" \
    "ABS t.z, t.z;\n" \
    "SUB t.w, me.x, t.y;\n" \
    "ABS t.w, t.w;\n" \
    "MAX t.x, t.z, 0.05;\n" \
    "RCP t.x, t.x;\n" \
    "MUL t.w, t.w, t.x;\n" \
    "MAD t.z, t.z, -20.0, 1.0;\n" \
    "MAX t.z, t.z, 0.0;\n" \
    "MAD t.w, t.y, t.z, t.w;\n" \
    "MAD t.w, t.w, mp.y, mp.z;\n" \
    "MUL t.w, t.w, d.z;\n" \
    "MUL t.w, t.w, mp.w;\n" \
    "EX2 t.w, t.w;\n" \
    "SUB f.x, 1.0, t.w;\n" \
    "DP3 t.y, v, sun;\n" \
    "MAX t.y, t.y, 0.0;\n" \
    "MUL t.z, t.y, t.y;\n" \
    "MUL t.z, t.z, t.z;\n" \
    "MUL t.z, t.z, t.z;\n" \
    "MUL t.y, t.y, 0.3;\n" \
    "MAD t.y, t.z, 0.7, t.y;\n" \
    "MAD result.color.secondary, md, t.y, mc;\n"

/* An instanced draw: the vertex's copy (ia.x, its slot) picks its instance's two parameters, p0 and p1, by weights
 * of 1 for its own slot and 0 for the others (no ARL). */
#define VP_PICK \
    "PARAM L[16] = { program.local[0..15] };\n" \
    "TEMP w0, w1, p0, p1;\n" \
    "SUB w0, ia.x, { 0.0, 1.0, 2.0, 3.0 };\n" \
    "ABS w0, w0;\n" \
    "MIN w0, w0, 1.0;\n" \
    "SUB w0, 1.0, w0;\n" \
    "SUB w1, ia.x, { 4.0, 5.0, 6.0, 7.0 };\n" \
    "ABS w1, w1;\n" \
    "MIN w1, w1, 1.0;\n" \
    "SUB w1, 1.0, w1;\n" \
    "MUL p0, L[0], w0.x;\n" \
    "MAD p0, L[1], w0.y, p0;\n" \
    "MAD p0, L[2], w0.z, p0;\n" \
    "MAD p0, L[3], w0.w, p0;\n" \
    "MAD p0, L[4], w1.x, p0;\n" \
    "MAD p0, L[5], w1.y, p0;\n" \
    "MAD p0, L[6], w1.z, p0;\n" \
    "MAD p0, L[7], w1.w, p0;\n" \
    "MUL p1, L[8], w0.x;\n" \
    "MAD p1, L[9], w0.y, p1;\n" \
    "MAD p1, L[10], w0.z, p1;\n" \
    "MAD p1, L[11], w0.w, p1;\n" \
    "MAD p1, L[12], w1.x, p1;\n" \
    "MAD p1, L[13], w1.y, p1;\n" \
    "MAD p1, L[14], w1.z, p1;\n" \
    "MAD p1, L[15], w1.w, p1;\n"

/* the wind's push at this vertex (d.x, metres along the wind): two slow waves and a flutter, by its sway (ia.y)
 * and the instance's size; sines by parabolas (h (1 - |h|) of a sawtooth h) */
#define VP_SWAY(phase) \
    "MUL d, wind.z, { 0.21, 0.67, 2.3, 0.0 };\n" \
    "ADD d.xyz, d, " phase ";\n" \
    "MAD d.xyz, ia.z, { 0.35, 1.0, 3.1, 0.0 }, d;\n" \
    "FRC d.xyz, d;\n" \
    "MAD d.xyz, d, 2.0, -1.0;\n" \
    "ABS t.xyz, d;\n" \
    "SUB t.xyz, 1.0, t;\n" \
    "MUL d.xyz, d, t;\n" \
    "DP3 d.x, d, { 4.0, 1.6, 0.0, 0.0 };\n" \
    "MAD d.x, d.z, wind.w, d.x;\n" \
    "MUL d.x, d.x, ia.y;\n"

/* placed: turned by its yaw (p1.x cos, p1.y sin), scaled by p0.w, at p0; swayed; its normal turned */
#define VP_PLACE \
    "MUL t.x, p1.x, ip.x;\n" \
    "MAD t.x, p1.y, ip.z, t.x;\n" \
    "MUL t.z, p1.x, ip.z;\n" \
    "MAD t.z, -p1.y, ip.x, t.z;\n" \
    "MOV t.y, ip.y;\n" \
    "MAD wp.xyz, t, p0.w, p0;\n" \
    "MUL d.x, d.x, p0.w;\n" \
    "MAD wp.x, wind.x, d.x, wp.x;\n" \
    "MAD wp.z, wind.y, d.x, wp.z;\n" \
    "MOV wp.w, 1.0;\n" \
    "MUL n.x, p1.x, in.x;\n" \
    "MAD n.x, p1.y, in.z, n.x;\n" \
    "MUL n.z, p1.x, in.z;\n" \
    "MAD n.z, -p1.y, in.x, n.z;\n" \
    "MOV n.y, in.y;\n"

/* a tangent frame from the normal n: T round (up x n), B along (n x T) */
#define VP_FRAME \
    "TEMP tg, bt;\n" \
    "XPD tg.xyz, { 0.05, 1.0, 0.0, 0.0 }, n;\n" \
    "DP3 d.x, tg, tg;\n" \
    "RSQ d.x, d.x;\n" \
    "MUL tg.xyz, tg, d.x;\n" \
    "XPD bt.xyz, n, tg;\n" \
    "MOV result.texcoord[3].xyz, tg;\n" \
    "MOV result.texcoord[4].xyz, bt;\n" \
    "SUB result.texcoord[5].xyz, sun, v;\n"

static const char vp_ground[] =
    VP_HEAD
    "MOV wp, ip;\n"
    VP_POS VP_SHADOW VP_MIST
    "MUL result.texcoord[0], wp.xzzz, 0.3125;\n"
    "MAD result.texcoord[3], wp.xzzz, { 0.0025, 0.003125, 0.0, 0.0 }, { 0.5, 0.5, 0.0, 1.0 };\n"
    "MOV result.texcoord[2].xyz, in;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "MOV result.color, ic;\n"
    "END\n";

static const char vp_solid[] =
    VP_HEAD
    "MOV wp, ip;\n"
    "MOV n, in;\n"
    VP_POS VP_SHADOW VP_MIST VP_FRAME
    "MOV result.texcoord[0].xy, iu;\n"
    "MOV result.texcoord[0].z, ia.w;\n"
    "MOV result.texcoord[0].w, ia.y;\n"
    "MOV result.texcoord[2].xyz, n;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "MOV result.color, ic;\n"
    "END\n";

static const char vp_bark[] =
    VP_HEAD VP_PICK VP_SWAY("p1.z") VP_PLACE
    VP_POS VP_SHADOW VP_MIST VP_FRAME
    "MOV result.texcoord[0].xy, iu;\n"
    "MOV result.texcoord[0].z, ia.w;\n"
    "MOV result.texcoord[0].w, 0.0;\n"
    "MOV result.texcoord[2].xyz, n;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "MOV result.color, ic;\n"
    "END\n";

/* leaves: as the bark, the instance's tint on the colour, and how much the sun shines through them (towards it) */
static const char vp_leaf[] =
    VP_HEAD VP_PICK VP_SWAY("p1.z") VP_PLACE
    VP_POS VP_SHADOW VP_MIST
    "MOV result.texcoord[0], iu;\n"
    "MOV result.texcoord[2].xyz, n;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "DP3 t.x, v, sun;\n"
    "MAX t.x, t.x, 0.0;\n"
    "MUL t.x, t.x, t.x;\n"
    "MUL t.x, t.x, t.x;\n"
    "MAD result.texcoord[3].x, t.x, 0.9, 0.06;\n"
    "MAD t.xyz, p1.w, { 0.10, 0.07, -0.06, 0.0 }, 1.0;\n"
    "MUL result.color.xyz, ic, t;\n"
    "MOV result.color.w, ic.w;\n"
    "END\n";

/* a patch of grass: its corner (p0.xyz), its corners' heights (p1) laid under its tufts bilinearly; the tufts
 * shrink to nothing towards the grass's end (env 11) */
static const char vp_grass[] =
    VP_HEAD
    "PARAM gf = program.env[11];\n"
    VP_PICK
    "MUL t.xy, ip.xzzz, 0.25;\n"
    "SUB d.xy, p1.ywww, p1.xzzz;\n"
    "MAD d.xy, d, t.x, p1.xzzz;\n"
    "SUB d.z, d.y, d.x;\n"
    "MAD n.w, d.z, t.y, d.x;\n"
    "ADD wp.xyz, p0, ip;\n"
    "SUB d.xyz, wp, eye;\n"
    "DP3 d.x, d, d;\n"
    "RSQ d.y, d.x;\n"
    "MUL d.x, d.x, d.y;\n"
    "SUB d.x, gf.x, d.x;\n"
    "MUL d.x, d.x, gf.y;\n"
    "MIN d.x, d.x, 1.0;\n"
    "MAX d.x, d.x, 0.0;\n"
    "MUL t.w, ip.y, d.x;\n"
    "ADD wp.y, p0.y, n.w;\n"
    "ADD wp.y, wp.y, t.w;\n"
    "MOV wp.w, 1.0;\n"
    "MOV f.y, d.x;\n"
    VP_SWAY("p0.w")
    "MUL d.x, d.x, f.y;\n"
    "MAD wp.x, wind.x, d.x, wp.x;\n"
    "MAD wp.z, wind.y, d.x, wp.z;\n"
    VP_POS VP_SHADOW VP_MIST
    "MOV result.texcoord[0], iu;\n"
    "MOV result.texcoord[2].xyz, in;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "DP3 t.x, v, sun;\n"
    "MAX t.x, t.x, 0.0;\n"
    "MUL t.x, t.x, t.x;\n"
    "MUL t.x, t.x, t.x;\n"
    "MAD result.texcoord[3].x, t.x, 0.7, 0.05;\n"
    "MOV result.color, ic;\n"
    "END\n";

static const char vp_water[] =
    VP_HEAD
    "PARAM flow = program.env[15];\n"
    "MOV wp, ip;\n"
    VP_POS VP_SHADOW VP_MIST
    "MAD result.texcoord[0], wp.xzzz, { 0.22, 0.5, 0.0, 0.0 }, flow.xyyy;\n"
    "MUL t.xy, wp.xzzz, { 0.75, 1.3, 0.0, 0.0 };\n"
    "MAD t.x, wp.z, 0.2, t.x;\n"
    "MAD t.y, wp.x, -0.15, t.y;\n"
    "ADD result.texcoord[3], t.xyyy, flow.zwww;\n"
    "SUB result.texcoord[2].xyz, eye, wp;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "MOV result.color, ic;\n"
    "END\n";

static const char vp_far[] =
    VP_HEAD
    "MOV wp, ip;\n"
    VP_POS VP_MIST
    "MUL result.texcoord[0].xy, wp.xzzz, 0.034;\n"
    "MOV result.texcoord[1], iu;\n"
    "MUL t.xy, wp.xzzz, 0.0123;\n"
    "MAD result.texcoord[3].x, wp.z, 0.0071, t.x;\n"
    "MAD result.texcoord[3].y, wp.x, -0.0071, t.y;\n"
    "MOV result.texcoord[2].xyz, in;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "MOV result.color, ic;\n"
    "END\n";

static const char vp_sky[] =
    VP_HEAD
    "MAD wp.xyz, ip, 600.0, eye;\n"
    "MOV wp.w, 1.0;\n"
    VP_POS
    "MOV result.texcoord[0], ip;\n"
    "END\n";

/* the shadow map's and the god rays' occluders: the position, the cut-out's coordinates, black */
static const char vp_depth[] =
    VP_HEAD
    "MOV wp, ip;\n"
    VP_POS
    "MOV result.texcoord[0], iu;\n"
    "MOV result.color, { 0.0, 0.0, 0.0, 1.0 };\n"
    "END\n";

static const char vp_depth_inst[] =
    VP_HEAD VP_PICK VP_SWAY("p1.z") VP_PLACE VP_POS
    "MOV result.texcoord[0], iu;\n"
    "MOV result.color, { 0.0, 0.0, 0.0, 1.0 };\n"
    "END\n";

static const char vp_post[] =
    "!!ARBvp1.0\n"
    "MOV result.position, vertex.position;\n"
    "MOV result.texcoord[0], vertex.texcoord[0];\n"
    "END\n";

/* motes: a box of them round the eye (side mt.x), drifting, each a quad turned to the camera (corner ia.xy, size
 * ia.w); brighter towards the sun, fading near and far */
static const char vp_mote[] =
    VP_HEAD
    "PARAM mt = program.env[12];\n"
    "PARAM rt = program.env[13];\n"
    "PARAM up = program.env[14];\n"
    "MAD t.xyz, { 0.13, 0.035, -0.09, 0.0 }, mt.z, ip;\n"
    "SUB t.xyz, t, eye;\n"
    "MAD t.xyz, mt.x, 0.5, t;\n"
    "MUL t.xyz, t, mt.y;\n"
    "FRC t.xyz, t;\n"
    "SUB t.xyz, t, 0.5;\n"
    "MAD wp.xyz, t, mt.x, eye;\n"
    "MOV wp.w, 1.0;\n"
    "MUL d.x, ia.w, mt.w;\n"
    "MUL d.y, ia.x, d.x;\n"
    "MUL d.z, ia.y, d.x;\n"
    "MAD wp.xyz, rt, d.y, wp;\n"
    "MAD wp.xyz, up, d.z, wp;\n"
    VP_POS VP_SHADOW
    "SUB v, wp, eye;\n"
    "DP3 d.x, v, v;\n"
    "RSQ d.y, d.x;\n"
    "MUL d.z, d.x, d.y;\n"
    "MUL v.xyz, v, d.y;\n"
    "DP3 t.x, v, sun;\n"
    "MAX t.x, t.x, 0.0;\n"
    "MUL t.y, t.x, t.x;\n"
    "MUL t.y, t.y, t.y;\n"
    "MAD t.x, t.y, 0.85, 0.15;\n"
    "MUL t.y, d.z, 0.3;\n"
    "MIN t.y, t.y, 1.0;\n"
    "MAD t.z, d.z, -0.16, 1.6;\n"
    "MIN t.z, t.z, 1.0;\n"
    "MAX t.z, t.z, 0.0;\n"
    "MUL t.x, t.x, t.y;\n"
    "MUL t.x, t.x, t.z;\n"
    "MUL result.color, { 1.7, 1.5, 1.05, 1.0 }, t.x;\n"
    "MOV result.texcoord[0], iu;\n"
    "END\n";

/* the far trees' cards: each vertex its tree's foot and its corner's offset (ia), the offset grown from nothing
 * at env 16's x (metres from the eye) over 1/y: nearer, the tree's model stands there instead */
#define VP_CARD_PLACE \
    "PARAM cg = program.env[16];\n" \
    "SUB d.xyz, ip, eye;\n" \
    "DP3 d.x, d, d;\n" \
    "RSQ d.y, d.x;\n" \
    "MUL d.x, d.x, d.y;\n" \
    "SUB d.x, d.x, cg.x;\n" \
    "MUL d.x, d.x, cg.y;\n" \
    "MIN d.x, d.x, 1.0;\n" \
    "MAX d.x, d.x, 0.0;\n" \
    "MAD wp.xyz, ia, d.x, ip;\n" \
    "MOV wp.w, 1.0;\n"

static const char vp_card[] =
    VP_HEAD VP_CARD_PLACE VP_POS VP_MIST
    "MOV result.texcoord[1], iu;\n"
    "MOV result.texcoord[2].xyz, in;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "MOV result.color, ic;\n"
    "END\n";

static const char vp_card_depth[] =
    VP_HEAD VP_CARD_PLACE VP_POS
    "MOV result.texcoord[0], iu;\n"
    "MOV result.color, { 0.0, 0.0, 0.0, 1.0 };\n"
    "END\n";

/* the light shafts: slices through the mist near the eye (their quads made each frame on the CPU, each holding the
 * sun's direction), each fragment's in-scattered sunlight by the mist's density there, the slice's thickness (ia.x),
 * a phase brighter towards the sun, what the mist between leaves of it; the fragment program lets it through only
 * where the shadow map says the sun reaches: beams between the trunks and through the gaps in the canopy */
static const char vp_shaft[] =
    VP_HEAD
    "PARAM shc = program.env[20];\n"
    "MOV wp, ip;\n"
    "MOV wp.w, 1.0;\n"
    VP_POS VP_SHADOW VP_MIST
    "DP4 t.x, mpl, wp;\n"
    "MUL t.x, t.x, mp.x;\n"
    "MIN t.x, t.x, 4.0;\n"
    "EX2 t.x, t.x;\n"
    "MUL t.x, t.x, t.x;\n"
    "MAD t.x, t.x, mp.y, mp.z;\n"
    "MUL t.x, t.x, ia.x;\n"
    "DP3 t.y, v, sun;\n"
    "MAX t.y, t.y, 0.0;\n"
    "MUL t.z, t.y, t.y;\n"
    "MUL t.z, t.z, t.z;\n"
    "MAD t.y, t.z, 0.8, 0.5;\n"
    "MUL t.x, t.x, t.y;\n"
    "SUB t.w, 1.0, f.x;\n"
    "MUL t.x, t.x, t.w;\n"
    "MUL result.color.xyz, shc, t.x;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

/* spray at the falls: particles rising and drifting downstream from their lips (ip, their way in the normal), each a
 * quad turned to the camera (corner ia.xy, its phase ia.z, size ia.w), growing and fading over its life */
static const char vp_spray[] =
    VP_HEAD
    "PARAM mt = program.env[12];\n"
    "PARAM rt = program.env[13];\n"
    "PARAM up = program.env[14];\n"
    "MUL t.x, mt.z, 0.45;\n"
    "ADD t.x, t.x, ia.z;\n"
    "FRC t.x, t.x;\n"
    "MUL t.y, t.x, t.x;\n"
    "MAD wp.xyz, in, t.x, ip;\n"
    "MAD wp.y, t.y, -0.5, wp.y;\n"
    "MOV wp.w, 1.0;\n"
    "MAD t.z, t.x, 1.6, 0.4;\n"
    "MUL t.z, t.z, ia.w;\n"
    "MUL d.y, ia.x, t.z;\n"
    "MUL d.z, ia.y, t.z;\n"
    "MAD wp.xyz, rt, d.y, wp;\n"
    "MAD wp.xyz, up, d.z, wp;\n"
    VP_POS VP_SHADOW
    "SUB t.w, 1.0, t.x;\n"
    "MUL t.w, t.w, t.x;\n"
    "MUL t.w, t.w, 4.0;\n"
    "MUL result.color, { 0.09, 0.095, 0.10, 1.0 }, t.w;\n"
    "MOV result.texcoord[0], iu;\n"
    "END\n";

/* still foliage: ivy, grass on the walls' tops (no instance, no sway) */
static const char vp_sleaf[] =
    VP_HEAD
    "MOV wp, ip;\n"
    VP_POS VP_SHADOW VP_MIST
    "MOV result.texcoord[0], iu;\n"
    "MOV result.texcoord[2].xyz, in;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "DP3 t.x, v, sun;\n"
    "MAX t.x, t.x, 0.0;\n"
    "MUL t.x, t.x, t.x;\n"
    "MUL t.x, t.x, t.x;\n"
    "MAD result.texcoord[3].x, t.x, 0.6, 0.05;\n"
    "MOV result.color, ic;\n"
    "END\n";

/* the falls' sheets: placed as they are, their streaks scrolling down (uv.y by the time and the sheet's speed, ia.x);
 * their alpha the vertex's; lit by the sky and the sun through them */
static const char vp_fall[] =
    VP_HEAD
    "PARAM fl = program.env[19];\n"
    "MOV wp, ip;\n"
    VP_POS VP_SHADOW VP_MIST
    "MUL t.x, fl.x, ia.x;\n"
    "SUB result.texcoord[0].y, iu.y, t.x;\n"
    "MOV result.texcoord[0].x, iu.x;\n"
    "MOV result.texcoord[2].xyz, in;\n"
    "MOV result.texcoord[2].w, f.x;\n"
    "DP3 t.x, v, sun;\n"
    "MAX t.x, t.x, 0.0;\n"
    "MAD result.texcoord[3].x, t.x, 0.8, 0.2;\n"
    "MOV result.color, ic;\n"
    "END\n";

/* mist banks: lying flat, faded where seen edge-on and close to, their colour the mist's (warmer towards the sun) */
static const char vp_mist[] =
    VP_HEAD
    "MOV wp, ip;\n"
    VP_POS VP_SHADOW VP_MIST
    "MAD t.xyz, md, t.y, mc;\n"
    "ABS d.x, v.y;\n"
    "MAD d.x, d.x, 3.0, -0.12;\n"
    "MAD d.y, d.z, 0.033, -0.55;\n"
    "MIN d.xy, d, 1.0;\n"
    "MAX d.xy, d, 0.0;\n"
    "MUL d.x, d.x, d.y;\n"
    "MUL t.w, d.x, ic.w;\n"
    "MOV result.color, t;\n"
    "MOV result.texcoord[0], iu;\n"
    "END\n";

/* ---- Fragment programs ---------------------------------------------------------------------------------------- */
#define FP_LIGHT \
    "PARAM sun = program.env[0];\n" \
    "PARAM sunc = program.env[1];\n" \
    "PARAM sky = program.env[2];\n" \
    "PARAM gnd = program.env[3];\n" \
    "PARAM sk = program.env[8];\n"
#define FP_TAPS \
    "PARAM o0 = program.env[4];\n" \
    "PARAM o1 = program.env[5];\n" \
    "PARAM o2 = program.env[6];\n" \
    "PARAM o3 = program.env[7];\n"
/* four samples of the shadow map round sc, their coordinates first (one indirection) */
#define FP_TAP4(unit) \
    "ADD s0, sc, o0;\n" \
    "ADD s1, sc, o1;\n" \
    "ADD s2, sc, o2;\n" \
    "ADD s3, sc, o3;\n" \
    "TEX s0, s0, texture[" unit "], 2D;\n" \
    "TEX s1, s1, texture[" unit "], 2D;\n" \
    "TEX s2, s2, texture[" unit "], 2D;\n" \
    "TEX s3, s3, texture[" unit "], 2D;\n"
/* the light reaching the surface: each sample's soft compare (1 - (r - depth) K, clamped), their mean, faded to 1
 * at the map's edge (sc.w): into l.z */
#define FP_SHADE4 \
    "MOV q.x, s0.x;\n" \
    "MOV q.y, s1.x;\n" \
    "MOV q.z, s2.x;\n" \
    "MOV q.w, s3.x;\n" \
    "MAD l.z, sc.z, -sk.x, sk.y;\n" \
    "MAD_SAT q, q, sk.x, l.z;\n" \
    "DP4 l.z, q, sk.z;\n" \
    "LRP l.z, sc.w, l.z, 1.0;\n"
#define FP_SHADE1 \
    "MAD l.x, sc.z, -sk.x, sk.y;\n" \
    "MAD_SAT l.z, s0.x, sk.x, l.x;\n" \
    "LRP l.z, sc.w, l.z, 1.0;\n"

/* the ground: grass, moss and rock over the litter by the vertex colour's weights, the macro texture's shade and
 * colour over them; a bump map laid flat; the sun, its shadow, the sky's hemisphere; the mist */
static const char fp_ground[] =
    "!!ARBfp1.0\n"
    "ATTRIB w = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    "ATTRIB mu = fragment.texcoord[3];\n"
    "PARAM fill = program.env[18];\n"
    FP_LIGHT FP_TAPS
    "TEMP a, b, c, d, m, n, s0, s1, s2, s3, q, l;\n"
    "TEX a, uv, texture[1], 2D;\n"
    "TEX b, uv, texture[2], 2D;\n"
    "TEX c, uv, texture[3], 2D;\n"
    "TEX d, uv, texture[4], 2D;\n"
    "TEX n, uv, texture[5], 2D;\n"
    "TEX m, mu, texture[0], 2D;\n"
    FP_TAP4("6")
    "SUB a, a, b;\n"
    "SUB c, c, b;\n"
    "SUB d, d, b;\n"
    "MAD b, a, w.x, b;\n"
    "MAD b, c, w.y, b;\n"
    "MAD b, d, w.z, b;\n"
    "MUL b, b, m;\n"
    "MAD n, n, { 1.3, 0.0, 1.3, 0.0 }, { -0.65, 0.0, -0.65, 0.0 };\n"
    "ADD n.xyz, n, nf;\n"
    "DP3 l.x, n, n;\n"
    "RSQ l.x, l.x;\n"
    "MUL n.xyz, n, l.x;\n"
    "DP3_SAT l.y, n, sun;\n"
    FP_SHADE4
    "MUL l.y, l.y, l.z;\n"
    "MAD l.w, n.y, 0.5, 0.5;\n"
    "LRP a.xyz, l.w, sky, gnd;\n"
    "ADD a.xyz, a, fill;\n"
    "MAD a.xyz, sunc, l.y, a;\n"
    "MUL b.xyz, b, a;\n"
    "MUL b.xyz, b, 1.333;\n"
    "LRP result.color.xyz, nf.w, mist, b;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

static const char fp_ground_lite[] =
    "!!ARBfp1.0\n"
    "ATTRIB w = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    "ATTRIB mu = fragment.texcoord[3];\n"
    "PARAM fill = program.env[18];\n"
    FP_LIGHT
    "TEMP a, b, d, m, s0, l;\n"
    "TEX a, uv, texture[1], 2D;\n"
    "TEX b, uv, texture[2], 2D;\n"
    "TEX d, uv, texture[4], 2D;\n"
    "TEX m, mu, texture[0], 2D;\n"
    "TEX s0, sc, texture[6], 2D;\n"
    "SUB a, a, b;\n"
    "SUB d, d, b;\n"
    "MAD b, a, w.x, b;\n"
    "MAD b, d, w.z, b;\n"
    "MUL b, b, m;\n"
    "DP3_SAT l.y, nf, sun;\n"
    FP_SHADE1
    "MUL l.y, l.y, l.z;\n"
    "MAD l.w, nf.y, 0.5, 0.5;\n"
    "LRP a.xyz, l.w, sky, gnd;\n"
    "ADD a.xyz, a, fill;\n"
    "MAD a.xyz, sunc, l.y, a;\n"
    "MUL b.xyz, b, a;\n"
    "MUL b.xyz, b, 1.333;\n"
    "LRP result.color.xyz, nf.w, mist, b;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

/* bark, rock, stone, wood: a normal map in the surface's frame (T, B, N); moss on what faces up (uv.z); wet (uv.w):
 * darker, and the sun's glint on it (the half vector); the shadow; the sky; the mist */
static const char fp_solid[] =
    "!!ARBfp1.0\n"
    "ATTRIB tint = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    "ATTRIB tg = fragment.texcoord[3];\n"
    "ATTRIB bt = fragment.texcoord[4];\n"
    "ATTRIB hv = fragment.texcoord[5];\n"
    FP_LIGHT FP_TAPS
    "PARAM ex = { 40.0, 0.0, 0.0, 0.0 };\n"
    "PARAM fill = program.env[18];\n"
    "TEMP a, nm, mo, s0, s1, s2, s3, p, q, l, h, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX nm, uv, texture[1], 2D;\n"
    "TEX mo, uv, texture[2], 2D;\n"
    FP_TAP4("3")
    "MAD nm, nm, 2.0, -1.0;\n"
    "MUL p.xyz, tg, nm.x;\n"
    "MAD p.xyz, bt, nm.y, p;\n"
    "MAD p.xyz, nf, nm.z, p;\n"
    "DP3 l.x, p, p;\n"
    "RSQ l.x, l.x;\n"
    "MUL p.xyz, p, l.x;\n"
    "MAD_SAT l.x, p.y, 2.5, -0.6;\n"
    "MUL l.x, l.x, uv.z;\n"
    "LRP a.xyz, l.x, mo, a;\n"
    "MUL a.xyz, a, tint;\n"
    "MAD l.w, uv.w, -0.3, 1.0;\n"
    "MUL a.xyz, a, l.w;\n"
    "DP3_SAT l.y, p, sun;\n"
    FP_SHADE4
    "MUL l.y, l.y, l.z;\n"
    "DP3 h.x, hv, hv;\n"
    "RSQ h.x, h.x;\n"
    "MUL h.xyz, hv, h.x;\n"
    "DP3_SAT h.w, p, h;\n"
    "POW h.w, h.w, ex.x;\n"
    "MUL h.w, h.w, uv.w;\n"
    "MUL h.w, h.w, l.z;\n"
    "MAD l.w, p.y, 0.5, 0.5;\n"
    "LRP c.xyz, l.w, sky, gnd;\n"
    "MAD c.xyz, c, tint.w, fill;\n"
    "MAD c.xyz, sunc, l.y, c;\n"
    "MUL a.xyz, a, c;\n"
    "MUL l.x, uv.w, 0.16;\n"
    "MAD a.xyz, sky, l.x, a;\n"
    "MAD a.xyz, sunc, h.w, a;\n"
    "LRP result.color.xyz, nf.w, mist, a;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

static const char fp_solid_lite[] =
    "!!ARBfp1.0\n"
    "ATTRIB tint = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    FP_LIGHT
    "PARAM fill = program.env[18];\n"
    "TEMP a, s0, l, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[3], 2D;\n"
    "MAD_SAT l.x, nf.y, 3.0, -1.0;\n"
    "MUL l.x, l.x, uv.z;\n"
    "LRP a.xyz, l.x, { 0.22, 0.34, 0.09, 1.0 }, a;\n"
    "MUL a.xyz, a, tint;\n"
    "MAD l.w, uv.w, -0.45, 1.0;\n"
    "MUL a.xyz, a, l.w;\n"
    "DP3_SAT l.y, nf, sun;\n"
    FP_SHADE1
    "MUL l.y, l.y, l.z;\n"
    "MAD l.w, nf.y, 0.5, 0.5;\n"
    "LRP c.xyz, l.w, sky, gnd;\n"
    "MAD c.xyz, c, tint.w, fill;\n"
    "MAD c.xyz, sunc, l.y, c;\n"
    "MUL a.xyz, a, c;\n"
    "LRP result.color.xyz, nf.w, mist, a;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

/* leaves, fronds, grass: wrapped light (soft), the shadow, the sun through them towards it (tc3.x), the sky; alpha
 * from the texture */
static const char fp_leaf[] =
    "!!ARBfp1.0\n"
    "ATTRIB tint = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    "ATTRIB tr = fragment.texcoord[3];\n"
    FP_LIGHT FP_TAPS
    "PARAM trc = program.env[10];\n"
    "PARAM fill = program.env[18];\n"
    "TEMP a, n, s0, s1, s2, s3, q, l, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    FP_TAP4("1")
    "DP3 l.x, nf, nf;\n"
    "RSQ l.x, l.x;\n"
    "MUL n.xyz, nf, l.x;\n"
    "DP3 l.y, n, sun;\n"
    "MAD_SAT l.y, l.y, 0.65, 0.35;\n"
    FP_SHADE4
    "MUL l.y, l.y, l.z;\n"
    "MAD l.w, l.z, 0.7, 0.3;\n"
    "MUL l.w, tr.x, l.w;\n"
    "MAD c.x, n.y, 0.5, 0.5;\n"
    "LRP c.xyz, c.x, sky, gnd;\n"
    "MAD c.xyz, c, tint.w, fill;\n"
    "MAD c.xyz, sunc, l.y, c;\n"
    "MAD c.xyz, trc, l.w, c;\n"
    "MUL a.xyz, a, tint;\n"
    "MUL a.xyz, a, c;\n"
    "LRP result.color.xyz, nf.w, mist, a;\n"
    "MOV result.color.w, a.w;\n"
    "END\n";

static const char fp_leaf_lite[] =
    "!!ARBfp1.0\n"
    "ATTRIB tint = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    "ATTRIB tr = fragment.texcoord[3];\n"
    FP_LIGHT
    "PARAM trc = program.env[10];\n"
    "PARAM fill = program.env[18];\n"
    "TEMP a, s0, l, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[1], 2D;\n"
    "DP3 l.y, nf, sun;\n"
    "MAD_SAT l.y, l.y, 0.65, 0.35;\n"
    FP_SHADE1
    "MUL l.y, l.y, l.z;\n"
    "MAD l.w, l.z, 0.7, 0.3;\n"
    "MUL l.w, tr.x, l.w;\n"
    "MAD c.x, nf.y, 0.5, 0.5;\n"
    "LRP c.xyz, c.x, sky, gnd;\n"
    "MAD c.xyz, c, tint.w, fill;\n"
    "MAD c.xyz, sunc, l.y, c;\n"
    "MAD c.xyz, trc, l.w, c;\n"
    "MUL a.xyz, a, tint;\n"
    "MUL a.xyz, a, c;\n"
    "LRP result.color.xyz, nf.w, mist, a;\n"
    "MOV result.color.w, a.w;\n"
    "END\n";

/* the stream, clear and shallow: two ripple maps at different scales (laid flat, drawn out along the flow,
 * scrolling with it) make its normal; Fresnel decides how much it reflects (the sky and the banks, a paraboloid map,
 * by the reflected ray) and how much of the bed shows through; its own tea-brown body thicker where it is deeper
 * (the vertex red: also fading it out at its shores); the sun's glint where the shadow lets it; white water and
 * foam (the vertex alpha); the mist.
 * Premultiplied (blended ONE, ONE_MINUS_SRC_ALPHA): the colour carries its own alpha */
static const char fp_water[] =
    "!!ARBfp1.0\n"
    "ATTRIB foam = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB r1uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB ve = fragment.texcoord[2];\n"
    "ATTRIB r2uv = fragment.texcoord[3];\n"
    FP_LIGHT
    "PARAM body = program.env[9];\n"
    "PARAM ex = { 220.0, 0.0, 0.0, 0.0 };\n"
    "TEMP r1, r2, s0, n, v, r, c, e, l, col;\n"
    "TEX r1, r1uv, texture[0], 2D;\n"
    "TEX r2, r2uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[2], 2D;\n"
    "ADD n, r1, r2;\n"
    "SUB n, n, 1.0;\n"
    "MAD n, n, { 0.14, 0.0, 0.14, 0.0 }, { 0.0, 1.0, 0.0, 0.0 };\n"
    "DP3 e.x, n, n;\n"
    "RSQ e.x, e.x;\n"
    "MUL n.xyz, n, e.x;\n"
    "DP3 e.x, ve, ve;\n"
    "RSQ e.x, e.x;\n"
    "MUL v.xyz, ve, e.x;\n"
    "MAD_SAT r.w, e.x, 12.0, -0.3;\n"
    "MAD r.w, r.w, -0.4, 1.0;\n"
    "DP3_SAT e.y, n, v;\n"
    "MUL e.z, e.y, 2.0;\n"
    "MAD r.xyz, n, e.z, -v;\n"
    "ADD e.w, r.y, 1.0;\n"
    "RCP e.w, e.w;\n"
    "MUL e.w, e.w, 0.5;\n"
    "MAD c.x, r.x, e.w, 0.5;\n"
    "MAD c.y, r.z, e.w, 0.5;\n"
    "TEX c, c, texture[1], 2D;\n"
    "SUB e.x, 1.0, e.y;\n"
    "MUL e.y, e.x, e.x;\n"
    "MUL e.y, e.y, e.y;\n"
    "MUL e.x, e.x, e.y;\n"
    "MAD e.x, e.x, 0.92, 0.06;\n"
    "MUL e.x, e.x, r.w;\n"
    FP_SHADE1
    "DP3_SAT e.z, r, sun;\n"
    "POW e.z, e.z, ex.x;\n"
    "MUL e.z, e.z, l.z;\n"
    "MAD e.w, foam.x, 0.20, 0.04;\n"
    "SUB e.y, 1.0, e.x;\n"
    "MUL e.w, e.w, e.y;\n"
    "MAD l.x, l.z, 0.6, 0.4;\n"
    "MUL col.xyz, body, sunc;\n"
    "MUL col.xyz, col, l.x;\n"
    "MUL col.xyz, col, e.w;\n"
    "MAD col.xyz, c, e.x, col;\n"
    "MAD col.xyz, sunc, e.z, col;\n"
    "ADD col.w, e.x, e.w;\n"
    "MUL e.y, r1.x, r2.z;\n"
    "MUL e.y, e.y, foam.w;\n"
    "MUL_SAT e.y, e.y, 4.0;\n"
    "MAD l.x, l.z, 0.3, 0.7;\n"
    "MUL l.xyz, { 0.88, 0.91, 0.93, 1.0 }, l.x;\n"
    "MOV l.w, 1.0;\n"
    "LRP col, e.y, l, col;\n"
    "MUL l.xyz, mist, col.w;\n"
    "ADD_SAT l.w, foam.x, -0.16;\n"
    "MUL_SAT l.w, l.w, 1.6;\n"
    "MUL col, col, l.w;\n"
    "MUL l.xyz, l, l.w;\n"
    "LRP result.color.xyz, ve.w, l, col;\n"
    "MOV_SAT result.color.w, col.w;\n"
    "END\n";

static const char fp_water_lite[] =
    "!!ARBfp1.0\n"
    "ATTRIB foam = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB r1uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB ve = fragment.texcoord[2];\n"
    FP_LIGHT
    "PARAM body = program.env[9];\n"
    "TEMP r1, n, v, r, c, e, col;\n"
    "TEX r1, r1uv, texture[0], 2D;\n"
    "MAD n, r1, { 0.22, 0.0, 0.22, 0.0 }, { -0.11, 1.0, -0.11, 0.0 };\n"
    "DP3 e.x, ve, ve;\n"
    "RSQ e.x, e.x;\n"
    "MUL v.xyz, ve, e.x;\n"
    "DP3_SAT e.y, n, v;\n"
    "MUL e.z, e.y, 2.0;\n"
    "MAD r.xyz, n, e.z, -v;\n"
    "ADD e.w, r.y, 1.0;\n"
    "RCP e.w, e.w;\n"
    "MUL e.w, e.w, 0.5;\n"
    "MAD c.x, r.x, e.w, 0.5;\n"
    "MAD c.y, r.z, e.w, 0.5;\n"
    "TEX c, c, texture[1], 2D;\n"
    "SUB e.x, 1.0, e.y;\n"
    "MUL e.y, e.x, e.x;\n"
    "MUL e.y, e.y, e.y;\n"
    "MUL e.x, e.x, e.y;\n"
    "MAD e.x, e.x, 0.85, 0.045;\n"
    "MAD e.w, foam.x, 0.30, 0.07;\n"
    "SUB e.y, 1.0, e.x;\n"
    "MUL e.w, e.w, e.y;\n"
    "MUL col.xyz, body, sunc;\n"
    "MUL col.xyz, col, e.w;\n"
    "MAD col.xyz, c, e.x, col;\n"
    "ADD col.w, e.x, e.w;\n"
    "MUL e.y, r1.x, foam.w;\n"
    "MUL_SAT e.y, e.y, 2.0;\n"
    "LRP col, e.y, { 0.62, 0.66, 0.68, 1.0 }, col;\n"
    "ADD_SAT e.z, foam.x, -0.16;\n"
    "MUL_SAT e.z, e.z, 1.6;\n"
    "MUL col, col, e.z;\n"
    "MUL r.xyz, mist, col.w;\n"
    "LRP result.color.xyz, ve.w, r, col;\n"
    "MOV_SAT result.color.w, col.w;\n"
    "END\n";

/* the far land: the forest's roof from above, lit, in the mist */
static const char fp_far[] =
    "!!ARBfp1.0\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    FP_LIGHT
    "TEMP a, b, l, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX b, fragment.texcoord[3], texture[0], 2D;\n"
    "ADD a, a, b;\n"
    "MUL a.xyz, a, fragment.color.primary;\n"
    "LRP a.xyz, fragment.color.primary.w, { 0.40, 0.39, 0.36, 1.0 }, a;\n"
    "DP3_SAT l.y, nf, sun;\n"
    "MAD l.w, nf.y, 0.5, 0.5;\n"
    "LRP c.xyz, l.w, sky, gnd;\n"
    "MAD c.xyz, sunc, l.y, c;\n"
    "MUL a.xyz, a, c;\n"
    "LRP result.color.xyz, nf.w, mist, a;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

/* the far trees' cards: the same, their cut-out's alpha, tinted by their colour */
static const char fp_farcard[] =
    "!!ARBfp1.0\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    FP_LIGHT
    "TEMP a, l, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "DP3 l.y, nf, sun;\n"
    "MAD_SAT l.y, l.y, 0.6, 0.4;\n"
    "MAD l.w, nf.y, 0.5, 0.5;\n"
    "LRP c.xyz, l.w, sky, gnd;\n"
    "MAD c.xyz, sunc, l.y, c;\n"
    "MUL a.xyz, a, c;\n"
    "MUL a.xyz, a, fragment.color.primary;\n"
    "LRP result.color.xyz, nf.w, mist, a;\n"
    "MOV result.color.w, a.w;\n"
    "END\n";

/* the sky: the mist's colour at the horizon (warm towards the sun, as the vertex programs' mist), blue overhead,
 * the sun's glow and disc */
static const char fp_sky[] =
    "!!ARBfp1.0\n"
    "ATTRIB dir = fragment.texcoord[0];\n"
    "PARAM sun = program.env[0];\n"
    "PARAM hz = program.env[11];\n"
    "PARAM hd = program.env[12];\n"
    "PARAM zen = program.env[13];\n"
    "PARAM glow = program.env[14];\n"
    "PARAM disc = program.env[15];\n"
    "TEMP n, t, s, c;\n"
    "DP3 t.x, dir, dir;\n"
    "RSQ t.x, t.x;\n"
    "MUL n.xyz, dir, t.x;\n"
    "MAX t.x, n.y, 0.0001;\n"
    "RSQ t.y, t.x;\n"
    "MUL t.y, t.x, t.y;\n"
    "DP3_SAT s.x, n, sun;\n"
    "MUL s.y, s.x, s.x;\n"
    "MUL s.y, s.y, s.y;\n"
    "MUL s.y, s.y, s.y;\n"
    "MUL s.z, s.x, 0.3;\n"
    "MAD s.z, s.y, 0.7, s.z;\n"
    "MAD c.xyz, hd, s.z, hz;\n"
    "LRP c.xyz, t.y, zen, c;\n"
    "POW s.y, s.x, glow.w;\n"
    "MAD c.xyz, glow, s.y, c;\n"
    "POW s.w, s.x, disc.w;\n"
    "MAD result.color.xyz, disc, s.w, c;\n"
    "MOV result.color.w, 1.0;\n"
    "END\n";

/* the god rays' light: the sun's disc and a tight halo (the occluders drawn black over them): compact, so that what
 * stands in front of the sun cuts clear beams out of the blur */
static const char fp_sunmask[] =
    "!!ARBfp1.0\n"
    "ATTRIB dir = fragment.texcoord[0];\n"
    "PARAM sun = program.env[0];\n"
    "PARAM ex = { 90.0, 2500.0, 0.0, 0.0 };\n"
    "TEMP n, t, s;\n"
    "DP3 t.x, dir, dir;\n"
    "RSQ t.x, t.x;\n"
    "MUL n.xyz, dir, t.x;\n"
    "DP3_SAT s.x, n, sun;\n"
    "POW s.y, s.x, ex.x;\n"
    "POW s.z, s.x, ex.y;\n"
    "MUL s.y, s.y, 0.4;\n"
    "MAD s.y, s.z, 3.0, s.y;\n"
    "MUL result.color, { 1.0, 0.92, 0.75, 1.0 }, s.y;\n"
    "END\n";

/* a radial blur towards the sun: eight samples along the way to it, nearer ones weighing more */
static const char fp_blur[] =
    "!!ARBfp1.0\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "PARAM sp = program.env[16];\n"
    "TEMP d, c1, c2, c3, c4, c5, c6, c7, t0, t1, t2, t3, t4, t5, t6, t7, a;\n"
    "SUB d.xy, sp, uv;\n"
    "MUL d.xy, d, sp.z;\n"
    "ADD c1.xy, uv, d;\n"
    "MAD c2.xy, d, 2.0, uv;\n"
    "MAD c3.xy, d, 3.0, uv;\n"
    "MAD c4.xy, d, 4.0, uv;\n"
    "MAD c5.xy, d, 5.0, uv;\n"
    "MAD c6.xy, d, 6.0, uv;\n"
    "MAD c7.xy, d, 7.0, uv;\n"
    "TEX t0, uv, texture[0], 2D;\n"
    "TEX t1, c1, texture[0], 2D;\n"
    "TEX t2, c2, texture[0], 2D;\n"
    "TEX t3, c3, texture[0], 2D;\n"
    "TEX t4, c4, texture[0], 2D;\n"
    "TEX t5, c5, texture[0], 2D;\n"
    "TEX t6, c6, texture[0], 2D;\n"
    "TEX t7, c7, texture[0], 2D;\n"
    "MUL a, t0, 0.17;\n"
    "MAD a, t1, 0.155, a;\n"
    "MAD a, t2, 0.14, a;\n"
    "MAD a, t3, 0.125, a;\n"
    "MAD a, t4, 0.11, a;\n"
    "MAD a, t5, 0.095, a;\n"
    "MAD a, t6, 0.085, a;\n"
    "MAD a, t7, 0.075, a;\n"
    "MOV result.color, a;\n"
    "END\n";

static const char fp_comp[] =
    "!!ARBfp1.0\n"
    "PARAM tint = program.env[17];\n"
    "TEMP a;\n"
    "TEX a, fragment.texcoord[0], texture[0], 2D;\n"
    "MUL result.color, a, tint;\n"
    "END\n";

/* a mote: its soft dot, lit only where the sun reaches it */
static const char fp_mote[] =
    "!!ARBfp1.0\n"
    "ATTRIB c = fragment.color.primary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "PARAM sk = program.env[8];\n"
    "TEMP a, s0, l;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[1], 2D;\n"
    "MAD l.x, sc.z, -sk.x, sk.y;\n"
    "MAD_SAT l.z, s0.x, sk.x, l.x;\n"
    "MUL a, c, a.w;\n"
    "MUL result.color, a, l.z;\n"
    "END\n";

/* a light shaft's slice: its light where the sun reaches (none outside the shadow map), four samples three times
 * as far apart as the surfaces' and compared more softly: the beams' edges blurred, not stepped */
static const char fp_shaft[] =
    "!!ARBfp1.0\n"
    "ATTRIB c = fragment.color.primary;\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "PARAM sk = program.env[8];\n"
    FP_TAPS
    "TEMP s0, s1, s2, s3, q, l;\n"
    "MAD s0, o0, 1.6, sc;\n"
    "MAD s1, o1, 1.6, sc;\n"
    "MAD s2, o2, 1.6, sc;\n"
    "MAD s3, o3, 1.6, sc;\n"
    "TEX s0, s0, texture[0], 2D;\n"
    "TEX s1, s1, texture[0], 2D;\n"
    "TEX s2, s2, texture[0], 2D;\n"
    "TEX s3, s3, texture[0], 2D;\n"
    "MOV q.x, s0.x;\n"
    "MOV q.y, s1.x;\n"
    "MOV q.z, s2.x;\n"
    "MOV q.w, s3.x;\n"
    "MUL l.y, sk.x, 0.6;\n"
    "MAD l.x, sc.z, -l.y, sk.y;\n"
    "MAD_SAT q, q, l.y, l.x;\n"
    "DP4 l.z, q, sk.z;\n"
    "MUL l.z, l.z, sc.w;\n"
    "MUL result.color, c, l.z;\n"
    "END\n";

/* spray: its soft dot, white, brighter where the sun reaches it */
static const char fp_spray[] =
    "!!ARBfp1.0\n"
    "ATTRIB c = fragment.color.primary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "PARAM sk = program.env[8];\n"
    "TEMP a, s0, l;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[1], 2D;\n"
    "MAD l.x, sc.z, -sk.x, sk.y;\n"
    "MAD_SAT l.z, s0.x, sk.x, l.x;\n"
    "MAD l.z, l.z, 0.8, 0.5;\n"
    "MUL a, c, a.w;\n"
    "MUL result.color, a, l.z;\n"
    "END\n";

/* a fall's sheet: its streaks' alpha by the vertex's, white water lit by the sky, the sun through it where the
 * shadow lets it, the mist; premultiplied */
static const char fp_fall[] =
    "!!ARBfp1.0\n"
    "ATTRIB w = fragment.color.primary;\n"
    "ATTRIB mist = fragment.color.secondary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "ATTRIB nf = fragment.texcoord[2];\n"
    "ATTRIB tr = fragment.texcoord[3];\n"
    FP_LIGHT
    "PARAM fill = program.env[18];\n"
    "TEMP a, s0, l, c;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[1], 2D;\n"
    FP_SHADE1
    "MAD c.xyz, sky, 0.95, fill;\n"
    "MUL l.w, tr.x, l.z;\n"
    "MUL l.w, l.w, 0.6;\n"
    "MAD c.xyz, sunc, l.w, c;\n"
    "MUL c.xyz, c, a;\n"
    "LRP c.xyz, nf.w, mist, c;\n"
    "MUL c.w, a.w, w.w;\n"
    "MUL result.color.xyz, c, c.w;\n"
    "MOV result.color.w, c.w;\n"
    "END\n";

/* a mist bank: its billow's alpha, its colour lit by the sun where the shadow lets it; premultiplied */
static const char fp_mist[] =
    "!!ARBfp1.0\n"
    "ATTRIB c = fragment.color.primary;\n"
    "ATTRIB uv = fragment.texcoord[0];\n"
    "ATTRIB sc = fragment.texcoord[1];\n"
    "PARAM sk = program.env[8];\n"
    "TEMP a, s0, l;\n"
    "TEX a, uv, texture[0], 2D;\n"
    "TEX s0, sc, texture[1], 2D;\n"
    "MAD l.x, sc.z, -sk.x, sk.y;\n"
    "MAD_SAT l.z, s0.x, sk.x, l.x;\n"
    "LRP l.z, sc.w, l.z, 1.0;\n"
    "MUL a.w, a.w, c.w;\n"
    "MUL l.z, l.z, c.w;\n"
    "MUL a.xyz, c, 0.8;\n"
    "MAD a.xyz, { 0.62, 0.48, 0.28, 0.0 }, l.z, a;\n"
    "MUL result.color.xyz, a, a.w;\n"
    "MOV result.color.w, a.w;\n"
    "END\n";

static const char *const vps[GF_VP_COUNT] = { vp_ground, vp_solid, vp_bark, vp_leaf, vp_grass, vp_water, vp_far,
                                              vp_sky, vp_depth, vp_depth_inst, vp_post, vp_mote, vp_card,
                                              vp_card_depth, vp_shaft, vp_spray, vp_sleaf, vp_fall, vp_mist };
static const char *const vp_names[GF_VP_COUNT] = { "vp_ground", "vp_solid", "vp_bark", "vp_leaf", "vp_grass",
                                                   "vp_water", "vp_far", "vp_sky", "vp_depth", "vp_depth_inst",
                                                   "vp_post", "vp_mote", "vp_card", "vp_card_depth", "vp_shaft",
                                                   "vp_spray", "vp_sleaf", "vp_fall", "vp_mist" };
static const char *const fps[GF_FP_COUNT][2] = {
    { fp_ground, fp_ground_lite }, { fp_solid, fp_solid_lite }, { fp_leaf, fp_leaf_lite }, { fp_water, fp_water_lite },
    { fp_far, NULL }, { fp_farcard, NULL }, { fp_sky, NULL }, { fp_sunmask, NULL }, { fp_blur, NULL },
    { fp_comp, NULL }, { fp_mote, NULL }, { fp_shaft, NULL }, { fp_spray, NULL }, { fp_fall, NULL }, { fp_mist, NULL } };
static const char *const fp_names[GF_FP_COUNT] = { "fp_ground", "fp_solid", "fp_leaf", "fp_water", "fp_far",
                                                   "fp_farcard", "fp_sky", "fp_sunmask", "fp_blur", "fp_comp",
                                                   "fp_mote", "fp_shaft", "fp_spray", "fp_fall", "fp_mist" };

const char *gf_vp_text(int v) { return v >= 0 && v < GF_VP_COUNT ? vps[v] : NULL; }
const char *gf_vp_name(int v) { return v >= 0 && v < GF_VP_COUNT ? vp_names[v] : "?"; }
const char *gf_fp_name(int f) { return f >= 0 && f < GF_FP_COUNT ? fp_names[f] : "?"; }

const char *gf_fp_text(int f, int lite)
{
    if (f < 0 || f >= GF_FP_COUNT)
        return NULL;
    return lite && fps[f][1] ? fps[f][1] : fps[f][0];
}
