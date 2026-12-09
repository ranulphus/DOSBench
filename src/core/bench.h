/* bench.h - the benchmark core shared by BENCHG.EXE and BENCHGL.EXE: their options and the helpers their
 * tests share, over the registry and records every program uses (reg.h). */
#ifndef BENCH_H
#define BENCH_H
#include <stdint.h>
#include "reg.h"
#include "rb.h"
#include "vmath.h"

#include "version.h"
#ifndef DB_BUILD_ID
#  define DB_BUILD_ID "unknown"
#endif

typedef struct {
    int quick;                  /* --quick: a few frames per test (Loop A) */
    int shots;                  /* --shots: save one frame per test, in one mode */
    int shot_w, shot_h;         /* that mode: 640x480 if run, else the first */
    int vsync;
    int submit;                 /* RB_SUBMIT_* for static geometry */
    double secs;                /* --secs: seconds per timed test (0: the registry's) */
    double captions;            /* --captions: seconds each card or caption is held (0: none) */
    int aborted;                /* Esc on a card: stop after the current test */
    const char *tests;          /* the --tests list */
    int warm, min_frames, max_frames;
    const char *data;           /* scene files */
    const char *out;
    char tag;                   /* image-name prefix: G, L, or --tag */
    int w, h;                   /* current mode */
} db_opts;

extern db_opts db;

/* Helpers shared by the tests. */
void db_state_default(rb_state *s);             /* depth on, no blend, no texture */
void db_projection(mat4 *p, float fovy, float znear, float zfar);
/* A modelview that maps pixel coordinates (x right, y down) at eye distance
 * d onto the screen with the standard projection (fovy 60). */
void db_pixel_view(mat4 *mv, float d);
#define DB_FOVY  60.0f
#define DB_ZNEAR 1.0f
#define DB_ZFAR  4096.0f
/* Deterministic procedural texture (checker with a gradient); kind 0..3. */
void db_texture(uint8_t *rgba, int w, int h, int kind, int seed);
char *db_path(const char *file);                /* data directory + file */

#endif
