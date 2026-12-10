/* caps.h - what the card offers GLBENCH: its feature tier, the features each tier rests on, and its name for
 * the H line (docs/glosbench.md has the rules). Detected once the screen is open, from GL_EXTENSIONS and
 * GL_RENDERER; DOS-GL's planned GL_DGL_rating, where offered, gives the tier instead. */
#ifndef CAPS_H
#define CAPS_H

enum { GB_BASE, GB_DX6, GB_DX7, GB_DX9, GB_SOFT };     /* GB_SOFT: DOS-GL's software renderer, its own tier */

typedef struct gb_caps {
    int tier;                   /* in force: GB_*; lowered by GLBENCH_TIER or --tier */
    int card_tier;              /* the extensions' (or the rating's) tier, before any forcing */
    int forced;                 /* a lower tier was asked for: features above it are struck off */
    int rated;                  /* the tier came from GL_DGL_rating */
    int soft;                   /* GL_RENDERER is DOS-GL's software renderer */
    int units;                  /* texture units (1 without GL_ARB_multitexture) */
    int vbo, dre;               /* GL_ARB_vertex_buffer_object, GL_EXT_draw_range_elements */
    int dot3, cube, hw_tnl;     /* GL_ARB_texture_env_dot3, GL_ARB_texture_cube_map, GL_DGL_hw_tnl */
    int vp, fp, fbo, depth_tex; /* GL_ARB_vertex_program, _fragment_program, GL_EXT_framebuffer_object,
                                   GL_ARB_depth_texture */
    int s3tc, npot, ms;         /* GL_EXT_texture_compression_s3tc, GL_ARB_texture_non_power_of_two,
                                   GL_ARB_multisample */
    int combine, shadow, occ;   /* GL_ARB_texture_env_combine, GL_ARB_shadow, GL_ARB_occlusion_query */
    int fake_tnl;               /* GLBENCH_FAKE_TNL=1 (the host test only): the tests that need GL_DGL_hw_tnl run
                                   without it, their draws plain GL (caps.hw_tnl stays as the GL says) */
    float max_aniso;            /* GL_EXT_texture_filter_anisotropic's limit; 1 without it */
    int max_tex;                /* GL_MAX_TEXTURE_SIZE */
    char renderer[64];          /* GL_RENDERER */
    char card[48];              /* the H line's card: DOS-GL's "chip revN NMB" (as BENCHGL's), else GL_RENDERER */
    char impl[48];              /* DOS-GL's version, else GL_VERSION */
    char display[16], fit[12];  /* DOS-GL's BIOS mode shown and how the picture fits it ("?" elsewhere) */
    unsigned long vram_kb;
} gb_caps;

extern gb_caps caps;

/* After the screen opens. force: a tier name (GLBENCH_TIER, --tier) to hold the card to, or NULL. */
void caps_detect(const char *force);
int  caps_ext(const char *name);        /* GL_EXTENSIONS lists name, a whole word (and GLBENCH_NOEXT doesn't) */
const char *caps_tier_name(int tier);   /* base, dx6, dx7, dx9, sw */
int  caps_tier_parse(const char *name); /* GB_*, or -1 */
/* Whether the card meets a registry tier ("base", "dx6", "dx7", "dx9"): 1; or 0 with why = "needs_dx9:" and
 * the extensions it lacks for it, comma-separated. The software renderer meets every tier. */
int  caps_meets(const char *tier, char *why, int n);
/* The features in force, comma-separated, for the H line: mtN, vbo, dot3, cube, tnl, vp, fp, fbo, dtex, shad,
 * s3tc, npot, ms, occ, afN. */
void caps_list(char *buf, int n);

#endif
