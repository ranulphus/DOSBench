/* gharb.h - GHARB, "Harbour": GLBENCH's DX7-tier game test (docs/tests.md). What its content generator
 * (tools/gen/harbgen.c, on the host) and the test (t_harb.c) share: the harbour's plan, the light, and the layout of
 * the pack the generator writes (GHARB.PAK, dgk's DGKP format, little-endian, used in place).
 *
 * World coordinates: metres, x east, y up, z south (GL's); the sea at y 0. The basin: the town's quay along its
 * north side (its edge at z HB_NQUAY_Z), the container terminal's quay down its east side (x HB_EQUAY_X), the
 * breakwater round its south-west with the lighthouse on its head; the mouth between the lighthouse and the
 * terminal's south-west corner opens to the south-east. The town climbs the hill north of the quay in terraces. */
#ifndef GHARB_H
#define GHARB_H
#include <stdint.h>

#define HB_PACK         "GHARB.PAK"
#define HB_VERSION      3
#define HB_FRAMES       950             /* the story: 38 s at 25 frames a second */
#define HB_FPS          25.0f

/* ---- The plan ------------------------------------------------------------------------------------------- */
#define HB_QUAY_Y       2.4f            /* the quays' and the terminal's top */
#define HB_NQUAY_Z      (-40.0f)        /* the town quay's edge (north side of the basin), x from HB_NQUAY_X0 */
#define HB_NQUAY_X0     (-205.0f)
#define HB_EQUAY_X      80.0f           /* the terminal's quay edge (east side), z from HB_NQUAY_Z to HB_EQUAY_Z1 */
#define HB_EQUAY_Z1     95.0f
#define HB_LIGHT_X      38.0f           /* the lighthouse, on the breakwater's head */
#define HB_LIGHT_Z      172.0f
#define HB_LIGHT_H      21.0f           /* its lantern's middle over the breakwater */
#define HB_BW_Y         4.2f            /* the breakwater's walk */
/* The cranes: three ship-to-shore gantries on rails along the terminal's quay, their booms out over the basin. */
#define HB_CRANES       3
#define HB_CRANE_SEA_X  83.0f           /* the seaward legs' rail */
#define HB_CRANE_LAND_X 113.0f          /* the landward legs' rail */
#define HB_CRANE_BOOM_Y 44.0f           /* the boom's underside */
#define HB_CRANE_TIP_X  22.0f           /* the boom's tip, over the water */
#define HB_CRANE_BACK_X 140.0f          /* the back-reach's end */
static const float hb_crane_z[HB_CRANES] = { -2.0f, 36.0f, 74.0f };
/* The container ship alongside the terminal: its middle, heading north (bow to -z). */
#define HB_SHIP_X       66.5f
#define HB_SHIP_Z       28.0f
/* The fishing boats moored along the town quay (alongside, bows east), and the sailing boats at the pontoon. */
#define HB_FISH         6
static const float hb_fish_x[HB_FISH] = { -66.0f, -48.0f, -30.0f, 5.0f, 24.0f, 43.0f };
#define HB_FISH_Z       (-34.6f)
#define HB_PONTOON_X    (-178.0f)       /* the pontoon: south from the quay at this x */
#define HB_SAIL_MOORED  3

/* ---- The light (a bright morning: the sun 35 degrees up in the east-south-east, a clear blue sky) --------- */
#define HB_SUN_X        0.7568f         /* towards the sun: azimuth 112.5 degrees, 35 up */
#define HB_SUN_Y        0.5736f
#define HB_SUN_Z        0.3135f
/* What the baker gives a surface (lightmaps, vertex colours: at most 1): the sky's AMBIENT times what it sees of
 * the sky, plus SUN times its facing where the sun reaches it. GL's lights give the boats the same (t_harb.c). */
#define HB_AMB_R        0.46f
#define HB_AMB_G        0.51f
#define HB_AMB_B        0.62f
#define HB_SUN_R        0.66f
#define HB_SUN_G        0.60f
#define HB_SUN_B        0.47f

/* ---- The pack ------------------------------------------------------------------------------------------- */
#define HB_FOURCC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define HB_SEC_HEAD     HB_FOURCC('H', 'B', 'H', 'D')   /* hb_head */
#define HB_SEC_CELLS    HB_FOURCC('H', 'B', 'C', 'E')   /* hb_cell[ncells] */
#define HB_SEC_BATCHES  HB_FOURCC('H', 'B', 'B', 'A')   /* hb_batch[nbatches] */
#define HB_SEC_VERTS    HB_FOURCC('H', 'B', 'V', 'X')   /* hb_vtx[nverts] */
#define HB_SEC_INDICES  HB_FOURCC('H', 'B', 'I', 'X')   /* uint16_t[nindices], each batch's from its first vertex */
#define HB_SEC_TEXTURES HB_FOURCC('H', 'B', 'T', 'X')   /* hb_tex[ntex], then their levels */
#define HB_SEC_CUBE     HB_FOURCC('H', 'B', 'C', 'U')   /* the reflection: 6 faces of HB_CUBE x HB_CUBE RGB */
#define HB_SEC_MODELS   HB_FOURCC('H', 'B', 'M', 'O')   /* hb_model[HB_MODELS] */
#define HB_SEC_SHORE    HB_FOURCC('H', 'B', 'S', 'H')   /* hb_shore[]: the walls the water meets */

/* A vertex, as GLBENCH's r_vtx (rmesh.h): 44 bytes. In the dot3 batches the colour is the sun's way in the
 * surface's tangent space (128 + 127 x the component: x along uv0's u, y along its v, z out of the surface), scaled
 * so that a flat texel's dot product is a half (t_harb.c doubles it); in the boats' models the alpha is the gloss. */
typedef struct hb_vtx {
    float pos[3], nrm[3];
    uint8_t rgba[4];
    float uv0[2], uv1[2];
} hb_vtx;

/* The textures. Base textures as DXT1 (opaque) or DXT5 (with alpha), every mipmap level; the normal maps, the
 * sparkle's threshold and the lightmap pages as RGB (S3TC's blocks would break a normal map's dot products and a
 * lightmap's gradients). The lightmap pages follow HB_T_COUNT (hb_head.first_page on). */
enum {
    HB_T_ASHLAR, HB_T_RUBBLE, HB_T_CONTAINER,               /* the dot3 materials' base textures */
    HB_T_PAVING, HB_T_ASPHALT, HB_T_GRASS, HB_T_FACADE, HB_T_ROOF, HB_T_SHED,
    HB_T_PROPS,                 /* the props atlas: the boats, cranes, trees, gulls (DXT5) */
    HB_T_CLOUD, HB_T_GLOW,
    HB_N_ASHLAR, HB_N_RUBBLE, HB_N_CORR, HB_N_WATER,        /* normal maps */
    HB_T_SPARK,                 /* the sparkle's threshold: grey noise */
    HB_T_SPHERE,                /* the boats' reflection as a sphere map (no cube maps: the Quadro2) */
    HB_T_HEMI,                  /* the water's reflection without cube maps: the sky's hemisphere (below) */
    HB_T_FOAM,                  /* foam along the walls and the hulls (DXT5) */
    HB_T_MACRO,                 /* the far land's broad colour over its detail, at HB_MAC_* (times two on unit 1) */
    HB_T_LAND,                  /* the far land's detail: fine grain only (the macro has the rest) */
    HB_T_COUNT
};
enum { HB_FMT_DXT1, HB_FMT_DXT5, HB_FMT_RGB };
enum { HB_IMG_MIPMAP = 1, HB_IMG_CLAMP = 2, HB_IMG_CUTOUT = 4 };
typedef struct hb_tex {
    uint16_t w, h;
    uint8_t format;             /* HB_FMT_* */
    uint8_t levels;             /* mipmap levels stored, level 0 first, each after the last */
    uint8_t flags;              /* HB_IMG_* */
    uint8_t pad;
    uint32_t offset, size;      /* its levels' bytes, from the section's start */
} hb_tex;
#define HB_CUBE         256
/* The hemisphere map: the world's directions d round the up axis as a paraboloid's, s = d.x / (1 + d.y) and
 * t = d.z / (1 + d.y), the square's edge at HB_HEMI_R (a little below the horizon); the texture's (0.5 + 0.5 s /
 * HB_HEMI_R, 0.5 + 0.5 t / HB_HEMI_R). */
#define HB_HEMI         512
#define HB_HEMI_R       1.12f
/* The macro texture's square of the land (the far land's uv1: (x - X0) / (X1 - X0), (z - Z0) / (Z1 - Z0)). */
#define HB_MAC_X0       (-900.0f)
#define HB_MAC_X1       700.0f
#define HB_MAC_Z0       (-1100.0f)
#define HB_MAC_Z1       300.0f

/* What a batch is drawn with.
 *   bumped (dot3)    unit 0 the normal map DOT3_RGB with the colour (the sun's way), unit 1 the base texture times
 *                    two, then the cell's lightmap: a third unit where offered, else a pass GL_DST_COLOR x GL_ZERO
 *   lightmapped      the base texture over the colour (a tint) on unit 0, the cell's lightmap page on unit 1
 *   vertex-lit       the base texture over baked colours; the props alpha-tested (cut-outs)
 *   sky              the dome's colours, no depth; the clouds alpha blended */
enum {
    HB_M_ASHLAR, HB_M_RUBBLE, HB_M_CONTAINER,               /* bumped */
    HB_M_PAVING, HB_M_ASPHALT, HB_M_GRASS, HB_M_FACADE, HB_M_ROOF, HB_M_SHED,       /* lightmapped */
    HB_M_PROPS,                 /* vertex-lit, HB_T_PROPS, cut-outs */
    HB_M_FAR,                   /* vertex-lit, HB_T_GRASS: the land past the town */
    HB_M_SKY,                   /* the dome: colours only */
    HB_M_CLOUDS,                /* HB_T_CLOUD, alpha blended */
    HB_M_FOAM,                  /* foam where the water meets the walls: HB_T_FOAM, alpha blended, over the water */
    HB_M_COUNT
};
#define HB_M_BUMP_LAST  HB_M_CONTAINER
#define HB_M_LIT_LAST   HB_M_SHED
enum { HB_LOD_ALL, HB_LOD_NEAR, HB_LOD_FAR };

typedef struct hb_head {
    uint32_t version;
    uint32_t ncells, nbatches, nverts, nindices, ntex, first_page;
    uint32_t sky_cell;
    float fog_rgb[3];           /* the haze: the sky's colour at the horizon */
    float fog_start, fog_end;
    float sea_rgb[3];           /* the sea's own colour, near and (deeper) far */
    float sea_far_rgb[3];
    uint32_t reserved[8];
} hb_head;

/* A cell: what the frustum culls. Its batches are consecutive; page is its lightmap (-1: none). */
typedef struct hb_cell {
    float min[3], max[3];
    int16_t page;
    uint16_t nbatch;
    uint32_t first_batch;
} hb_cell;

typedef struct hb_batch {
    uint8_t material;           /* HB_M_* */
    uint8_t lod;                /* HB_LOD_* */
    uint16_t pad;
    uint32_t first_vertex, nverts, first_index, nindices;
} hb_batch;

/* The models the test places each frame (lit by GL's lights, the boats' paint glossy): vertices in the model's
 * frame (x forward, y up, z to the right), the colour's alpha its gloss; the props atlas's alpha cuts out (rails).
 * Vertices and indices in HBVX and HBIX. HB_MOD_SAIL is a sloop under sail, HB_MOD_SLOOP one moored, its sail
 * furled. */
enum {
    HB_MOD_FERRY, HB_MOD_TUG, HB_MOD_FISH0, HB_MOD_FISH1, HB_MOD_FISH2, HB_MOD_SAIL, HB_MOD_SHIP, HB_MOD_CARGO,
    HB_MOD_TROLLEY, HB_MOD_STRADDLE, HB_MOD_BUOY_R, HB_MOD_BUOY_G, HB_MOD_SLOOP,
    HB_MOD_COUNT,               /* then each one's far model (its level of detail from lod_dist on) */
    HB_MODELS = 2 * HB_MOD_COUNT
};
#define HB_MOD_FAR(m)   (HB_MOD_COUNT + (m))
typedef struct hb_model {
    uint32_t first_vertex, nverts, first_index, nindices;
    float radius;               /* about its origin: for culling */
    float half_len;             /* forward of its origin */
    float draft;                /* its keel under the water (the origin's depth afloat) */
    /* its waterline, for the foam and the darker water round it: half its length and its beam, its middle's x, the
     * transom's share of the beam (a buoy: wl_half_beam its radius, wl_half_len 0); wl_half_beam 0: not afloat */
    float wl_half_len, wl_half_beam, wl_mid, wl_transom;
    float wl_top;               /* its sides' height over the water (their reflection's) */
    uint32_t wl_rgb;            /* their colour as the water mirrors it, lit (0xRRGGBB) */
    float lod_dist;             /* HB_MOD_FAR(it) drawn from this far on (0: it alone, its far model empty) */
    /* its hull's plan at its widest (the near model's hull, the flare and the bulb in it, its fenders not): from x
     * plan[0] to plan[1], plan[2] either side; plan[2] 0: none (the clearance check, GHARB_CLEAR) */
    float plan[3];
} hb_model;

/* A wall the water meets (the quays, the breakwater, the lighthouse's head): the test darkens the water where the
 * wall's reflection lies, from its foot toward the eye as far as the mirror puts the wall's top. */
typedef struct hb_shore {
    float a[2], b[2];           /* its foot at the water, x and z, a to b */
    float out[2];               /* the way into the water */
    float top;                  /* its top over the water */
    uint32_t rgb;               /* its face as the water mirrors it, lit (0xRRGGBB) */
} hb_shore;

/* The props atlas's gull frames (u0 v0 u1 v1): three wing beats. */
#define HB_GULL_U0      0.625f
#define HB_GULL_V0      0.875f
#define HB_GULL_W       0.125f
#define HB_GULL_H       0.125f

#endif
