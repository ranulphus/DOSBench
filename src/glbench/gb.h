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
} gb_opts;

extern gb_opts gb;

/* t_smoke.c: the smoke tests' torus and textures (GB0SMK, GB0SM9). */
typedef struct gb_torus {
    r_mesh mesh;
    GLuint base, detail;        /* a checker (unit 0) and a detail noise (unit 1, DXT1 where offered) */
} gb_torus;
int  gb_torus_make(gb_torus *t);       /* 0, or -1 out of memory */
void gb_torus_free(gb_torus *t);
void gb_torus_model(mat4 *m, int f);   /* its spin at frame f */

#endif
