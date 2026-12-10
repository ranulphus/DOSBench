/* caps.c - the card's feature tier (caps.h; docs/glosbench.md).
 *
 * The tiers, from GL_EXTENSIONS, highest that holds:
 *   dx9   GL_ARB_vertex_program, GL_ARB_fragment_program, GL_EXT_framebuffer_object and GL_ARB_depth_texture
 *   dx7   dx6, GL_ARB_texture_env_dot3, and GL_ARB_texture_cube_map or GL_DGL_hw_tnl (DOS-GL's Quadro2 has
 *         no cube maps; GL_ARB_vertex_buffer_object is on every DOS-GL card, so it decides nothing)
 *   dx6   GL_ARB_multitexture with 2 or more units
 *   base  anything else
 * DOS-GL's software renderer (GL_RENDERER "DOS-GL on Software") lists nearly everything but is no card: it is
 * its own tier, sw, that runs every test, and its records say so. GL_DGL_rating, once DOS-GL offers it and its
 * <GL/glext.h> defines GL_DGL_FEATURE_LEVEL, gives the tier directly: the level in tenths (RetroGPU's rating plan:
 * 91 and up dx9, 70 and up dx7, 60 and up dx6, else base; 0 the software renderer, which GL_RENDERER marks anyway);
 * the extensions still say which features a test may use. A forced tier (GLBENCH_TIER or
 * --tier) strikes off every feature above it, so the tests take their lower paths and skip what needs more. */
#include "caps.h"
#include "r.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __DJGPP__
#include <GL/dosgl.h>
#endif

gb_caps caps;

static const char *const names[] = { "base", "dx6", "dx7", "dx9", "sw" };

const char *caps_tier_name(int tier)
{
    return tier >= GB_BASE && tier <= GB_SOFT ? names[tier] : "?";
}

int caps_tier_parse(const char *s)
{
    int t;
    for (t = GB_BASE; s && t <= GB_SOFT; t++)
        if (!strcmp(s, names[t]))
            return t;
    return -1;
}

/* GLBENCH_NOEXT=name,...: extensions taken as unlisted (the host test's: a test's skip checked on a GL that has
 * them). */
static int hidden(const char *name, size_t n)
{
    const char *h = getenv("GLBENCH_NOEXT"), *p = h;
    while (p && (p = strstr(p, name)) != NULL) {
        if ((p == h || p[-1] == ',') && (p[n] == ',' || p[n] == 0))
            return 1;
        p += n;
    }
    return 0;
}

int caps_ext(const char *name)
{
    const char *ext = (const char *)glGetString(GL_EXTENSIONS), *p = ext;
    size_t n = strlen(name);
    if (hidden(name, n))
        return 0;
    while (p && (p = strstr(p, name)) != NULL) {
        if ((p == ext || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0))
            return 1;
        p += n;
    }
    return 0;
}

/* The tier the features in caps give (the rules above). */
static int tier_of_features(void)
{
    if (caps.vp && caps.fp && caps.fbo && caps.depth_tex)
        return GB_DX9;
    if (caps.units >= 2 && caps.dot3 && (caps.cube || caps.hw_tnl))
        return GB_DX7;
    return caps.units >= 2 ? GB_DX6 : GB_BASE;
}

/* GL_DGL_rating: DOS-GL's own rating of the card, preferred where offered. */
static int rated_tier(void)
{
#ifdef GL_DGL_FEATURE_LEVEL
    GLint v = -1;
    if (!caps_ext("GL_DGL_rating"))
        return -1;
    glGetIntegerv(GL_DGL_FEATURE_LEVEL, &v);
    if (glGetError() != GL_NO_ERROR || v <= 0)
        return -1;                              /* (0: the software renderer, its own tier by GL_RENDERER) */
    return v >= 91 ? GB_DX9 : v >= 70 ? GB_DX7 : v >= 60 ? GB_DX6 : GB_BASE;
#else
    return -1;
#endif
}

/* A value for a key=value field: no spaces or '='. */
static void field(char *dst, size_t n, const char *s)
{
    size_t i;
    for (i = 0; s && s[i] && i + 1 < n; i++)
        dst[i] = s[i] == ' ' || s[i] == '=' || s[i] == '\t' ? '_' : s[i];
    dst[i] = 0;
}

void caps_detect(const char *force)
{
    const char *ren = (const char *)glGetString(GL_RENDERER);
    GLint v = 0;
    int f = caps_tier_parse(force), r;
    memset(&caps, 0, sizeof caps);
    snprintf(caps.renderer, sizeof caps.renderer, "%s", ren ? ren : "?");
    caps.soft = !strcmp(caps.renderer, "DOS-GL on Software");
    caps.units = 1;
    if (caps_ext("GL_ARB_multitexture")) {
        glGetIntegerv(GL_MAX_TEXTURE_UNITS_ARB, &v);
        caps.units = v > 1 ? (int)v : 1;
    }
    caps.vbo = caps_ext("GL_ARB_vertex_buffer_object");
    caps.dre = caps_ext("GL_EXT_draw_range_elements");
    caps.dot3 = caps_ext("GL_ARB_texture_env_dot3");
    caps.cube = caps_ext("GL_ARB_texture_cube_map");
    caps.hw_tnl = caps_ext("GL_DGL_hw_tnl");
    caps.vp = caps_ext("GL_ARB_vertex_program");
    caps.fp = caps_ext("GL_ARB_fragment_program");
    caps.fbo = caps_ext("GL_EXT_framebuffer_object");
    caps.depth_tex = caps_ext("GL_ARB_depth_texture");
    caps.s3tc = caps_ext("GL_EXT_texture_compression_s3tc") && caps_ext("GL_ARB_texture_compression");
    caps.npot = caps_ext("GL_ARB_texture_non_power_of_two");
    caps.ms = caps_ext("GL_ARB_multisample");
    caps.combine = caps_ext("GL_ARB_texture_env_combine");
    caps.shadow = caps_ext("GL_ARB_shadow");
    caps.occ = caps_ext("GL_ARB_occlusion_query");
    caps.fake_tnl = getenv("GLBENCH_FAKE_TNL") && !strcmp(getenv("GLBENCH_FAKE_TNL"), "1");
    caps.max_aniso = 1.0f;
    if (caps_ext("GL_EXT_texture_filter_anisotropic")) {
        GLfloat a = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &a);
        caps.max_aniso = a > 1.0f ? a : 1.0f;
    }
    v = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &v);
    caps.max_tex = (int)v;
    r = rated_tier();
    caps.rated = r >= 0;
    caps.card_tier = caps.rated ? r : caps.soft ? GB_SOFT : tier_of_features();
    caps.tier = caps.card_tier;
    if (f >= GB_BASE && f < GB_SOFT && (f < caps.tier || caps.tier == GB_SOFT)) {
        caps.forced = 1;
        caps.tier = f;
        if (f < GB_DX9)
            caps.vp = caps.fp = caps.fbo = caps.depth_tex = caps.shadow = 0;
        if (f < GB_DX7)
            caps.dot3 = caps.cube = caps.hw_tnl = caps.fake_tnl = 0;
        if (f < GB_DX6)
            caps.units = 1, caps.combine = 0;
    }
    while (glGetError() != GL_NO_ERROR)          /* (a query a GL lacks: nothing left behind) */
        continue;
#ifdef __DJGPP__
    {
        const DGLDeviceInfo *d = dglGetDeviceInfo();
        char c[64];
        field(caps.impl, sizeof caps.impl, dglVersion());
        if (d) {
            snprintf(c, sizeof c, "%s rev%u %luMB", d->chip_name, d->revision, d->vram_bytes >> 20);
            field(caps.card, sizeof caps.card, c);
            snprintf(caps.display, sizeof caps.display, "%dx%d", d->display_width, d->display_height);
            field(caps.fit, sizeof caps.fit, d->fit ? d->fit : "?");
            caps.vram_kb = d->vram_bytes / 1024;
        }
    }
#else
    field(caps.impl, sizeof caps.impl, (const char *)glGetString(GL_VERSION));
#endif
    if (!caps.card[0])
        field(caps.card, sizeof caps.card, caps.renderer);
    if (!caps.display[0])
        strcpy(caps.display, "?");
    if (!caps.fit[0])
        strcpy(caps.fit, "?");
}

int caps_meets(const char *tier, char *why, int n)
{
    int t = caps_tier_parse(tier), k = 0, k0;
    why[0] = 0;
    if (t < 0) {
        snprintf(why, (size_t)n, "unknown_tier_%s", tier);
        return 0;
    }
    if (caps.tier == GB_SOFT || t <= caps.tier)
        return 1;
#define MISSING(cond, ext) \
    if (!(cond) && k < n) \
        k += snprintf(why + k, (size_t)(n - k), "%s%s", k > k0 ? "," : "", ext)
    k = k0 = snprintf(why, (size_t)n, "needs_%s:", names[t]);
    if (t == GB_DX9) {
        MISSING(caps.vp, "GL_ARB_vertex_program");
        MISSING(caps.fp, "GL_ARB_fragment_program");
        MISSING(caps.fbo, "GL_EXT_framebuffer_object");
        MISSING(caps.depth_tex, "GL_ARB_depth_texture");
    } else {
        MISSING(caps.units >= 2, "GL_ARB_multitexture");
        if (t == GB_DX7) {
            MISSING(caps.dot3, "GL_ARB_texture_env_dot3");
            MISSING(caps.cube || caps.hw_tnl, "GL_ARB_texture_cube_map|GL_DGL_hw_tnl");
        }
    }
#undef MISSING
    return 0;
}

void caps_list(char *buf, int n)
{
    int k = snprintf(buf, (size_t)n, "mt%d", caps.units);
#define ADD(cond, name) \
    if ((cond) && k < n) \
        k += snprintf(buf + k, (size_t)(n - k), ",%s", name)
    ADD(caps.vbo, "vbo");
    ADD(caps.dot3, "dot3");
    ADD(caps.cube, "cube");
    ADD(caps.hw_tnl, "tnl");
    ADD(caps.vp, "vp");
    ADD(caps.fp, "fp");
    ADD(caps.fbo, "fbo");
    ADD(caps.depth_tex, "dtex");
    ADD(caps.shadow, "shad");
    ADD(caps.s3tc, "s3tc");
    ADD(caps.npot, "npot");
    ADD(caps.ms, "ms");
    ADD(caps.occ, "occ");
#undef ADD
    if (caps.max_aniso > 1.0f && k < n)
        snprintf(buf + k, (size_t)(n - k), ",af%d", (int)caps.max_aniso);
}
