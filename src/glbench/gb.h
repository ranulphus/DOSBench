/* gb.h - GLBENCH (docs/glosbench.md): what its tests share with the runner (main.c). A test is a registry row
 * (src/core/tests.json, prog glbench) with a test_impl (reg.h): setup loads and makes its content and fills the
 * per-frame work, frame draws frame n as a pure function of n, done frees what setup made. */
#ifndef GB_H
#define GB_H
#include "reg.h"
#include "caps.h"
#include "r.h"

typedef struct gb_opts {
    int w, h;                   /* the mode being run */
    float aniso;                /* the preset's anisotropy (1: off), already set for r_tex_make */
    int samples_asked;          /* samples a pixel the screen was asked for (-samples, the preset's; 0 none): what
                                   it got is dgk_app.samples */
    /* A test's own rate for its T line, beside the triangles, pixels and texels: rate_key=rate_n a frame times the
     * frames over the seconds, divided by rate_div (GF5OCC: kquery_s, 256 a frame, 1000). Cleared before each
     * test's setup. */
    const char *rate_key;
    double rate_n, rate_div;
    /* What the runner is drawing a frame for: the warm-up, the timing, or after it (the fixed frame, --story-shots'
     * frames): a test that counts its own work (GTOWN's draws) counts the timed frames only. */
    int phase;
} gb_opts;

enum { GB_PHASE_WARM, GB_PHASE_TIMED, GB_PHASE_AFTER };

extern gb_opts gb;

/* main.c: a setup's skip for a feature the card lacks: why=needs_<what> in the note; 1 (reg.h's skip). */
int gb_skip(tctx *t, const char *what);
/* Whether the tests that need GL_DGL_hw_tnl may run: the GL transforms in hardware, or GLBENCH_FAKE_TNL=1 lets
 * the host test draw them on OSMesa (plain GL either way: their notes say tnl=0 then). */
int gb_tnl(void);

/* t_fill.c: n screen layers for the fill tests (synth.c's S1 layout): quads covering the screen and 2 pixels past
 * each edge, in pixels (r_cam_pixels), uv0 at a texel a pixel of a texture tex_px across shifted per layer, uv1 at
 * a texel a pixel of 256 with a shift of its own, colour rgba (0xRRGGBBAA). 0, or -1 out of memory. */
int gb_layers(r_mesh *m, int n, float tex_px, uint32_t rgba);

/* t_smoke.c: the smoke tests' torus and textures (GB0SMK, GB0SM9). */
typedef struct gb_torus {
    r_mesh mesh;
    GLuint base, detail;        /* a checker (unit 0) and a detail noise (unit 1, DXT1 where offered) */
} gb_torus;
int  gb_torus_make(gb_torus *t);       /* 0, or -1 out of memory */
void gb_torus_free(gb_torus *t);
void gb_torus_model(mat4 *m, int f);   /* its spin at frame f */

#endif
