/* gcany.h - GCANY, "Canyon": GLBENCH's base-tier (DX5) game test (docs/tests.md). What its content generator
 * (tools/gen/canyongen.c, on the host) and the test (t_canyon.c) share: the plan, the light, the river and the
 * flight (gcpath.c), and the layout of the pack the generator writes (GCANY.PAK, dgk's DGKP format,
 * little-endian, used in place).
 *
 * World coordinates: metres, x east, y up, z south (GL's). The desert's plateau is at about y = 0; a river runs
 * west to east through a canyon cut into it (the canyon's rim at 0, a bench at about -60, an inner gorge down to
 * the water at GC_WATER_Y), mesas and buttes stand on the plateau. The core terrain is a heightfield of
 * GC_GRID x GC_GRID samples GC_STEP apart over [-GC_HALF, GC_HALF] in x and z, cut into GC_CHUNKS x GC_CHUNKS
 * chunks; past it a far ring of coarser land to the horizon.
 *
 * The DX5 look: one texture unit, MODULATE over baked vertex colours, no fog (haze is done in the vertex colours
 * on the CPU), alpha blending (SRC_ALPHA, ONE_MINUS_SRC_ALPHA) for cut-outs, haze, dust and the craft's shadow,
 * every texture square and at most 256 x 256: what every one-unit card draws (docs/glosbench.md). */
#ifndef GCANY_H
#define GCANY_H
#include <math.h>
#include <stdint.h>

#define GC_PACK         "GCANY.PAK"
#define GC_VERSION      2
#define GC_FRAMES       875             /* the story: 35 s at 25 frames a second */
#define GC_FPS          25.0f

/* ---- The plan ------------------------------------------------------------------------------------------- */
#define GC_HALF         1024.0f         /* the core terrain: [-GC_HALF, GC_HALF] in x and z */
#define GC_GRID         1025            /* its heightfield's samples a side */
#define GC_STEP         2.0f            /* metres between them */
#define GC_CHUNKS       16              /* chunks a side (128 m each) */
#define GC_CHUNK        (2.0f * GC_HALF / GC_CHUNKS)
#define GC_FAR          7000.0f         /* the far ring reaches this far */
#define GC_WATER_Y      (-95.0f)        /* the river's surface */
#define GC_BENCH_Y      (-60.0f)        /* the bench between the outer walls and the inner gorge */

/* ---- The light (midday: a high sun from the south-south-west, a deep blue sky) --------------------------- */
#define GC_SUN_X        (-0.2106f)      /* towards the sun: 52 degrees up */
#define GC_SUN_Y        0.7880f
#define GC_SUN_Z        0.5787f
/* What the baker gives a surface: SUN times its facing where the sun reaches it, the sky's AMB times what it sees
 * of the sky, BOUNCE (the sunlit rock's warm light) times what it doesn't; then gc_fit. The craft, the train and
 * the hawks are lit the same way as they move (t_canyon.c). */
#define GC_SUN_R        1.00f
#define GC_SUN_G        0.92f
#define GC_SUN_B        0.78f
#define GC_AMB_R        0.30f
#define GC_AMB_G        0.42f
#define GC_AMB_B        0.74f
#define GC_BOUNCE_R     0.46f
#define GC_BOUNCE_G     0.24f
#define GC_BOUNCE_B     0.12f
#define GC_FILL         0.22f           /* the sky's light scattered down into the deepest shade (times AMB) */

/* Light over 1 scaled down whole, its hue kept (sunlit sandstone stays orange) */
static inline void gc_fit(float *rgb)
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

/* ---- The haze (in vertex colours: no GL fog) ------------------------------------------------------------- */
#define GC_HAZE_START   650.0f          /* nearer than this: none */
#define GC_HAZE_END     6500.0f         /* the most there is, GC_HAZE_MAX, from here on */
#define GC_HAZE_MAX     0.86f
#define GC_HAZE_R       0.74f           /* the sky at the horizon: a pale, warm-tinted blue */
#define GC_HAZE_G       0.82f
#define GC_HAZE_B       0.92f
static inline float gc_haze(float d)
{
    float k = (d - GC_HAZE_START) / (GC_HAZE_END - GC_HAZE_START);
    k = k < 0 ? 0 : k > 1 ? 1 : k;
    return GC_HAZE_MAX * k * (2.0f - k);
}

/* ---- The river and the flight (gcpath.c, built into the generator and the test alike) --------------------- */
/* The river's middle line at arc length s from its west end: (x, z) and its unit direction (downstream). */
void  gc_river_at(float s, float *x, float *z, float *dx, float *dz);
float gc_river_len(void);
/* The nearest point of the river's line to (x, z): its arc length, and the signed distance (left of the way
 * downstream, i.e. north, positive). Brute force over the line's samples: for the generator and set-up, not
 * per pixel. */
float gc_river_nearest(float x, float z, float *signed_d);
/* The flight: where the craft is at story time t (seconds), its frame (forward, up: banked into turns, pitched
 * as it climbs or dives) and its speed (m/s). */
void  gc_plane_at(float t, float *pos, float *fwd, float *up, float *speed);
/* The flight's arc length at time t, and its total */
float gc_plane_s(float t);
float gc_plane_len(void);
/* Places along the river the generator builds at and the test films: arc lengths (m) */
#define GC_S_DIVE       1110.0f         /* the craft drops over the rim here */
#define GC_S_ARCH       1360.0f         /* the natural bridge over the gorge */
#define GC_S_HOODOO     1510.0f         /* hoodoos on the gorge's wide floor */
#define GC_S_TRESTLE    1690.0f         /* the railway's trestle over the gorge */
#define GC_S_RANCH      1880.0f         /* the ranch on its floodplain */
#define GC_S_CLIMB      2010.0f         /* the craft climbs out */
/* Story times the test's shots key on (s): over the rim, through the arch, under the trestle */
#define GC_T_RIM        6.4f
#define GC_T_ARCH       12.2f
#define GC_T_TRESTLE    20.0f
#define GC_T_TRAIN      20.2f           /* the train's middle is over the gorge then */
/* The two fixed cameras by the river (t_canyon.c's watch: along the river from the place, left of its middle);
 * the generator keeps trees out of their faces */
#define GC_CAM_ARCH_ALONG       46.0f
#define GC_CAM_ARCH_LEFT        15.0f
#define GC_CAM_TRESTLE_ALONG    95.0f
#define GC_CAM_TRESTLE_LEFT     (-10.0f)

/* ---- The pack ------------------------------------------------------------------------------------------- */
#define GC_FOURCC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define GC_SEC_HEAD     GC_FOURCC('G', 'C', 'H', 'D')   /* gc_head */
#define GC_SEC_CELLS    GC_FOURCC('G', 'C', 'C', 'E')   /* gc_cell[ncells] */
#define GC_SEC_BATCHES  GC_FOURCC('G', 'C', 'B', 'A')   /* gc_batch[nbatches] */
#define GC_SEC_VERTS    GC_FOURCC('G', 'C', 'V', 'X')   /* gc_vtx[nverts] */
#define GC_SEC_INDICES  GC_FOURCC('G', 'C', 'I', 'X')   /* uint16_t[nindices], each batch's from its first vertex */
#define GC_SEC_IMAGES   GC_FOURCC('G', 'C', 'I', 'M')   /* gc_image[nimages], then their texels */
#define GC_SEC_MODELS   GC_FOURCC('G', 'C', 'M', 'O')   /* gc_model[GC_MODELS] */
#define GC_SEC_INSTS    GC_FOURCC('G', 'C', 'I', 'N')   /* gc_inst[ninsts]: the cut-out plants, drawn by distance */
#define GC_SEC_QUADS    GC_FOURCC('G', 'C', 'Q', 'U')   /* gc_quad[nquads]: the fixed cut-outs (lattices, fences) */
#define GC_SEC_GROUND   GC_FOURCC('G', 'C', 'G', 'R')   /* gc_ground[GC_GR_N][GC_GR_N] */
#define GC_SEC_KINDS    GC_FOURCC('G', 'C', 'K', 'I')   /* uint8_t[GC_GR_N][GC_GR_N]: GC_GK_* */
#define GC_SEC_SPRITES  GC_FOURCC('G', 'C', 'S', 'P')   /* gc_sprite[GC_IN_KINDS] */
#define GC_SEC_TRACK    GC_FOURCC('G', 'C', 'T', 'R')   /* float[ntrack][3]: the railway, GC_TRACK_STEP apart */

/* A vertex, as GLBENCH's r_vtx (rmesh.h): 44 bytes. */
typedef struct gc_vtx {
    float pos[3], nrm[3];
    uint8_t rgba[4];
    float uv0[2], uv1[2];
} gc_vtx;

/* The textures (square, at most 256 x 256), RGB or RGBA, rows top first. */
enum {
    GC_T_ROCK,                  /* banded strata: cliffs, the arch, the hoodoos (v up the strata) */
    GC_T_GROUND,                /* sand, grit and scrub: the plateau, the benches, the floodplain */
    GC_T_WATER,                 /* the river (its coordinates scroll) */
    GC_T_WOOD,                  /* weathered boards, tin, the buildings' faces, the track's ties, the trestle's deck */
    GC_T_PROPS,                 /* cut-outs (one bit of alpha): cacti, sagebrush, cottonwoods, the windmill's wheel */
    GC_T_LATTICE,               /* the trestle's and the windmill tower's timber lattice: a cut-out that repeats */
    GC_T_CRAFT,                 /* the biplane, the train, the hawks */
    GC_T_CLOUD,                 /* soft cumulus, alpha */
    GC_T_PUFF,                  /* a soft round puff, alpha: dust, smoke, the craft's shadow */
    GC_T_COUNT
};
enum { GC_IMG_MIPMAP = 1, GC_IMG_CUTOUT = 2, GC_IMG_CLAMP = 4 };
typedef struct gc_image {
    uint16_t w, h;
    uint8_t bpp;                /* 3 RGB, 4 RGBA */
    uint8_t flags;              /* GC_IMG_* */
    uint16_t pad;
    uint32_t offset;            /* its texels from the section's start */
} gc_image;

/* What a batch is drawn with: its texture over its baked vertex colours (MODULATE), opaque, unless said. */
enum {
    GC_M_ROCK, GC_M_GROUND, GC_M_WATER, GC_M_WOOD,
    GC_M_SKY,                   /* the sky dome: colours only, round the eye, no depth */
    GC_M_CLOUD,                 /* GC_T_CLOUD on the dome, blended */
    GC_M_COUNT
};
enum { GC_LOD_ALL, GC_LOD_NEAR, GC_LOD_FAR, GC_LOD_VFAR };     /* (VFAR: the mesas' cells only, past vfar_dist) */
enum { GC_CELL_CORE, GC_CELL_RING, GC_CELL_SKY };
/* Batch flags: a canyon segment's interior below its rim on its south (or north) side: from outside the canyon,
 * looking over that rim at a shallow angle, it is out of sight (the cell's rim lines) */
enum { GC_BF_SOUTH = 2, GC_BF_NORTH = 4 };

typedef struct gc_head {
    uint32_t version;
    uint32_t ncells, nbatches, nverts, nindices, nimages, ninsts, nquads, ntrack;
    float lod_dist;             /* core cells nearer than this (their LOD box's nearest point) draw their near batches */
    float vfar_dist;            /* mesas' cells further than this draw their very far ones */
    float track_step;
    float mill[4];              /* the windmill's wheel: its hub (x, y, z) and the way it faces (radians about y) */
    uint32_t reserved[7];
} gc_head;

/* A cell: what the frustum culls; its batches are consecutive. Its level of detail goes by the distance to its LOD
 * box (a canyon segment's: the canyon itself, not the plateau either side of it). */
typedef struct gc_cell {
    float min[3], max[3];
    uint8_t kind;               /* GC_CELL_* */
    uint8_t canyon;             /* 1: the canyon reaches into it (else plateau); 2: a segment of the canyon's own mesh
                                   along it (the test checks from inside the canyon whether the walls hide it); 3: a
                                   mesa's own cell (three levels of detail) */
    uint16_t nbatch;
    uint32_t first_batch;
    float lmin[3], lmax[3];
    float rim[2][4];            /* a canyon segment's rims, south then north: x0 z0 x1 z1 (else zero) */
} gc_cell;

typedef struct gc_batch {
    uint8_t material;           /* GC_M_* */
    uint8_t lod;                /* GC_LOD_* */
    uint8_t flags;              /* GC_BF_* */
    uint8_t pad;
    uint32_t first_vertex, nverts, first_index, nindices;
} gc_batch;

/* The models the test builds each frame on the CPU where they are (vertices in the model's frame: x forward,
 * y up, z right; colours unlit, alpha 1 where it takes the sun's glint). */
enum {
    GC_MOD_PLANE, GC_MOD_PLANE_FAR, GC_MOD_PROP, GC_MOD_LOCO, GC_MOD_CAR, GC_MOD_HAWK_BODY, GC_MOD_HAWK_WING,
    GC_MOD_WHEEL, GC_MOD_TRUNK, GC_MODELS
};
typedef struct gc_model {
    uint32_t first_vertex, nverts, first_index, nindices;
    float hub[3];               /* the propeller's or the windmill wheel's hub; the hawk's wing root */
    float radius;               /* its bounding sphere about the origin */
    float half_len;             /* a train vehicle's half length (couplings) */
    float reserved[3];
} gc_model;

/* The cut-out plants, each a billboard turned to the camera about the vertical (lit at its middle by the baker:
 * sun and sky, 0..255), the tall cacti as a model near. */
enum { GC_IN_SAGUARO, GC_IN_SAGE, GC_IN_PEAR, GC_IN_COTTONWOOD, GC_IN_JOSHUA, GC_IN_SAGE2, GC_IN_BARREL,
       GC_IN_SAGUARO2, GC_IN_CLUMP, GC_IN_KINDS };   /* (CLUMP: a near cottonwood's leaf clumps, on its trunk) */
typedef struct gc_inst {
    float pos[3];               /* its foot */
    float size;                 /* its height (m) */
    uint8_t kind, sun, sky, flip;
    uint8_t rgb[4];             /* its light, baked (with the sun where it stands) */
} gc_inst;
/* Each kind's picture in GC_T_PROPS: u0 v0 u1 v1, and its width over its height */
typedef struct gc_sprite {
    float uv[4];
    float aspect;
} gc_sprite;

/* A fixed cut-out quad (the trestle's lattices, the windmill's tower, fences): its four corners (bottom left,
 * bottom right, top right, top left as seen from its front), their coordinates, a colour; drawn both sides,
 * blended, sorted back to front with the plants. tex: GC_T_LATTICE or GC_T_PROPS. */
typedef struct gc_quad {
    float p[4][3];
    float uv[4][2];
    uint8_t rgba[4];
    uint8_t tex, pad[3];
} gc_quad;

/* The ground for the craft's shadow, its dust and its light: GC_GR_N squared samples over the core, GC_GR_STEP
 * apart from (-GC_HALF, -GC_HALF). y: the ground's height (decimetres); sun_y: the height above which a point
 * there sees the sun (decimetres). Its kinds (GC_SEC_KINDS): dust rises from sand, spray from water. */
enum { GC_GK_ROCK, GC_GK_SAND, GC_GK_WATER, GC_GK_GRASS };
#define GC_GR_N         513
#define GC_GR_STEP      4.0f
typedef struct gc_ground {
    int16_t y, sun_y;
} gc_ground;

#define GC_TRACK_STEP   4.0f

#endif
