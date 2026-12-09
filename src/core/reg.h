/* reg.h - what every DOSBench program shares (BENCHG, BENCHGL, GLBENCH): the test registry (src/core/tests.json
 * through build/gen/registry.h), the per-test context the runner hands a test, and the records (RESULTS.TXT).
 * Nothing here knows a renderer. */
#ifndef REG_H
#define REG_H

/* Per-test context. setup() fills the per-frame work so the runner can
 * turn times into rates. */
typedef struct tctx {
    const struct test_def *def;
    double tris;                /* triangles submitted per frame */
    double pixels;              /* pixels written per frame (fill tests) */
    double texels;              /* texels uploaded per frame (upload tests) */
    double tris_drawn;          /* triangles drawn, added up by frame() when they vary */
    int frames;                 /* fixed frame count (camera paths); 0 = timed */
    int capture_frame;          /* frame drawn for the saved image */
    char note[64];              /* extra key=value text for the result line */
    void *p;                    /* test-private state */
} tctx;

/* The code that draws a test (synth.c, model.c, level.c export these; GLBENCH's src/glbench/t_*.c). */
typedef struct test_impl {
    int  (*setup)(tctx *t);     /* 0 ok, 1 skip (t->note says why), <0 fail */
    void (*frame)(tctx *t, int f);
    void (*done)(tctx *t);
} test_impl;

/* A row of the registry (src/core/tests.json, through build/gen/registry.h,
 * in run order): a test, or a suite heading over the tests that name it as
 * their parent (its phases). */
typedef struct test_def {
    const char *id;             /* <= 7 characters: image names are 8.3 */
    const char *group;          /* basic, scene, model, synth, level; GLBENCH's smoke, feature */
    const char *parent;         /* the suite a phase belongs to, or "" */
    const char *title;          /* short name, for the screen */
    const char *what;
    int flags;
    int param;
    const char *file;           /* scene file, for data-driven tests */
    const char *metric;         /* the T-line key it is judged by */
    const char *unit;
    int weight;                 /* > 0: in the score */
    double secs;                /* timed tests: seconds unless --secs (0: 5) */
    const char *headline;       /* suites: the phase shown for the suite */
    const test_impl *impl;      /* NULL for a suite */
} test_def;

enum { T_GL_ONLY = 1, T_DATA = 2, T_SUITE = 4 };

typedef struct { const char *id, *title, *tests; } db_preset;
typedef struct { const char *id, *title; } db_group;

/* registry.c: every row, ending with a zero id; the presets likewise. */
extern const test_def db_tests[];
extern const db_preset db_presets[];
extern const db_group db_groups[];
const char *db_group_title(const char *group);

/* select.c: whether a test runs for a --tests list: all, a preset, a group,
 * a suite (its phases), an id, or an id prefix of up to 3 characters. */
int reg_selected(const test_def *d, const char *list);
int reg_suite_used(const test_def *suite, const char *list);
int reg_count(const char *list);         /* tests a list runs */

/* results.c */
int  res_open(const char *dir);
void res_close(void);
/* One line to RESULTS.TXT and the same as an HX-STAT line. */
void res_line(const char *fmt, ...);

#endif
