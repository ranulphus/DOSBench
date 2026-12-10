/* main.c - GLBENCH.EXE: DOS-GL's feature tiers benchmarked, on the dgk kit (docs/glosbench.md).
 *
 *   GLBENCH [--tests ID,...|all] [--preset default|high] [--modes WxH,...] [--secs S] [--frames N]
 *           [--out DIR] [--session ID] [--tier base|dx6|dx7|dx9] [--shots] [--story-shots F,...] [--vsync] [--list]
 *           [-mode WxH] [-colour 16|32] [-samples 2|4] [-stencil 8] [-novsync] [-fixed] [-test] [-noexit]
 *           [-shot F:NAME]
 *
 * One dgk app a mode (the screen reopened for each) runs the selected tests in registry order, a frame a draw
 * call: each test's setup, 3 warm-up frames, the hardware idled, then the timed frames, each timed from one
 * swap to the next with DOSBench's timer (src/core/timer.c): a fixed count (a test's own, capped by
 * --frames), or until --secs (else the registry's) and 20 frames have passed, at most 2000 (exactly --frames
 * with it). The hardware is idled again and the whole time taken, then one fixed frame is drawn and read back
 * for its CRC (and saved with --shots), never in the timing (docs/methodology.md). Records go through
 * DOSBench's results.c: an H line a mode, a T line a test, an S line when a scored test ran; a test above the
 * card's tier (caps.c) is skipped with why= naming what the card lacks. GLBENCH_TIER (or --tier) holds the card
 * to a lower tier. -test reports to Loop A on COM1 (HX- lines; on the desktop, stdout). */
#include "gb.h"
#include "score.h"
#include "stats.h"
#include "timer.h"
#include "version.h"
#include "registry.h"                   /* DB_SCORE_SCALE, DB_SCORE_VER, DB_SCORE_SUM */
#include "dgk/app.h"
#include "dgk/log.h"
#include "dgk/path.h"
#include "dgk/test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef DB_PROG
#  define DB_PROG "GLBENCH"
#endif
#ifndef DB_BUILD_ID
#  define DB_BUILD_ID "unknown"
#endif
#define GB_TAG 'B'                      /* the records' tag and the saved frames' prefix (BGB0SMK.PPM) */
#define WARM 3
#define MIN_FRAMES 20
#define MAX_FRAMES 2000
#define MAX_TESTS 64
#define MAX_MODES 8
#define MAX_SHOTS 8
#define MAX_STORY 16
#if defined(__DJGPP__)
#  define SEP "\\"
#else
#  define SEP "/"
#endif

gb_opts gb;

/* Each test's tier, from the registry (DB_TIER rows). */
static const struct { const char *id, *tier; } tiers[] = {
#define DB_TIER(id, tier) { id, tier },
#include "registry.h"
    { NULL, NULL }
};

static const char *tier_of(const test_def *d)
{
    int i;
    for (i = 0; tiers[i].id; i++)
        if (!strcmp(tiers[i].id, d->id))
            return tiers[i].tier;
    return "base";
}

/* The least tier a test runs on (DB_FLOOR rows: a fallback of its own below its tier), else its tier. */
static const struct { const char *id, *floor; } floors[] = {
#define DB_FLOOR(id, floor) { id, floor },
#include "registry.h"
    { NULL, NULL }
};

static const char *floor_of(const test_def *d)
{
    int i;
    for (i = 0; floors[i].id; i++)
        if (!strcmp(floors[i].id, d->id))
            return floors[i].floor;
    return tier_of(d);
}

/* Each test's derive baseline (the state-change tests': the draw-only test with the same chunk), from the registry
 * (DB_TEST rows: test_def has no field for it). */
static const struct { const char *id, *base; } derives[] = {
#define DB_TEST(id, group, parent, impl, param, file, flags, metric, unit, weight, secs, derive, title, what) \
    { id, derive },
#include "registry.h"
    { NULL, NULL }
};

static const char *derive_of(const test_def *d)
{
    int i;
    for (i = 0; derives[i].id; i++)
        if (!strcmp(derives[i].id, d->id))
            return derives[i].base;
    return "";
}

int gb_skip(tctx *t, const char *what)
{
    snprintf(t->note, sizeof t->note, "why=needs_%s", what);
    return 1;
}

int gb_tnl(void)
{
    return caps.hw_tnl || caps.fake_tnl;
}

/* --preset: the screen and filtering a run asks for (-mode, -colour, -samples override them). */
static const struct preset {
    const char *id, *modes;
    int colour, samples;
    float aniso;
} presets[] = {
    { "default", "640x480", 16, 0, 1.0f },
    { "high", "1024x768", 32, 4, 16.0f },
};

static struct {
    const char *tests, *out, *session, *tier, *modes;
    const struct preset *preset;
    double secs;
    int frames, shots, vsync, list, test, noexit, fixed;
    int colour, samples, stencil;       /* -1: the preset's (stencil: none) */
    const char *shot[MAX_SHOTS];
    int nshot;
    int story[MAX_STORY], nstory;       /* --story-shots: more of each test's frames saved after its fixed one */
    int aborted;                        /* Esc: no more tests or modes */
} o;

static struct {
    const test_def *list[MAX_TESTS];
    int n, i;
    const test_def *d;                  /* the test in progress */
    tctx t;
    int phase, f, cap, minf, mode_index;
    double secs, submit;
    double *ft, *sub;                   /* each timed frame's time, and its submit time */
    tmr_t t0, prev;
    unsigned long tex0;
    score_acc acc;
    struct { const char *id; double avg_ms; } done[MAX_TESTS];    /* this mode's tests so far (us_change) */
    int ndone;
} R;
enum { P_NEXT, P_WARM, P_TIMED, P_END };

static char run_id[12];

/* ---- Records -------------------------------------------------------------------------------------------- */
/* A T line, as DOSBench's bench.c writes it, then the test's tier and notes (extra: why= for a tier skip). */
static void record(const tctx *t, const char *status, int n, double total_ms, const st_summary *s, double submit_ms,
                   unsigned long tex_bytes, uint32_t crc, const char *extra)
{
    const test_def *d = t->def;
    double secs = total_ms / 1000.0;
    char rates[160] = "";
    if (n > 0 && secs > 0) {
        int k = 0;
        if (t->tris > 0)
            k += snprintf(rates + k, sizeof rates - k, " ktris_s=%.1f", t->tris * n / secs / 1000.0);
        if (t->pixels > 0)
            k += snprintf(rates + k, sizeof rates - k, " mpix_s=%.2f", t->pixels * n / secs / 1e6);
        if (t->texels > 0)
            k += snprintf(rates + k, sizeof rates - k, " mtexel_s=%.2f", t->texels * n / secs / 1e6);
        if (gb.rate_key && gb.rate_n > 0 && gb.rate_div > 0)
            k += snprintf(rates + k, sizeof rates - k, " %s=%.2f", gb.rate_key, gb.rate_n * n / secs / gb.rate_div);
        snprintf(rates + k, sizeof rates - k, " tex_kb_frame=%.1f", tex_bytes / 1024.0 / n);
    }
    res_line("T run=%s prog=%s tag=%c api=opengl mode=%dx%d test=%s group=%s status=%s frames=%d secs=%.3f "
             "fps=%.2f avg_ms=%.3f med_ms=%.3f p99_ms=%.3f min_ms=%.3f max_ms=%.3f submit_ms=%.3f "
             "tris_frame=%.0f%s crc=%08lx tier=%s%s%s%s%s",
             run_id, DB_PROG, GB_TAG, gb.w, gb.h, d->id, d->group, status, n, secs,
             s ? s->fps : 0.0, s ? s->avg_ms : 0.0, s ? s->med_ms : 0.0, s ? s->p99_ms : 0.0,
             s ? s->min_ms : 0.0, s ? s->max_ms : 0.0, submit_ms, t->tris, rates, (unsigned long)crc, tier_of(d),
             extra[0] ? " " : "", extra, t->note[0] ? " " : "", t->note);
}

static void header(void)
{
    char list[160];
    float af = gb.aniso < caps.max_aniso ? gb.aniso : caps.max_aniso;
    caps_list(list, sizeof list);
    res_line("H run=%s prog=%s ver=%s build=%s tag=%c api=opengl impl=%s card=%s mode=%dx%d vsync=%d submit=%s "
             "timer=%s cpu_mhz=%.1f tex_kb=%lu quick=%d display=%s fit=%s session=%s preset=%s colour=%d depth=%d "
             "samples=%d aniso=%d tier=%s tier_card=%s rated=%d caps=%s",
             run_id, DB_PROG, DB_VERSION, DB_BUILD_ID, GB_TAG, caps.impl, caps.card, gb.w, gb.h, o.vsync,
             caps.vbo ? "vbo" : "arrays", tmr_source(), strcmp(tmr_source(), "tsc") ? 0.0 : tmr_hz() / 1e6,
             caps.vram_kb, o.frames > 0, caps.display, caps.fit, o.session, o.preset->id, dgk_app.colour_bits,
             dgk_app.depth_bits, dgk_app.samples, af > 1.0f ? (int)af : 1, caps_tier_name(caps.tier),
             caps_tier_name(caps.card_tier), caps.rated, list);
}

/* ---- The runner: one frame a draw call ------------------------------------------------------------------ */
static void save_ppm(const char *name, const uint8_t *rgb)
{
    char path[160];
    FILE *f;
    snprintf(path, sizeof path, "%s" SEP "%s.PPM", o.out, name);
    f = fopen(path, "wb");
    if (!f) {
        dgk_log("GB-WARN cannot write %s", path);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", gb.w, gb.h);
    fwrite(rgb, 3, (size_t)gb.w * gb.h, f);
    fclose(f);
}

/* --story-shots: each listed frame of the test's story drawn and saved as <out>\<the ID's first 3><frame, 5
 * digits>.PPM (8.3: GTO00450.PPM), in the first mode only; never in the timing. */
static void story_shots(void)
{
    size_t bytes = (size_t)gb.w * gb.h * 3;
    uint8_t *rgb;
    int k;
    if (!o.nstory || R.mode_index != 0 || !(rgb = (uint8_t *)malloc(bytes)))
        return;
    for (k = 0; k < o.nstory; k++) {
        char name[16];
        R.d->impl->frame(&R.t, o.story[k]);
        glFinish();
        if (r_read_rgb(rgb, gb.w, gb.h) != 0)
            continue;
        snprintf(name, sizeof name, "%.3s%05d", R.d->id, o.story[k] % 100000);
        save_ppm(name, rgb);
        dgk_log("HX-IMG %s %dx%d crc=%08lx", name, gb.w, gb.h, (unsigned long)dgk_crc32(0, rgb, bytes));
    }
    free(rgb);
}

/* The test's fixed frame, drawn after the timing and read back: its CRC (and the frame, with --shots, in the
 * first mode only: the names are 8.3). */
static uint32_t capture(void)
{
    size_t bytes = (size_t)gb.w * gb.h * 3;
    uint8_t *rgb = (uint8_t *)malloc(bytes);
    uint32_t crc = 0;
    if (!rgb)
        return 0;
    gb.phase = GB_PHASE_AFTER;
    R.d->impl->frame(&R.t, R.t.capture_frame);
    glFinish();
    if (r_read_rgb(rgb, gb.w, gb.h) == 0) {
        char name[16];
        crc = dgk_crc32(0, rgb, bytes);
        snprintf(name, sizeof name, "%c%s", GB_TAG, R.d->id);
        if (o.shots && R.mode_index == 0) {
            save_ppm(name, rgb);
            dgk_log("HX-IMG %s %dx%d crc=%08lx", name, gb.w, gb.h, (unsigned long)crc);
        }
    }
    free(rgb);
    return crc;
}

static void end_test(void)
{
    if (R.d && R.d->impl->done)
        R.d->impl->done(&R.t);
    free(R.ft);
    free(R.sub);
    R.ft = R.sub = NULL;
    R.d = NULL;
    R.phase = P_NEXT;
}

/* A state-change test's cost a change, in microseconds: its frame time over its baseline's (run earlier in this
 * mode), over the changes its note gives (tools/report.py's derived figure, here at once); "" without them. */
static void us_change(const test_def *d, double avg_ms, const char *note, char *out, size_t n)
{
    const char *base = derive_of(d), *c = strstr(note, "changes=");
    double changes = c ? atof(c + 8) : 0;
    int i;
    out[0] = 0;
    for (i = 0; base[0] && changes > 0 && i < R.ndone; i++)
        if (!strcmp(R.done[i].id, base))
            snprintf(out, n, "us_change=%.3f", (avg_ms - R.done[i].avg_ms) * 1000.0 / changes);
}

static void finish_test(void)
{
    st_summary s;
    double total;
    uint32_t crc;
    char extra[48];
    int n = R.f;
    glFinish();
    total = tmr_ms(tmr_now() - R.t0);
    if (R.t.tris_drawn > 0)
        R.t.tris = R.t.tris_drawn / n;          /* varies per frame: the average */
    st_summarise(R.ft, n, &s);
    crc = capture();
    story_shots();
    us_change(R.d, s.avg_ms, R.t.note, extra, sizeof extra);
    if (R.ndone < MAX_TESTS) {
        R.done[R.ndone].id = R.d->id;
        R.done[R.ndone++].avg_ms = s.avg_ms;
    }
    record(&R.t, "ok", n, total, &s, n ? R.submit / n : 0, r_tex_bytes - R.tex0, crc, extra);
    dgk_test_check(R.d->id, 1, "frames=%d fps=%.2f", n, s.fps);
    score_got(&R.acc, R.d, "ok", s.fps);
    end_test();
}

/* The next selected test, set up and ready to warm up: 1; 0 when none is left. */
static int start_next(void)
{
    while (R.i < R.n && !o.aborted) {
        const test_def *d = R.list[R.i++];
        char why[160];
        int rc;
        memset(&R.t, 0, sizeof R.t);
        R.t.def = d;
        R.d = d;
        gb.rate_key = NULL;
        gb.rate_n = gb.rate_div = 0;
        r_reset();
        if (!caps_meets(floor_of(d), why, sizeof why)) {
            char extra[200];
            snprintf(extra, sizeof extra, "why=%s%s%s", why, caps.forced ? " forced=" : "",
                     caps.forced ? caps_tier_name(caps.tier) : "");
            record(&R.t, "skip", 0, 0, NULL, 0, 0, 0, extra);
            dgk_log("HX-TEST %s SKIP %s", d->id, why);
            score_got(&R.acc, d, "tier", 0);    /* (above the card's tier: counts 0 in the GLOS Bench score) */
            R.d = NULL;
            continue;
        }
        rc = d->impl->setup(&R.t);
        if (rc != 0) {
            char extra[24] = "";
            if (rc > 0 && caps.forced)          /* (a feature struck off by the forced tier, maybe) */
                snprintf(extra, sizeof extra, "forced=%s", caps_tier_name(caps.tier));
            record(&R.t, rc > 0 ? "skip" : "fail", 0, 0, NULL, 0, 0, 0, extra);
            if (rc > 0)
                dgk_log("HX-TEST %s SKIP %s", d->id, R.t.note);
            else
                dgk_test_check(d->id, 0, "setup failed %s", R.t.note);
            score_got(&R.acc, d, rc > 0 ? "skip" : "fail", 0);
            end_test();
            continue;
        }
        if (R.t.frames > 0)                     /* a fixed count, capped by --frames */
            R.cap = R.minf = o.frames > 0 && o.frames < R.t.frames ? o.frames : R.t.frames;
        else {
            R.cap = o.frames > 0 ? o.frames : MAX_FRAMES;
            R.minf = o.frames > 0 ? o.frames : MIN_FRAMES;
        }
        R.secs = o.secs > 0 ? o.secs : d->secs > 0 ? d->secs : 5.0;
        R.ft = (double *)malloc((size_t)R.cap * sizeof *R.ft);
        R.sub = (double *)malloc((size_t)R.cap * sizeof *R.sub);
        if (!R.ft || !R.sub) {
            snprintf(R.t.note, sizeof R.t.note, "why=out_of_memory");
            record(&R.t, "fail", 0, 0, NULL, 0, 0, 0, "");
            dgk_test_check(d->id, 0, "out of memory");
            score_got(&R.acc, d, "fail", 0);
            end_test();
            continue;
        }
        R.phase = P_WARM;
        R.f = 0;
        R.submit = 0;
        return 1;
    }
    return 0;
}

static void end_mode(void)
{
    char sline[400];
    double score;
    if (score_line(&R.acc, o.frames > 0, o.aborted, DB_SCORE_SCALE, DB_SCORE_VER, sline, sizeof sline, &score))
        res_line("S run=%s prog=%s tag=%c api=opengl mode=%dx%d %s tier=%s%s%s", run_id, DB_PROG, GB_TAG, gb.w,
                 gb.h, sline, caps_tier_name(caps.tier), caps.forced ? " forced=1 tier_card=" : "",
                 caps.forced ? caps_tier_name(caps.card_tier) : "");   /* (forced: not a card's own score) */
    R.phase = P_END;
    dgk_app.quit = 1;
}

static void app_draw(void *u, float alpha)
{
    tmr_t now = tmr_now();              /* the last frame's swap has returned */
    (void)u;
    (void)alpha;
    for (;;) {
        switch (R.phase) {
        case P_NEXT:
            if (!start_next()) {
                end_mode();
                continue;
            }
            continue;
        case P_WARM:
            if (R.f < WARM) {
                gb.phase = GB_PHASE_WARM;
                R.d->impl->frame(&R.t, R.f++);
                return;
            }
            glFinish();                         /* idle before timing */
            R.tex0 = r_tex_bytes;
            R.t.tris_drawn = 0;
            R.t0 = R.prev = tmr_now();
            R.phase = P_TIMED;
            R.f = 0;
            continue;
        case P_TIMED:
            if (R.f > 0) {
                R.ft[R.f - 1] = tmr_ms(now - R.prev);
                R.prev = now;
                if (R.f >= R.cap ||
                    (R.t.frames == 0 && R.f >= R.minf && tmr_ms(now - R.t0) >= R.secs * 1000.0)) {
                    finish_test();
                    continue;
                }
            }
            {
                tmr_t a = tmr_now();
                gb.phase = GB_PHASE_TIMED;
                R.d->impl->frame(&R.t, R.f);
                R.sub[R.f] = tmr_ms(tmr_now() - a);
                R.submit += R.sub[R.f];
                R.f++;
            }
            return;
        default:                                /* the list is done: the loop ends after this frame */
            r_clear(0, 0, 0, 1);
            return;
        }
    }
}

static void app_tick(void *u)
{
    (void)u;
    if (dgk_app.key_pressed[DGK_KEY_ESCAPE])    /* Esc: this test ends as usual, then no more */
        o.aborted = 1;
}

static int app_init(void *u)
{
    const char *force = o.tier ? o.tier : getenv("GLBENCH_TIER");
    const test_def *d;
    (void)u;
    gb.w = dgk_app.width;
    gb.h = dgk_app.height;
    caps_detect(force && *force ? force : NULL);
    r_init(gb.w, gb.h);
    gb.aniso = o.preset->aniso;
    gb.samples_asked = o.samples > 0 ? o.samples : 0;
    r_tex_aniso(gb.aniso);
    dgk_log("GB-CAPS %s: tier %s (card %s%s%s), %s", caps.renderer, caps_tier_name(caps.tier),
            caps_tier_name(caps.card_tier), caps.rated ? ", rated" : "", caps.forced ? ", forced" : "", caps.card);
    header();
    memset(R.list, 0, sizeof R.list);
    R.n = R.i = 0;
    for (d = db_tests; d->id && R.n < MAX_TESTS; d++)
        if (!(d->flags & T_SUITE) && reg_selected(d, o.tests))
            R.list[R.n++] = d;
    score_reset(&R.acc, db_tests, o.tests);
    R.acc.sum = DB_SCORE_SUM;
    R.d = NULL;
    R.phase = P_NEXT;
    return 0;
}

static void app_quit(void *u)
{
    (void)u;
    if (R.phase == P_WARM || R.phase == P_TIMED)    /* the window closed mid-test */
        end_test();
    r_shutdown();
}

/* ---- Options -------------------------------------------------------------------------------------------- */
static int usage(const char *bad)
{
    fprintf(stderr, "GLBENCH: %s %s\n"
            "usage: GLBENCH [--tests ID,...|all] [--preset default|high] [--modes WxH,...] [--secs S] [--frames N]\n"
            "               [--out DIR] [--session ID] [--tier base|dx6|dx7|dx9] [--shots] [--story-shots F,...]\n"
            "               [--vsync] [--list]\n"
            "               [-mode WxH] [-colour 16|32] [-samples 2|4] [-stencil 8] [-novsync] [-fixed] [-test]\n"
            "               [-noexit] [-shot F:NAME]\n",
            bad ? "bad or incomplete option" : "", bad ? bad : "");
    return 4;                                   /* (the test shim's HX_BAD_ARGS) */
}

static int parse(int argc, char **argv)
{
    int i;
    o.tests = "all";
    o.session = "-";
    o.preset = &presets[0];
    o.colour = o.samples = o.stencil = -1;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define TAKES(name) (!strcmp(a, name) && v && ++i)
        if (TAKES("--tests")) o.tests = v;
        else if (TAKES("--preset")) {
            size_t k;
            for (k = 0; k < sizeof presets / sizeof presets[0] && strcmp(presets[k].id, v); k++)
                continue;
            if (k == sizeof presets / sizeof presets[0])
                return usage(a);
            o.preset = &presets[k];
        }
        else if (TAKES("--modes") || TAKES("-mode")) o.modes = v;
        else if (TAKES("--secs")) o.secs = atof(v);
        else if (TAKES("--frames")) o.frames = atoi(v);
        else if (TAKES("--out")) o.out = v;
        else if (TAKES("--session")) o.session = v;
        else if (TAKES("--tier")) o.tier = v;
        else if (TAKES("-colour")) o.colour = atoi(v);
        else if (TAKES("-samples")) o.samples = atoi(v);
        else if (TAKES("-stencil")) o.stencil = atoi(v);
        else if (TAKES("--story-shots")) {
            char buf[160], *tok;
            snprintf(buf, sizeof buf, "%s", v);
            for (tok = strtok(buf, ","); tok && o.nstory < MAX_STORY; tok = strtok(NULL, ","))
                o.story[o.nstory++] = atoi(tok);
        }
        else if (TAKES("-shot")) {
            if (o.nshot < MAX_SHOTS)
                o.shot[o.nshot++] = v;
        }
        else if (!strcmp(a, "--shots")) o.shots = 1;
        else if (!strcmp(a, "--vsync")) o.vsync = 1;
        else if (!strcmp(a, "-novsync")) o.vsync = 0;
        else if (!strcmp(a, "--list")) o.list = 1;
        else if (!strcmp(a, "-fixed")) o.fixed = 1;
        else if (!strcmp(a, "-test")) o.test = 1;
        else if (!strcmp(a, "-noexit")) o.noexit = 1;
        else
            return usage(a);
#undef TAKES
    }
    if (o.tier && caps_tier_parse(o.tier) < 0)
        return usage(o.tier);
    if (!o.modes)
        o.modes = o.preset->modes;
    if (o.colour < 0)
        o.colour = o.preset->colour;
    if (o.samples < 0)
        o.samples = o.preset->samples;
    if (!o.out)
        o.out = dgk_out_dir();
    return 0;
}

int main(int argc, char **argv)
{
    static const dgk_app_desc desc = { "GLBENCH", app_init, app_tick, app_draw, app_quit };
    int mw[MAX_MODES], mh[MAX_MODES], nm = 0, m, rc = parse(argc, argv);
    char buf[160], *tok;
    if (rc)
        return rc;
    if (o.list) {                               /* the registry's GLBENCH rows, in run order */
        const test_def *d;
        for (d = db_tests; d->id; d++)
            if (!(d->flags & T_SUITE))
                printf("%-8s %-8s %-5s %s\n", d->id, d->group, tier_of(d), d->what);
        return 0;
    }
    snprintf(buf, sizeof buf, "%s", o.modes);
    for (tok = strtok(buf, ","); tok && nm < MAX_MODES; tok = strtok(NULL, ","))
        if (sscanf(tok, "%dx%d", &mw[nm], &mh[nm]) == 2 && mw[nm] > 0 && mh[nm] > 0)
            nm++;
        else
            return usage(tok);
    if (tmr_init() < 0) {
        fprintf(stderr, "GLBENCH: the BIOS tick is not running\n");
        return 2;
    }
    snprintf(run_id, sizeof run_id, "%08lx", (unsigned long)(tmr_now() & 0xFFFFFFFFu));
    if (o.test)
        dgk_test_begin(DB_PROG, o.noexit);
    mkdir(o.out, 0777);                         /* (there already, usually) */
    if (res_open(o.out) < 0)
        dgk_log("GB-WARN cannot write %s" SEP "RESULTS.TXT; records go to COM1 only", o.out);
    dgk_log("GB-START %s %s, timer %s at %.0f Hz, tests %s, %d mode(s)", DB_PROG, DB_BUILD_ID, tmr_source(),
            tmr_hz(), o.tests, nm);
    for (m = 0; m < nm && !o.aborted; m++) {
        /* dgk's own options for this mode: GLBENCH's frames are its own, so no -frames or -test */
        char ms[24], cs[12], ss[12], st[12], *dv[16 + 2 * MAX_SHOTS];
        int dc = 0, k;
        snprintf(ms, sizeof ms, "%dx%d", mw[m], mh[m]);
        dv[dc++] = argv[0];
        dv[dc++] = (char *)"-mode";
        dv[dc++] = ms;
        if (o.colour > 0) {
            snprintf(cs, sizeof cs, "%d", o.colour);
            dv[dc++] = (char *)"-colour";
            dv[dc++] = cs;
        }
        if (o.samples > 0) {
            snprintf(ss, sizeof ss, "%d", o.samples);
            dv[dc++] = (char *)"-samples";
            dv[dc++] = ss;
        }
        if (o.stencil > 0) {
            snprintf(st, sizeof st, "%d", o.stencil);
            dv[dc++] = (char *)"-stencil";
            dv[dc++] = st;
        }
        if (!o.vsync)
            dv[dc++] = (char *)"-novsync";
        dv[dc++] = (char *)"-nosound";
        if (o.fixed)
            dv[dc++] = (char *)"-fixed";
        for (k = 0; k < o.nshot; k++) {
            dv[dc++] = (char *)"-shot";
            dv[dc++] = (char *)o.shot[k];
        }
        dv[dc] = NULL;
        memset(&dgk_app, 0, sizeof dgk_app);
        memset(&R, 0, sizeof R);
        R.mode_index = m;
        if (dgk_app_run(&desc, NULL, dc, dv) != 0)
            dgk_log("GB-WARN mode %s did not run", ms);
    }
    res_close();
    return o.test ? dgk_test_end() : 0;
}
