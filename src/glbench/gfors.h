/* gfors.h - GFORS, "Forest": GLBENCH's DX9-tier game test (docs/tests.md). What its content generator
 * (tools/gen/forestgen.c, on the host) and the test (t_forest.c) share: the valley's plan, the light, the mist, and
 * the layout of the pack the generator writes (GFORS.PAK, dgk's DGKP format, little-endian, used in place).
 *
 * World coordinates: metres, x east, y up, z south (GL's). A valley runs east to west with a stream down its floor
 * (gf_stream_z, gf_floor_y), wooded slopes either side; the detailed land is x in +-GF_HALF_X, z in +-GF_HALF_Z in
 * chunks of GF_CHUNK, the far land round it out to GF_FAR. The sun is low in the east by south, up the valley. */
#ifndef GFORS_H
#define GFORS_H
#include <math.h>
#include <stdint.h>

#define GF_PACK         "GFORS.PAK"
#define GF_VERSION      3
#define GF_FRAMES       1000            /* the story: 40 s at 25 frames a second */
#define GF_FPS          25.0f

/* ---- The plan ------------------------------------------------------------------------------------------- */
#define GF_HALF_X       200.0f
#define GF_HALF_Z       160.0f
#define GF_CHUNK        40.0f           /* the detailed land's chunks: 10 x 8 */
#define GF_CX           10
#define GF_CZ           8
#define GF_FAR          2600.0f         /* the far land reaches this far from the middle */
#define GF_SLOTS        8               /* instances a draw (gf_vtx.aux[0]: the copy's slot) */

/* The stream's middle line, the valley floor's height beside it, and the water's surface. */
static inline float gf_stream_z(float x)
{
    return 18.0f * sinf(x * 0.0142f + 0.4f) + 7.0f * sinf(x * 0.037f + 1.9f) + 2.0f * sinf(x * 0.11f);
}

/* falls: the floor steps down where x crosses these (westward), smoothly over a metre or two */
#define GF_NFALLS 3
static const float gf_falls[GF_NFALLS][2] = { { -86.0f, 0.7f }, { -34.0f, 1.4f }, { 47.0f, 1.7f } };

static inline float gf_floor_y(float x)
{
    float y = 0.035f * x;
    int k;
    for (k = 0; k < GF_NFALLS; k++) {
        float t = (x - gf_falls[k][0]) / 0.4f + 0.5f;
        t = t < 0 ? 0 : t > 1 ? 1 : t * t * (3 - 2 * t);
        y += gf_falls[k][1] * (t - 1.0f);
    }
    return y;
}

#define GF_WATER_DROP   0.38f           /* the water's surface under the floor beside it */
#define GF_STREAM_HALF  2.5f            /* half the stream's width at the surface */

/* ---- The light: early morning, the sun 18 degrees up, east by south ---------------------------- */
#define GF_SUN_X        0.9130f         /* towards the sun (unit) */
#define GF_SUN_Y        0.3090f
#define GF_SUN_Z        0.2663f
#define GF_SUNC_R       1.50f           /* the sun's light on a surface facing it */
#define GF_SUNC_G       1.27f
#define GF_SUNC_B       0.92f
#define GF_SKY_R        0.34f           /* the sky's light from above (the hemisphere's top) */
#define GF_SKY_G        0.43f
#define GF_SKY_B        0.55f
#define GF_GND_R        0.22f           /* and from below (the ground's green bounce) */
#define GF_GND_G        0.26f
#define GF_GND_B        0.20f

/* The mist: density falling off with height over a plane that follows the valley floor (y = GF_MIST_SLOPE x +
 * GF_MIST_Y0), plus a thin haze everywhere. Cool blue-grey away from the sun, warm towards it. */
#define GF_MIST_SLOPE   0.035f
#define GF_MIST_Y0      1.0f
#define GF_MIST_DENS    0.012f          /* at the plane, per metre */
#define GF_MIST_FALL    6.5f            /* metres for the density to halve */
#define GF_HAZE         0.0008f         /* everywhere, per metre */

/* ---- The pack ------------------------------------------------------------------------------------------- */
#define GF_FOURCC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define GF_SEC_HEAD     GF_FOURCC('G', 'F', 'H', 'D')   /* gf_head */
#define GF_SEC_MESHES   GF_FOURCC('G', 'F', 'M', 'E')   /* gf_mesh[nmeshes] */
#define GF_SEC_VERTS    GF_FOURCC('G', 'F', 'V', 'X')   /* gf_vtx[nverts] */
#define GF_SEC_INDICES  GF_FOURCC('G', 'F', 'I', 'X')   /* uint16_t[nindices], each mesh's from its first vertex */
#define GF_SEC_IMAGES   GF_FOURCC('G', 'F', 'I', 'M')   /* gf_image[GF_T_COUNT], then their texels */
#define GF_SEC_INSTS    GF_FOURCC('G', 'F', 'I', 'N')   /* gf_inst[ninsts] */
#define GF_SEC_CAMERA   GF_FOURCC('G', 'F', 'C', 'A')   /* gf_key[GF_NKEYS]: the story's camera */

/* A vertex: 48 bytes. aux: an instanced model's (its copy's slot 0..GF_SLOTS-1, how much the wind moves it 0..1, a
 * phase of its own for the wind, 0); a static mesh's (0, 0, 0, 0) unless its material says otherwise. */
typedef struct gf_vtx {
    float pos[3], nrm[3];
    uint8_t rgba[4];
    float uv[2];
    float aux[4];
} gf_vtx;

/* The images: each texture's texels, RGB or RGBA, rows top first. */
enum {
    GF_T_MACRO,                 /* 1024 x 1024 RGB: the detailed land's colour and shade over its whole area */
    GF_T_GRASS, GF_T_LITTER, GF_T_MOSS, GF_T_ROCK,  /* the ground's details (512 x 512 RGB), the rock's too */
    GF_T_GROUND_N, GF_T_ROCK_N, /* normal maps (tangent space, RGB = 128 + 127 n) */
    GF_T_BARK, GF_T_BARK_N,     /* the bark atlas (1024 x 512): spruce, beech, birch, planks, a column each */
    GF_T_STONE, GF_T_STONE_N,   /* the chapel's dressed stone, 512 x 512, 2 m square */
    GF_T_DRY, GF_T_DRY_N,       /* the wall's dry stone, 512 x 512, 1.5 m square */
    GF_T_FOLIAGE,               /* 1024 x 1024 RGBA: sprays, leaves, fronds, grass and flowers, far trees */
    GF_T_RIPPLE,                /* the water's ripples' normals, 256 x 256 */
    GF_T_SKYMAP,                /* the sky and the banks seen from the water, upper hemisphere, 256 x 256 */
    GF_T_CANOPY,                /* the far forest's roof from above, 256 x 256 RGB */
    GF_T_MOTE,                  /* a soft dot (the motes, the birds' blur), 32 x 32 RGBA */
    GF_T_STREAK,                /* falling water's streaks, 64 x 256 RGBA, tiling (v along the fall) */
    GF_T_CLOUD,                 /* a soft billow of mist, 128 x 128 RGBA (the mist banks) */
    GF_T_PEBBLE,                /* the stream's bed and screes: pebbles in sand, 512 x 512 RGB */
    GF_T_FOAM,                  /* lacy foam, 128 x 128 RGBA, tiling (the pools, round stones in the water) */
    GF_T_COUNT
};
enum { GF_IMG_MIPMAP = 1, GF_IMG_CUTOUT = 2, GF_IMG_CLAMP = 4, GF_IMG_NORMAL = 8, GF_IMG_DXT = 16 };
typedef struct gf_image {
    uint16_t w, h;
    uint8_t bpp;                /* 3 RGB, 4 RGBA */
    uint8_t flags;              /* GF_IMG_* */
    uint16_t pad;
    uint32_t offset;            /* its texels from the section's start */
} gf_image;

/* The foliage atlas's cells (u0 v0 u1 v1 in the atlas, v down the image): GF_FA_* */
enum { GF_FA_SPRUCE, GF_FA_BEECH, GF_FA_BIRCH, GF_FA_FERN, GF_FA_GRASS0, GF_FA_GRASS1, GF_FA_FLOWER0, GF_FA_FLOWER1,
       GF_FA_FAR_SPRUCE, GF_FA_FAR_BROAD, GF_FA_FAR_BIRCH,
       GF_FA_SWARD0, GF_FA_SWARD1,      /* dense rows of blades across the whole cell: swards of grass */
       GF_FA_FAR_SPRUCE2, GF_FA_FAR_SPRUCE3,    /* more far spruces: a slender one, a broad old one */
       GF_FA_IVY, GF_FA_COUNT };

/* What a static mesh is drawn with (its program and textures). */
enum {
    GF_M_GROUND,                /* the detailed land: the details by the vertex colour's weights, the macro over */
    GF_M_ROCK,                  /* boulders and stream stones: rock, moss on top, wet by the water (aux[1]) */
    GF_M_STONE,                 /* the chapel's dressed stone */
    GF_M_WALL,                  /* the dry-stone wall */
    GF_M_WOOD,                  /* planks, posts, the stile: the bark atlas's planks */
    GF_M_LOG,                   /* fallen logs: beech bark, moss on top */
    GF_M_WATER,                 /* the stream's surface (the vertex alpha: foam) */
    GF_M_FAR,                   /* the far land: the canopy texture over the light */
    GF_M_FARCARD,               /* far trees on the ridges: cards from the foliage atlas */
    GF_M_SKY,                   /* the dome round the eye */
    GF_M_LEAFY,                 /* static cut-out foliage: ivy on the chapel, grass on its walls' tops */
    GF_M_FALL,                  /* the falls' sheets of water: GF_T_STREAK scrolling down them (uv.v along the fall,
                                   aux.x its speed), the vertex alpha their thickness (fading at their sides) */
    GF_M_MIST,                  /* mist banks low over the stream and in the hollows: GF_T_CLOUD, lit by the sun */
    GF_M_FOAM,                  /* foam on the water: the falls' pools, round stones; as GF_M_FALL with GF_T_FOAM */
    GF_M_TREECARD,              /* the trees past GF_TREE_MID: two crossed cards each from the foliage atlas, a
                                   chunk's in one mesh; a card's vertex is its tree's foot (pos) and its corner's
                                   offset from it (aux xyz), which the vertex program shrinks to nothing nearer */
    GF_M_COUNT
};
/* The instanced models: each a trunk (bark) and a crown (foliage) part at three levels of detail; plants. */
enum {
    GF_MOD_SPRUCE, GF_MOD_BEECH, GF_MOD_BIRCH,  /* trees: +0 near, +3 mid (+6: unused; the far ones are cards) */
    GF_MOD_FERN = 9, GF_MOD_GRASS, GF_MOD_MEADOW, GF_MOD_FERN2, GF_MOD_COUNT
};
enum { GF_PART_BARK, GF_PART_LEAF };
enum { GF_K_STATIC, GF_K_MODEL };

typedef struct gf_mesh {
    uint32_t first_vertex, nverts, first_index, nindices;
    uint8_t kind;               /* GF_K_* */
    uint8_t mat;                /* static: GF_M_*; a model: GF_PART_* */
    uint8_t model;              /* a model's GF_MOD_* (+ 3 x its level for trees) */
    uint8_t flags;              /* GF_MF_* */
    int16_t chunk;              /* the detailed land's chunk (cz * GF_CX + cx), its block of 2 x 2 for the land's
                                   level 2 ((cz / 2) * GF_CX / 2 + cx / 2), or -1 */
    uint16_t pad;
    float lo[3], hi[3];         /* its bounds (a model's: unscaled, at the origin) */
} gf_mesh;
enum { GF_MF_CAST = 1, GF_MF_LOD1 = 2, GF_MF_LOD2 = 4, GF_MF_OCC = 8 };    /* casts; the land's levels; hides the sun */

/* An instance: a tree, a fern, a patch of grass or meadow. */
enum { GF_IN_SPRUCE, GF_IN_BEECH, GF_IN_BIRCH, GF_IN_FERN, GF_IN_GRASS, GF_IN_MEADOW, GF_IN_KINDS };
typedef struct gf_inst {
    float pos[3];               /* its foot (a patch's corner: its model runs 0..GF_PATCH along x and z) */
    float scale;
    float yaw;                  /* radians */
    float phase;                /* the wind's, 0..1 */
    float h[4];                 /* a patch: the ground's height at its corners over pos[1] (x0z0, x1z0, x0z1, x1z1) */
    float radius, mid;          /* its bounding sphere: radius, and its centre's height over pos[1] */
    uint8_t kind, var, tint, flags;     /* var: a fern's model (1 the second) */
} gf_inst;
#define GF_PATCH        4.0f
#define GF_TREE_NEAR    20.0f           /* trees: the full model nearer than this (metres from the eye) */
#define GF_TREE_MID     64.0f           /* the plain one to here, then the cards (GF_M_TREECARD) */

/* The camera: a key every GF_KEY_DT seconds from 0 (Catmull-Rom through them, the eye and what it looks at). */
#define GF_KEY_DT       2.5f
#define GF_NKEYS        17
typedef struct gf_key {
    float eye[3], at[3];
    float fov, pad;
} gf_key;

typedef struct gf_head {
    uint32_t version;
    uint32_t nmeshes, nverts, nindices, ninsts;
    float sun[3];
    float fa[GF_FA_COUNT][4];   /* the foliage atlas's cells */
    float chapel[4];            /* the chapel's middle (x, y, z) and its length's direction (radians about y) */
    float bridge[4];            /* the footbridge's middle and direction */
    float stile[4];             /* the stile's */
    uint32_t reserved[8];
} gf_head;

#endif
