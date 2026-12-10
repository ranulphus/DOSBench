/* gtown.h - GTOWN, "Toy Town": GLBENCH's DX6-tier game test (docs/tests.md). What its content generator
 * (tools/gen/towngen.c, on the host) and the test (t_town.c) share: the town's plan, the light, and the layout
 * of the pack the generator writes (GTOWN.PAK, dgk's DGKP format, little-endian, used in place).
 *
 * World coordinates: metres, x east, y up, z south (GL's), the town's middle at the origin. The streets run on a
 * grid of centre lines at x, z = +-26 and +-78 (GT_PITCH apart): the outer ones a ring road, the middle block a
 * cobbled square, the church north of it. Cars keep to the right. Past the ring road: a strip of fields to
 * GT_EDGE, then eight squares of farmland (GT_EDGE to GT_LAND each way: fields, hedgerows, a river, farms, a
 * windmill, woods on rolling hills), then hazy land to the horizon. */
#ifndef GTOWN_H
#define GTOWN_H
#include <math.h>
#include <stdint.h>

#define GT_PACK         "GTOWN.PAK"
#define GT_VERSION      2
#define GT_FRAMES       875             /* the story: 35 s at 25 frames a second */
#define GT_FPS          25.0f

/* ---- The plan ------------------------------------------------------------------------------------------- */
#define GT_PITCH        52.0f           /* street centre lines at +-GT_PITCH/2 and +-3 GT_PITCH/2 */
#define GT_ROAD_HALF    3.5f            /* the carriageway's half width: two lanes */
#define GT_LANE         1.75f           /* a lane's middle from the centre line */
#define GT_STREET_HALF  6.0f            /* centre line to the property line: the carriageway and a pavement */
#define GT_KERB         0.12f           /* pavements, blocks and the square stand this high over the road */
#define GT_TOWN_HALF    78.0f           /* the ring road's centre line */
#define GT_EDGE         133.3333f       /* the strips round the ring road reach this far; the farmland 3 x as far */
#define GT_LAND         400.0f

/* ---- The light (dusk: an orange sun 8 degrees up in the west-south-west, a lavender-blue sky) ------------ */
#define GT_SUN_X        (-0.9146f)      /* towards the sun */
#define GT_SUN_Y        0.1392f
#define GT_SUN_Z        0.3796f
/* What the baker gives a surface (the lightmaps' and the props' vertex colours): the sky's AMBIENT times what it
 * sees of the sky, plus SUN times its facing (gt_facing) where the sun reaches it, the lamps' and windows' warm
 * light on top; then gt_fit (at most 1, its hue kept). The vehicles, trees and people are lit the same way as
 * they move (t_town.c). */
#define GT_AMB_R        0.66f
#define GT_AMB_G        0.64f
#define GT_AMB_B        0.84f
#define GT_SUN_R        0.92f
#define GT_SUN_G        0.56f
#define GT_SUN_B        0.16f

/* How much of the sun a surface facing it at cosine c takes: soft at the terminator, a strong share even at a
 * glancing angle (the ground at 8 degrees), so that shadows read. */
static inline float gt_facing(float c)
{
    float k = (c + 0.08f) / 0.30f, w = c > 0 ? c : 0;
    k = k < 0 ? 0 : k > 1 ? 1 : k;
    return k * (0.52f + 0.48f * w);
}

/* Light over 1 scaled down whole: a sunlit wall stays orange instead of clipping to yellow-white. */
static inline void gt_fit(float *rgb)
{
    float m = rgb[0] > rgb[1] ? rgb[0] : rgb[1];
    m = m > rgb[2] ? m : rgb[2];
    if (m > 1.0f) {
        rgb[0] /= m;
        rgb[1] /= m;
        rgb[2] /= m;
    }
    rgb[0] = rgb[0] < 0 ? 0 : rgb[0];
    rgb[1] = rgb[1] < 0 ? 0 : rgb[1];
    rgb[2] = rgb[2] < 0 ? 0 : rgb[2];
}

/* The sky at the horizon, round it: toward 1 under the sun, 0 opposite. The haze (fog) takes this colour in the
 * direction of what it hazes, so the land fades into the sky behind it. */
static inline void gt_horizon(float toward, float *rgb)
{
    float t = toward * toward;
    rgb[0] = 0.90f + (1.00f - 0.90f) * t;
    rgb[1] = 0.70f + (0.78f - 0.70f) * t;
    rgb[2] = 0.74f + (0.56f - 0.74f) * t;
}

/* toward for a direction (x, z) along the ground */
static inline float gt_toward(float x, float z)
{
    float l = sqrtf((x * x + z * z) * (GT_SUN_X * GT_SUN_X + GT_SUN_Z * GT_SUN_Z));
    return l > 1e-6f ? 0.5f + 0.5f * (x * GT_SUN_X + z * GT_SUN_Z) / l : 0.5f;
}

/* ---- The pack ------------------------------------------------------------------------------------------- */
#define GT_FOURCC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define GT_SEC_HEAD     GT_FOURCC('G', 'T', 'H', 'D')   /* gt_head */
#define GT_SEC_CELLS    GT_FOURCC('G', 'T', 'C', 'E')   /* gt_cell[ncells] */
#define GT_SEC_BATCHES  GT_FOURCC('G', 'T', 'B', 'A')   /* gt_batch[nbatches] */
#define GT_SEC_VERTS    GT_FOURCC('G', 'T', 'V', 'X')   /* gt_vtx[nverts] */
#define GT_SEC_INDICES  GT_FOURCC('G', 'T', 'I', 'X')   /* uint16_t[nindices], each batch's from its first vertex */
#define GT_SEC_IMAGES   GT_FOURCC('G', 'T', 'I', 'M')   /* gt_image[nimages], then their texels */
#define GT_SEC_LAMPS    GT_FOURCC('G', 'T', 'L', 'A')   /* gt_lamp[nlamps] */
#define GT_SEC_MODELS   GT_FOURCC('G', 'T', 'M', 'O')   /* gt_model[GT_MODELS] */
#define GT_SEC_SUNVIS   GT_FOURCC('G', 'T', 'S', 'V')   /* uint8_t[GT_SV_N][GT_SV_N]: the sun on the ground */
#define GT_SEC_INSTS    GT_FOURCC('G', 'T', 'I', 'N')   /* gt_inst[ninsts]: trees and people, drawn by distance */
#define GT_SEC_SPRITES  GT_FOURCC('G', 'T', 'S', 'P')   /* gt_sprite[GT_SPRITES]: their billboards in the props atlas */

/* A vertex, as GLBENCH's r_vtx (rmesh.h): 44 bytes. */
typedef struct gt_vtx {
    float pos[3], nrm[3];
    uint8_t rgba[4];
    float uv0[2], uv1[2];
} gt_vtx;

/* The images: each texture's texels, RGB or RGBA, rows top first. The base textures first (GT_T_*), then the
 * lightmap pages (gt_head.first_page on). */
enum {
    GT_T_GRASS, GT_T_ROAD, GT_T_PAVE, GT_T_COBBLE, GT_T_HOUSE, GT_T_CIVIC, GT_T_ROOF, GT_T_PROPS,
    GT_T_GLOW, GT_T_BLOB, GT_T_CLOUD, GT_T_ROSE, GT_T_FIELD, GT_T_VEHICLE, GT_T_COUNT
};
enum { GT_IMG_MIPMAP = 1, GT_IMG_CUTOUT = 2, GT_IMG_CLAMP = 4 };
typedef struct gt_image {
    uint16_t w, h;
    uint8_t bpp;                /* 3 RGB, 4 RGBA */
    uint8_t flags;              /* GT_IMG_* */
    uint16_t pad;
    uint32_t offset;            /* its texels from the section's start */
} gt_image;

/* What a batch is drawn with. Lightmapped: the base texture on unit 0 and the cell's lightmap page on unit 1,
 * both modulated, over the vertex colour (a tint). The fields' pages hold their colours as well as their light
 * (GT_T_FIELD a pale detail over them). Vertex-lit: the base texture alone, the light in the colours. The sky's:
 * drawn round the eye, no depth, no fog. */
enum {
    GT_M_GRASS, GT_M_ROAD, GT_M_PAVE, GT_M_COBBLE, GT_M_HOUSE, GT_M_CIVIC, GT_M_ROOF, GT_M_ROSE,
    GT_M_FIELD,                 /* lightmapped: the farmland, its colours in the page */
    GT_M_PROPS,                 /* vertex-lit, GT_T_PROPS (cut-out alpha: fences, bicycles) */
    GT_M_FAR,                   /* vertex-lit, GT_T_FIELD: the hazy land past the farmland */
    GT_M_SKY,                   /* the sky dome and the far hills: colours only */
    GT_M_CLOUDS,                /* GT_T_CLOUD, alpha blended */
    GT_M_COUNT
};
#define GT_M_LIT_LAST GT_M_FIELD
enum { GT_LOD_ALL, GT_LOD_NEAR, GT_LOD_FAR };

typedef struct gt_head {
    uint32_t version;
    uint32_t ncells, nbatches, nverts, nindices, nimages, first_page, nlamps;
    float fog_rgb[3];           /* the haze at its warmest (towards the sun); t_town.c takes gt_horizon's */
    float sun_px[3];            /* the sun's direction for the sprites (GT_SUN_*) */
    uint32_t sky_cell, nsky;    /* the sky's cells (sectors round the eye: the dome and far hills, the clouds) */
    uint32_t ninsts;
    float mill[4];              /* the windmill's sails' hub (x, y, z) and the way it faces (radians about y) */
    uint32_t reserved[4];
} gt_head;

/* A cell: what the frustum culls. Its batches are consecutive; page is its lightmap (-1: none). */
typedef struct gt_cell {
    float min[3], max[3];
    int16_t page;
    uint16_t nbatch;
    uint32_t first_batch;
} gt_cell;

typedef struct gt_batch {
    uint8_t material;           /* GT_M_* */
    uint8_t lod;                /* GT_LOD_* */
    uint16_t pad;
    uint32_t first_vertex, nverts, first_index, nindices;
} gt_batch;

/* A street lamp's light: where its glow is drawn, and the ground under it (its pool). */
typedef struct gt_lamp {
    float pos[3];
    uint8_t rgba[4];
    float ground;
} gt_lamp;

/* The models, built each frame on the CPU where they are (vertices in the model's frame: x forward, y up, z to
 * the right; colours unlit; alpha 1 where the paint goes, 2 a lamp's own colour, 3 the second paint (a person's
 * hair), else as it is). The vehicles: a body and one wheel (its axle along z, centred), placed at each of nwheels
 * positions (the first two steer), radius wr; lamps at head[2] (forward) and tail[2]. Trees and people: a unit
 * model, scaled. Vertices and indices in GTVX and GTIX. */
enum {
    GT_MOD_CAR, GT_MOD_CAR_FAR, GT_MOD_BUS, GT_MOD_BUS_FAR, GT_MOD_VAN, GT_MOD_VAN_FAR, GT_MOD_TRUCK,
    GT_MOD_TRUCK_FAR, GT_MOD_WHEEL, GT_MOD_WHEEL_FAR,
    GT_MOD_LOLLY, GT_MOD_LOLLY_MID, GT_MOD_CONE, GT_MOD_CONE_MID, GT_MOD_OAK, GT_MOD_OAK_MID,
    GT_MOD_PERSON, GT_MOD_PERSON_MID, GT_MOD_SAILS, GT_MODELS
};
typedef struct gt_model {
    uint32_t first_vertex, nverts, first_index, nindices;
    uint32_t nwheels;
    float wheel[4][3], wr;
    float head[2][3], tail[2][3];
    float half_len, half_wid;
} gt_model;

/* Trees and people, each drawn by its distance: its model near, a plainer one further, a billboard far (the
 * countryside's trees always a billboard). Lit as the vehicles are, by the sun and sky the baker found at its
 * crown (sun, sky: 0..255). */
enum { GT_IN_LOLLY, GT_IN_CONE, GT_IN_OAK, GT_IN_PERSON, GT_IN_KINDS };
enum { GT_INF_FAR = 1 };
typedef struct gt_inst {
    float pos[3];               /* its foot */
    float size;                 /* its scale */
    float yaw;                  /* a person's facing */
    uint8_t kind, sun, sky, flags;
    uint8_t rgb[4];             /* a crown's green, a person's clothes */
    uint8_t rgb2[4];            /* a person's hair */
} gt_inst;

/* A billboard: its rectangle in the props atlas (u0 v0 u1 v1), its size at scale 1 (half width, height) and the
 * foot's place up it (0 the bottom edge). */
enum { GT_SPR_LOLLY, GT_SPR_CONE, GT_SPR_OAK, GT_SPR_PERSON, GT_SPRITES };
typedef struct gt_sprite {
    float uv[4];
    float half_w, h, foot;
} gt_sprite;

/* The sun on the ground for the cars (0 shadow to 255 sun), a grid of GT_SV_N squared over the inner town. */
#define GT_SV_N         256
#define GT_SV_HALF      96.0f

#endif
