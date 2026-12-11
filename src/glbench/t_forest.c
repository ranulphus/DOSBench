/* t_forest.c - GFORS, "Forest": GLBENCH's DX9-tier game test (docs/tests.md). A forest valley on an early misty
 * morning, made on the host by tools/gen/forestgen.c (GFORS.PAK beside the program; gfors.h), walked west for 40 s
 * at 25 story frames a second with the low sun behind: by the stream in the mist, up through the trees to a sunlit
 * clearing and a ruined chapel, over a stile, down to the footbridge, up a fall into the sun, beams across the
 * stream, then up over the canopy to look down the valley. Frame n is a pure function of n, the wind's sway too.
 *
 * The DX9 tier's features, all through ARB programs (gfprog.c):
 *   shadows     the sun's depth map (a framebuffer object, 1024 x 1024, a depth texture), drawn from the sun round
 *               where the camera looks; compared in the fragment programs, four samples softened
 *   instancing  trees, ferns and patches of grass and meadow: one model copied eight times in its buffers, each
 *               copy's slot picking its instance's place, turn, size and tint from the program's local parameters
 *               (no ARL), the wind's sway in the vertex program; three levels of detail for the trees
 *   surfaces    per-pixel sun with normal maps on bark, rock and stone, moss on what faces up, wet rocks' glint
 *               by the stream; the ground's mix of grass, moss, rock and litter under a macro texture; leaves lit
 *               through from behind; the stream's ripples, its reflection of the sky and banks, the sun's glint
 *   mist        in the vertex programs: denser low in the valley, warm towards the sun; the far land and its far
 *               trees fade into it; the sky's horizon is its colour
 *   god rays    the sun and what hides it drawn small into a framebuffer object, blurred towards the sun twice,
 *               added over the frame; light shafts: slices through the mist lit where the shadow map lets the sun
 *               reach, beams between the trunks from whatever side the sun stands
 *   foliage     alpha to coverage where the screen has samples (-samples 4, the high preset), else alpha test
 * Two depth ranges (the far land, then the valley) so a 16-bit depth buffer holds both. Records draws, triangles,
 * which programs took their cheaper variant (lite, a mask: ground, solid, leaf, water) and the samples. */
#include "gb.h"
#include "gfors.h"
#include "gfprog.h"
#include "dgk/app.h"
#include "dgk/gfx.h"
#include "dgk/log.h"
#include "dgk/pak.h"
#include "dgk/path.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAPTURE 875                     /* the fixed frame: a look south across the stream, shafts between the trunks */
#define NEAR_Z 0.35f
#define NEAR_FAR 440.0f                 /* the valley's depth range */
#define FAR_NEAR 30.0f                  /* the far land's */
#define FAR_FAR 3400.0f
#define TREE_NEAR GF_TREE_NEAR          /* trees: the full model nearer, the plainer one to TREE_MID, then cards */
#define TREE_MID GF_TREE_MID
#define CARD_GROW 6.0f                  /* the cards grow in over the mid model's last metres */
#define SHADOW_MID 18.0f                /* the shadow map's trees: the plain model nearer, cards further */
#define RAYS_MID 4.0f                   /* the god rays' occluders: cards (their silhouettes are what counts) */
#define FERN_END 28.0f
#define GRASS_END 21.0f
#define SHADOW_N 1024
#define RAYS_N 256
#define NMODELS GF_MOD_COUNT
#define MAX_LIST 4096
#define NMOTES 520
#define MOTE_BOX 14.0f                  /* the motes' box round the eye */
#define SHAFT_GAIN 0.72f                /* the light shafts' strength (their mist thins twice as fast with height) */
#define NSLICE 14                       /* their slices */
#define NSPRAY 160                      /* spray at the falls */
#define NBIRDS 6

#ifndef GL_SAMPLE_ALPHA_TO_COVERAGE_ARB
#define GL_SAMPLE_ALPHA_TO_COVERAGE_ARB 0x809E
#endif
#ifndef GL_READ_FRAMEBUFFER_EXT
#define GL_READ_FRAMEBUFFER_EXT 0x8CA8
#define GL_DRAW_FRAMEBUFFER_EXT 0x8CA9
#endif
#ifndef GL_MAX_TEXTURE_IMAGE_UNITS_ARB
#define GL_MAX_TEXTURE_IMAGE_UNITS_ARB 0x8872
#endif
#ifndef GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB
#define GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB 0x88B6
#endif

typedef struct gmesh {
    GLuint vbo, ibo;
    gf_vtx *v;                          /* (the CPU's copy where there are no buffer objects) */
    uint16_t *ix;
    int nv, ni, per_ni;                 /* a model's: indices a copy */
    int kind, mat, model, flags, chunk;
    float lo[3], hi[3];
} gmesh;

typedef struct forest {
    gf_head head;
    gmesh *m;                           /* the static meshes */
    int nm;
    gmesh mod[NMODELS][2];              /* the instanced models (GF_MOD_* + 3 level for trees), bark and leaf parts */
    gf_inst *in;
    int nin;
    gf_key keys[GF_NKEYS];
    GLuint tex[GF_T_COUNT];
    GLuint vp[GF_VP_COUNT], fp[GF_FP_COUNT];
    int lite;                           /* the families on their cheaper variant (bit GF_FP_*) */
    float chunk_lo[GF_CX * GF_CZ][3], chunk_hi[GF_CX * GF_CZ][3];   /* the detailed land's chunks' bounds */
    float block_near[GF_CX * GF_CZ / 4];    /* per frame: each 2 x 2 block's nearest chunk to the eye */
    r_rt shadow, rays[2];
    GLuint ms_fb, ms_col, ms_depth;     /* a multisampled framebuffer where the screen has no samples */
    int samples, a2c;
    GLuint bound[8];
    /* GL functions past r.c's */
    void (APIENTRY *get_programiv)(GLenum target, GLenum pname, GLint *v);
    void (APIENTRY *rb_multisample)(GLenum target, GLsizei samples, GLenum fmt, GLsizei w, GLsizei h);
    void (APIENTRY *blit)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
    /* per frame */
    int list[NMODELS][MAX_LIST], nlist[NMODELS];
    float fade[MAX_LIST * 2];
    gf_vtx motes[NMOTES * 4];
    uint16_t mote_ix[NMOTES * 6];
    gf_vtx slices[NSLICE * 4], spray[NSPRAY * 4];
    uint16_t slice_ix[NSLICE * 6], spray_ix[NSPRAY * 6];
    float bird_v[NBIRDS * 7][3];
    uint16_t bird_ix[NBIRDS * 9];
    /* the timed frames' work */
    double draws_sum;
    int frames, draws_max, tris_max, log;
    unsigned long f_draws, f_tris;
    unsigned long cat[16][2];           /* GFORS_LOG: tris and draws by what (CAT_*) */
} forest;
enum { CAT_SHADOW, CAT_RAYS, CAT_SKY, CAT_FAR, CAT_GROUND, CAT_SOLID, CAT_BARK, CAT_LEAF, CAT_CARDS, CAT_PLANTS,
       CAT_WATER, CAT_SHAFTS, CAT_REST, CAT_N };
static const char *const cat_names[CAT_N] = { "shadow", "rays", "sky", "far", "ground", "solid", "bark", "leaf",
                                              "cards", "plants", "water", "shafts", "rest" };
/* GFORS_SKIP (a test switch, never in a scored run: the picture is wrong): passes left out, to measure what each
 * costs a card: 1 the shadow map (the programs read the last one), 2 the god rays, 4 the light shafts, 8 the mist
 * banks. The T line's note says skip=. */
enum { GF_SKIP_SHADOW = 1, GF_SKIP_RAYS = 2, GF_SKIP_SHAFTS = 4, GF_SKIP_MIST = 8 };
static int gf_skip(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("GFORS_SKIP");
        v = e && *e ? (int)strtol(e, NULL, 0) & 15 : 0;
    }
    return v;
}

static void mark(forest *s, int c)          /* the work since the last mark goes to c */
{
    static unsigned long t0, d0;
    if (c < 0) {
        t0 = s->f_tris, d0 = s->f_draws;
        return;
    }
    s->cat[c][0] += s->f_tris - t0, s->cat[c][1] += s->f_draws - d0;
    t0 = s->f_tris, d0 = s->f_draws;
}

static float maxf(float a, float b) { return a > b ? a : b; }   /* (DJGPP's libm has no fmaxf) */

/* ---- GL helpers --------------------------------------------------------------------------------------------- */
static void bind(forest *s, int unit, GLuint tex)
{
    if (s->bound[unit] == tex)
        return;
    rgl.active_texture(GL_TEXTURE0_ARB + (GLenum)unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    s->bound[unit] = tex;
}

static void use(forest *s, int vp, int fp)
{
    if (vp >= 0) {
        glEnable(GL_VERTEX_PROGRAM_ARB);
        rgl.bind_program(GL_VERTEX_PROGRAM_ARB, s->vp[vp]);
    } else
        glDisable(GL_VERTEX_PROGRAM_ARB);
    if (fp >= 0) {
        glEnable(GL_FRAGMENT_PROGRAM_ARB);
        rgl.bind_program(GL_FRAGMENT_PROGRAM_ARB, s->fp[fp]);
    } else
        glDisable(GL_FRAGMENT_PROGRAM_ARB);
}

static void venv(int i, float x, float y, float z, float w)
{
    GLfloat v[4];
    v[0] = x, v[1] = y, v[2] = z, v[3] = w;
    rgl.program_env_4fv(GL_VERTEX_PROGRAM_ARB, (GLuint)i, v);
}

static void fenv(int i, float x, float y, float z, float w)
{
    GLfloat v[4];
    v[0] = x, v[1] = y, v[2] = z, v[3] = w;
    rgl.program_env_4fv(GL_FRAGMENT_PROGRAM_ARB, (GLuint)i, v);
}

/* the arrays from a mesh's buffer (or its CPU copy): position, normal, colour, uv (set 0), aux (set 1) */
static void arrays_of(const gmesh *g)
{
    const char *b = g->vbo ? NULL : (const char *)g->v;
    const GLsizei st = (GLsizei)sizeof(gf_vtx);
    if (rgl.bind_buffer) {
        rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, g->vbo);
        rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, g->ibo);
    }
    glVertexPointer(3, GL_FLOAT, st, b + 0);
    glNormalPointer(GL_FLOAT, st, b + 12);
    glColorPointer(4, GL_UNSIGNED_BYTE, st, b + 24);
    rgl.client_active_texture(GL_TEXTURE0_ARB);
    glTexCoordPointer(2, GL_FLOAT, st, b + 28);
    rgl.client_active_texture(GL_TEXTURE1_ARB);
    glTexCoordPointer(4, GL_FLOAT, st, b + 36);
}

static void draw_n(forest *s, const gmesh *g, int ni)
{
    const char *ix = g->ibo ? NULL : (const char *)g->ix;
    if (ni <= 0)
        return;
    if (rgl.draw_range_elements)
        rgl.draw_range_elements(GL_TRIANGLES, 0, (GLuint)(g->nv - 1), ni, GL_UNSIGNED_SHORT, ix);
    else
        glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_SHORT, ix);
    dgk_gfx_tris += (uint32_t)(ni / 3);
    dgk_gfx_draws++;
    s->f_draws++;
    s->f_tris += (unsigned long)(ni / 3);
}

static void draw_mesh(forest *s, const gmesh *g)
{
    arrays_of(g);
    draw_n(s, g, g->ni);
}

static int upload_mesh(gmesh *g, const gf_vtx *v, int nv, const uint16_t *ix, int ni)
{
    g->nv = nv, g->ni = ni;
    g->v = (gf_vtx *)malloc((size_t)nv * sizeof *v + 1);
    g->ix = (uint16_t *)malloc((size_t)ni * sizeof *ix + 2);
    if (!g->v || !g->ix)
        return -1;
    memcpy(g->v, v, (size_t)nv * sizeof *v);
    memcpy(g->ix, ix, (size_t)ni * sizeof *ix);
    if (caps.vbo && nv && ni) {
        GLuint b[2] = { 0, 0 };
        rgl.gen_buffers(2, b);
        rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, b[0]);
        rgl.buffer_data(GL_ARRAY_BUFFER_ARB, (GLsizeiptrARB)nv * (GLsizeiptrARB)sizeof *v, v, GL_STATIC_DRAW_ARB);
        rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, b[1]);
        rgl.buffer_data(GL_ELEMENT_ARRAY_BUFFER_ARB, (GLsizeiptrARB)ni * 2, ix, GL_STATIC_DRAW_ARB);
        rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
        rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
        if (glGetError() != GL_NO_ERROR) {
            rgl.delete_buffers(2, b);
            return -1;
        }
        g->vbo = b[0], g->ibo = b[1];
        free(g->v), free(g->ix);
        g->v = NULL, g->ix = NULL;
    }
    return 0;
}

static void free_mesh(gmesh *g)
{
    if (g->vbo || g->ibo) {
        GLuint b[2];
        b[0] = g->vbo, b[1] = g->ibo;
        rgl.delete_buffers(2, b);
    }
    free(g->v);
    free(g->ix);
    memset(g, 0, sizeof *g);
}

/* ---- Textures --------------------------------------------------------------------------------------------- */
static void filters(int mip)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    if (mip && gb.aniso > 1.0f && caps.max_aniso > 1.0f)
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, gb.aniso < caps.max_aniso ? gb.aniso : caps.max_aniso);
}

/* a cut-out with its coverage kept at every level: each level's alpha scaled so that as many texels pass 0.5 as in
 * the level above (foliage keeps its density in the distance under the alpha test) */
static GLuint upload_cutout(const uint8_t *rgba, int w, int h)
{
    GLuint t = 0;
    uint8_t *cur = (uint8_t *)malloc((size_t)w * h * 4), *nxt = (uint8_t *)malloc((size_t)w * h);
    long k, n = (long)w * h, pass0 = 0;
    int level = 0;
    if (!cur || !nxt) {
        free(cur), free(nxt);
        return 0;
    }
    memcpy(cur, rgba, (size_t)n * 4);
    for (k = 0; k < n; k++)
        pass0 += cur[k * 4 + 3] >= 128;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (;;) {
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, cur);
        r_tex_bytes += (unsigned long)w * (unsigned long)h * 4;
        if (w == 1 && h == 1)
            break;
        {
            int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1, x, y, c;
            float want = (float)pass0 / (float)n, lo = 0.5f, hi = 4.0f, sc = 1.0f;
            int it;
            for (y = 0; y < nh; y++)
                for (x = 0; x < nw; x++)
                    for (c = 0; c < 4; c++) {
                        int x0 = x * 2, y0 = y * 2, x1 = x0 + (w > 1), y1 = y0 + (h > 1);
                        nxt[(y * nw + x) * 4 + c] = (uint8_t)((cur[(y0 * w + x0) * 4 + c] + cur[(y0 * w + x1) * 4 + c] +
                                                               cur[(y1 * w + x0) * 4 + c] + cur[(y1 * w + x1) * 4 + c] + 2) / 4);
                    }
            for (it = 0; it < 12; it++) {       /* the alpha's scale that passes as many as level 0 did */
                long pass = 0, m = (long)nw * nh;
                sc = 0.5f * (lo + hi);
                for (k = 0; k < m; k++)
                    pass += nxt[k * 4 + 3] * sc >= 127.5f;
                if ((float)pass / (float)m < want)
                    lo = sc;
                else
                    hi = sc;
            }
            for (k = 0; k < (long)nw * nh; k++) {
                float a = nxt[k * 4 + 3] * sc;
                nxt[k * 4 + 3] = (uint8_t)(a > 255 ? 255 : a);
            }
            memcpy(cur, nxt, (size_t)nw * nh * 4);
            w = nw, h = nh, level++;
        }
    }
    filters(1);
    free(cur);
    free(nxt);
    return t;
}

static GLuint upload_image(const uint8_t *base, const gf_image *im)
{
    const uint8_t *src = base + im->offset;
    size_t n = (size_t)im->w * im->h, k;
    uint8_t *rgba = (uint8_t *)malloc(n * 4);
    GLuint t;
    int flags = 0;
    if (!rgba)
        return 0;
    for (k = 0; k < n; k++) {
        rgba[k * 4] = src[k * im->bpp], rgba[k * 4 + 1] = src[k * im->bpp + 1], rgba[k * 4 + 2] = src[k * im->bpp + 2];
        rgba[k * 4 + 3] = im->bpp == 4 ? src[k * im->bpp + 3] : 255;
    }
    if (im->flags & GF_IMG_CUTOUT) {
        t = upload_cutout(rgba, im->w, im->h);
        free(rgba);
        return t;
    }
    if (im->flags & GF_IMG_MIPMAP)
        flags |= R_TEX_MIPMAP | R_TEX_TRILINEAR;
    if (im->flags & GF_IMG_CLAMP)
        flags |= R_TEX_CLAMP;
    if ((im->flags & GF_IMG_DXT) && !(im->flags & GF_IMG_NORMAL))
        flags |= R_TEX_DXT1;
    t = r_tex_make(rgba, im->w, im->h, flags);
    free(rgba);
    return t;
}

/* ---- Programs ----------------------------------------------------------------------------------------------- */
/* a fragment program, its cheaper variant where the full one is past the card's native limits (or GFORS_LITE asks) */
static int load_fp(forest *s, tctx *t, int f, int force_lite)
{
    int lite = f < GF_FP_LITE_FAMILIES && force_lite;
    for (;;) {
        GLuint p = r_prog_make(GL_FRAGMENT_PROGRAM_ARB, gf_fp_text(f, lite), gf_fp_name(f));
        GLint native = 1;
        if (p && s->get_programiv) {
            rgl.bind_program(GL_FRAGMENT_PROGRAM_ARB, p);
            s->get_programiv(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB, &native);
            rgl.bind_program(GL_FRAGMENT_PROGRAM_ARB, 0);
        }
        if (p && (native || lite || f >= GF_FP_LITE_FAMILIES)) {
            if (!native)
                dgk_log("GB-WARN GFORS %s%s past the card's native limits", gf_fp_name(f), lite ? " (lite)" : "");
            s->fp[f] = p;
            if (lite)
                s->lite |= 1 << f;
            return 0;
        }
        if (p)
            r_prog_free(&p);
        if (lite || f >= GF_FP_LITE_FAMILIES) {
            snprintf(t->note, sizeof t->note, "why=prog_%s", gf_fp_name(f));
            return -1;
        }
        lite = 1;                               /* the cheaper one */
    }
}

/* ---- Loading ------------------------------------------------------------------------------------------------ */
static int load(forest *s, tctx *t)
{
    dgk_pak pak;
    const gf_head *h;
    const gf_mesh *ms;
    const gf_vtx *vx;
    const uint16_t *ix;
    const uint8_t *im;
    const gf_inst *in;
    const gf_key *ks;
    uint32_t sz[7];
    int k;
    if (dgk_pak_load(&pak, dgk_path(DGK_DATA, GF_PACK)) != 0) {
        snprintf(t->note, sizeof t->note, "why=no_%s", GF_PACK);
        return -1;
    }
    h = (const gf_head *)dgk_pak_section(&pak, GF_SEC_HEAD, &sz[0]);
    ms = (const gf_mesh *)dgk_pak_section(&pak, GF_SEC_MESHES, &sz[1]);
    vx = (const gf_vtx *)dgk_pak_section(&pak, GF_SEC_VERTS, &sz[2]);
    ix = (const uint16_t *)dgk_pak_section(&pak, GF_SEC_INDICES, &sz[3]);
    im = (const uint8_t *)dgk_pak_section(&pak, GF_SEC_IMAGES, &sz[4]);
    in = (const gf_inst *)dgk_pak_section(&pak, GF_SEC_INSTS, &sz[5]);
    ks = (const gf_key *)dgk_pak_section(&pak, GF_SEC_CAMERA, &sz[6]);
    if (!h || !ms || !vx || !ix || !im || !in || !ks || sz[0] < sizeof *h || h->version != GF_VERSION ||
        sz[1] < h->nmeshes * sizeof *ms || sz[2] < h->nverts * sizeof *vx || sz[3] < h->nindices * 2 ||
        sz[4] < GF_T_COUNT * sizeof(gf_image) || sz[5] < h->ninsts * sizeof *in || sz[6] < sizeof s->keys) {
        dgk_pak_free(&pak);
        snprintf(t->note, sizeof t->note, "why=bad_%s", GF_PACK);
        return -1;
    }
    s->head = *h;
    memcpy(s->keys, ks, sizeof s->keys);
    s->nin = (int)h->ninsts;
    s->in = (gf_inst *)malloc((size_t)s->nin * sizeof *in + 1);
    s->m = (gmesh *)calloc(h->nmeshes + 1, sizeof *s->m);
    if (!s->in || !s->m) {
        dgk_pak_free(&pak);
        return -1;
    }
    memcpy(s->in, in, (size_t)s->nin * sizeof *in);
    for (k = 0; k < GF_T_COUNT; k++)
        if (!(s->tex[k] = upload_image(im, (const gf_image *)im + k)))
            break;
    for (k = 0; k < (int)h->nmeshes; k++) {
        const gf_mesh *g = &ms[k];
        if (g->first_vertex + g->nverts > h->nverts || g->first_index + g->nindices > h->nindices)
            break;
        if (g->kind == GF_K_STATIC) {
            gmesh *o = &s->m[s->nm];
            if (!g->nindices)
                continue;
            if (upload_mesh(o, vx + g->first_vertex, (int)g->nverts, ix + g->first_index, (int)g->nindices) < 0)
                break;
            o->kind = g->kind, o->mat = g->mat, o->flags = g->flags, o->chunk = g->chunk;
            memcpy(o->lo, g->lo, sizeof o->lo);
            memcpy(o->hi, g->hi, sizeof o->hi);
            if (g->mat == GF_M_GROUND && !(g->flags & (GF_MF_LOD1 | GF_MF_LOD2)) && g->chunk >= 0 &&
                g->chunk < GF_CX * GF_CZ) {
                memcpy(s->chunk_lo[g->chunk], g->lo, sizeof g->lo);
                memcpy(s->chunk_hi[g->chunk], g->hi, sizeof g->hi);
            }
            s->nm++;
        } else if (g->model < NMODELS && g->mat < 2 && g->nindices) {
            /* a model: GF_SLOTS copies, each its slot in aux[0], its indices after the last's */
            int nv = (int)g->nverts, ni = (int)g->nindices, c, i;
            gf_vtx *v = (gf_vtx *)malloc((size_t)nv * GF_SLOTS * sizeof *v);
            uint16_t *x = (uint16_t *)malloc((size_t)ni * GF_SLOTS * 2);
            gmesh *o = &s->mod[g->model][g->mat];
            int rc;
            if (!v || !x || nv * GF_SLOTS > 65535) {
                free(v), free(x);
                break;
            }
            for (c = 0; c < GF_SLOTS; c++) {
                memcpy(v + c * nv, vx + g->first_vertex, (size_t)nv * sizeof *v);
                for (i = 0; i < nv; i++)
                    v[c * nv + i].aux[0] = (float)c;
                for (i = 0; i < ni; i++)
                    x[c * ni + i] = (uint16_t)(ix[g->first_index + i] + c * nv);
            }
            rc = upload_mesh(o, v, nv * GF_SLOTS, x, ni * GF_SLOTS);
            free(v), free(x);
            if (rc < 0)
                break;
            o->per_ni = ni;
            o->kind = g->kind, o->mat = g->mat, o->model = g->model, o->flags = g->flags;
            memcpy(o->lo, g->lo, sizeof o->lo);
            memcpy(o->hi, g->hi, sizeof o->hi);
        }
    }
    dgk_pak_free(&pak);
    if (k < (int)s->head.nmeshes || !s->tex[GF_T_COUNT - 1]) {
        snprintf(t->note, sizeof t->note, "why=load_%s", GF_PACK);
        return -1;
    }
    return 0;
}

/* ---- Setup -------------------------------------------------------------------------------------------------- */
static void motes_make(forest *s)
{
    uint32_t r = 12345u;
    int k, c;
    for (k = 0; k < NMOTES; k++) {
        float p[3], size;
        for (c = 0; c < 3; c++) {
            r = r * 1664525u + 1013904223u;
            p[c] = (float)(r >> 8) / 16777216.0f * MOTE_BOX;
        }
        r = r * 1664525u + 1013904223u;
        size = 0.6f + 0.8f * (float)(r >> 8) / 16777216.0f;
        for (c = 0; c < 4; c++) {
            gf_vtx *v = &s->motes[k * 4 + c];
            memset(v, 0, sizeof *v);
            memcpy(v->pos, p, sizeof p);
            v->aux[0] = c == 0 || c == 3 ? -1.0f : 1.0f;
            v->aux[1] = c >= 2 ? 1.0f : -1.0f;
            v->aux[3] = size;
            v->uv[0] = c == 0 || c == 3 ? 0.0f : 1.0f;
            v->uv[1] = c >= 2 ? 1.0f : 0.0f;
            v->rgba[0] = v->rgba[1] = v->rgba[2] = v->rgba[3] = 255;
        }
        s->mote_ix[k * 6] = (uint16_t)(k * 4), s->mote_ix[k * 6 + 1] = (uint16_t)(k * 4 + 1);
        s->mote_ix[k * 6 + 2] = (uint16_t)(k * 4 + 2), s->mote_ix[k * 6 + 3] = (uint16_t)(k * 4);
        s->mote_ix[k * 6 + 4] = (uint16_t)(k * 4 + 2), s->mote_ix[k * 6 + 5] = (uint16_t)(k * 4 + 3);
    }
}

/* spray at the falls: particles in the plunge pools, rising and drifting downstream (vp_spray) */
static void spray_make(forest *s)
{
    uint32_t r = 54321u;
    int k, c;
#define RND() (r = r * 1664525u + 1013904223u, (float)(r >> 8) / 16777216.0f)
    for (k = 0; k < NSPRAY; k++) {
        const float *fl = gf_falls[k % 5 < 3 ? 1 : k % 5 == 3 ? 0 : 2];
        float x = fl[0] - 0.25f - 1.8f * RND(), p[3], vel[3], size = (0.12f + 0.16f * RND()) * (0.6f + 0.4f * fl[1]), ph = RND();
        p[0] = x, p[1] = gf_floor_y(fl[0] - 1.0f) - GF_WATER_DROP + 0.15f * RND(), p[2] = gf_stream_z(x) + (RND() * 2 - 1) * 1.9f;
        vel[0] = -(0.4f + 0.9f * RND()), vel[1] = (0.35f + 0.8f * RND()) * fl[1], vel[2] = (RND() * 2 - 1) * 0.3f;
        for (c = 0; c < 4; c++) {
            gf_vtx *v = &s->spray[k * 4 + c];
            memset(v, 0, sizeof *v);
            memcpy(v->pos, p, sizeof p);
            memcpy(v->nrm, vel, sizeof vel);
            v->aux[0] = c == 0 || c == 3 ? -1.0f : 1.0f;
            v->aux[1] = c >= 2 ? 1.0f : -1.0f;
            v->aux[2] = ph;
            v->aux[3] = size;
            v->uv[0] = c == 0 || c == 3 ? 0.0f : 1.0f;
            v->uv[1] = c >= 2 ? 1.0f : 0.0f;
            v->rgba[0] = v->rgba[1] = v->rgba[2] = v->rgba[3] = 255;
        }
        for (c = 0; c < 6; c++)
            s->spray_ix[k * 6 + c] = (uint16_t)(k * 4 + (c == 0 || c == 3 ? 0 : c == 1 ? 1 : c == 5 ? 3 : 2));
    }
    for (k = 0; k < NSLICE; k++)                /* the light shafts' slices: a quad each, filled each frame */
        for (c = 0; c < 6; c++)
            s->slice_ix[k * 6 + c] = (uint16_t)(k * 4 + (c == 0 || c == 3 ? 0 : c == 1 ? 1 : c == 5 ? 3 : 2));
#undef RND
}

static int forest_setup(tctx *t)
{
    forest *s = (forest *)calloc(1, sizeof *s);
    const char *lite = getenv("GFORS_LITE");
    GLint units = 0;
    int k;
    t->p = s;
    if (!s)
        return -1;
    if (!caps.vp || !caps.fp || !caps.fbo || !caps.depth_tex)        /* (struck off by a forced tier: the runner
                                                                       * skips the test before this) */
        return gb_skip(t, "dx9");
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS_ARB, &units);
    if (units < 7) {
        snprintf(t->note, sizeof t->note, "why=needs_7_image_units:%d", (int)units);
        return 1;
    }
    *(void **)&s->get_programiv = dgk_gl_proc("glGetProgramivARB");
    if (load(s, t) < 0)
        return -1;
    for (k = 0; k < GF_VP_COUNT; k++)
        if (!(s->vp[k] = r_prog_make(GL_VERTEX_PROGRAM_ARB, gf_vp_text(k), gf_vp_name(k)))) {
            snprintf(t->note, sizeof t->note, "why=prog_%s", gf_vp_name(k));
            return -1;
        }
    for (k = 0; k < GF_FP_COUNT; k++) {
        int force = lite && *lite ? (int)strtol(lite, NULL, 0) : 0;
        if (force == 1)                         /* GFORS_LITE=1: every family's cheaper variant */
            force = (1 << GF_FP_LITE_FAMILIES) - 1;
        if (load_fp(s, t, k, force >> k & 1) < 0)
            return -1;
    }
    if (r_rt_make_depth(&s->shadow, SHADOW_N, SHADOW_N) < 0 || r_rt_make(&s->rays[0], RAYS_N, RAYS_N) < 0 ||
        r_rt_make(&s->rays[1], RAYS_N, RAYS_N) < 0) {
        snprintf(t->note, sizeof t->note, "why=render_targets");
        return -1;
    }
    /* the samples: the screen's; else, where asked for and the GL has them, a multisampled framebuffer of the
     * screen's size blitted to it (Mesa's llvmpipe on the host; a card without a multisampled screen) */
    s->samples = dgk_app.samples;
    if (!s->samples && gb.samples_asked > 0 && caps_ext("GL_EXT_framebuffer_multisample") &&
        caps_ext("GL_EXT_framebuffer_blit")) {
        GLenum st;
        *(void **)&s->rb_multisample = dgk_gl_proc("glRenderbufferStorageMultisampleEXT");
        *(void **)&s->blit = dgk_gl_proc("glBlitFramebufferEXT");
        if (s->rb_multisample && s->blit) {
            rgl.gen_framebuffers(1, &s->ms_fb);
            rgl.gen_renderbuffers(1, &s->ms_col);
            rgl.gen_renderbuffers(1, &s->ms_depth);
            rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, s->ms_fb);
            rgl.bind_renderbuffer(GL_RENDERBUFFER_EXT, s->ms_col);
            s->rb_multisample(GL_RENDERBUFFER_EXT, gb.samples_asked, GL_RGBA8, gb.w, gb.h);
            rgl.framebuffer_renderbuffer(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, s->ms_col);
            rgl.bind_renderbuffer(GL_RENDERBUFFER_EXT, s->ms_depth);
            s->rb_multisample(GL_RENDERBUFFER_EXT, gb.samples_asked, GL_DEPTH_COMPONENT24_ARB, gb.w, gb.h);
            rgl.framebuffer_renderbuffer(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, s->ms_depth);
            st = rgl.check_framebuffer_status(GL_FRAMEBUFFER_EXT);
            rgl.bind_renderbuffer(GL_RENDERBUFFER_EXT, 0);
            rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, 0);
            if (st == GL_FRAMEBUFFER_COMPLETE_EXT) {
                GLint got = 0;
                rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, s->ms_fb);
                glGetIntegerv(GL_SAMPLES_ARB, &got);
                rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, 0);
                s->samples = got > 0 ? (int)got : gb.samples_asked;
            } else {
                dgk_log("GB-RT GFORS multisampled framebuffer incomplete (%04x): no samples", (unsigned)st);
                rgl.delete_framebuffers(1, &s->ms_fb);
                rgl.delete_renderbuffers(1, &s->ms_col);
                rgl.delete_renderbuffers(1, &s->ms_depth);
                s->ms_fb = s->ms_col = s->ms_depth = 0;
            }
        }
        while (glGetError() != GL_NO_ERROR)
            continue;
    }
    s->a2c = s->samples > 0;
    motes_make(s);
    spray_make(s);
    s->log = getenv("GFORS_LOG") && atoi(getenv("GFORS_LOG")) > 0;
    t->frames = GF_FRAMES;
    t->capture_frame = CAPTURE;
    snprintf(t->note, sizeof t->note, "lite=%d samples=%d", s->lite, s->samples);
    dgk_log("GB-GFORS %d meshes, %d instances, lite %d, samples %d%s", s->nm, s->nin, s->lite, s->samples,
            s->ms_fb ? " (a multisampled framebuffer)" : "");
    return 0;
}

static void forest_done(tctx *t)
{
    forest *s = (forest *)t->p;
    int k, p;
    if (s) {
        if (rgl.bind_buffer) {
            rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
            rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
        }
        for (k = 0; k < s->nm; k++)
            free_mesh(&s->m[k]);
        for (k = 0; k < NMODELS; k++)
            for (p = 0; p < 2; p++)
                free_mesh(&s->mod[k][p]);
        for (k = 0; k < GF_T_COUNT; k++)
            r_tex_free(&s->tex[k]);
        for (k = 0; k < GF_VP_COUNT; k++)
            r_prog_free(&s->vp[k]);
        for (k = 0; k < GF_FP_COUNT; k++)
            r_prog_free(&s->fp[k]);
        r_rt_free(&s->shadow);
        r_rt_free(&s->rays[0]);
        r_rt_free(&s->rays[1]);
        if (s->ms_fb) {
            rgl.delete_framebuffers(1, &s->ms_fb);
            rgl.delete_renderbuffers(1, &s->ms_col);
            rgl.delete_renderbuffers(1, &s->ms_depth);
        }
        free(s->m);
        free(s->in);
    }
    free(s);
    t->p = NULL;
    r_reset();
}

/* ---- The camera and culling ------------------------------------------------------------------------------- */
static void camera(const forest *s, float time, float *eye, float *at, float *fov)
{
    float u = time / GF_KEY_DT, fr;
    int i = (int)floorf(u), j;
    const gf_key *p[4];
    if (i < 0)
        i = 0, u = 0;
    if (i > GF_NKEYS - 2)
        i = GF_NKEYS - 2, u = (float)GF_NKEYS - 1;
    for (j = 0; j < 4; j++) {
        int q = i - 1 + j;
        p[j] = &s->keys[q < 0 ? 0 : q > GF_NKEYS - 1 ? GF_NKEYS - 1 : q];
    }
    fr = u - (float)i;
    v3_catmull(eye, p[0]->eye, p[1]->eye, p[2]->eye, p[3]->eye, fr);
    v3_catmull(at, p[0]->at, p[1]->at, p[2]->at, p[3]->at, fr);
    *fov = p[1]->fov + (p[2]->fov - p[1]->fov) * fr;
}

static void planes_of(const mat4 *proj, const mat4 *view, float pl[6][4])
{
    mat4 m;
    int i, k;
    m4_mul(&m, proj, view);
    for (i = 0; i < 6; i++) {
        int row = i / 2;
        float sgn = (i & 1) ? -1.0f : 1.0f, l;
        for (k = 0; k < 4; k++)
            pl[i][k] = m.m[k * 4 + 3] + sgn * m.m[k * 4 + row];
        l = sqrtf(pl[i][0] * pl[i][0] + pl[i][1] * pl[i][1] + pl[i][2] * pl[i][2]);
        for (k = 0; k < 4; k++)
            pl[i][k] /= l;
    }
}

static int box_visible(const float pl[6][4], const float *lo, const float *hi)
{
    int i;
    for (i = 0; i < 6; i++) {
        float x = pl[i][0] >= 0 ? hi[0] : lo[0], y = pl[i][1] >= 0 ? hi[1] : lo[1], z = pl[i][2] >= 0 ? hi[2] : lo[2];
        if (pl[i][0] * x + pl[i][1] * y + pl[i][2] * z + pl[i][3] < 0)
            return 0;
    }
    return 1;
}

static int sphere_visible(const float pl[6][4], const float *c, float r)
{
    int i;
    for (i = 0; i < 6; i++)
        if (pl[i][0] * c[0] + pl[i][1] * c[1] + pl[i][2] * c[2] + pl[i][3] < -r)
            return 0;
    return 1;
}

static float box_dist(const float *e, const float *lo, const float *hi)
{
    float d = 0;
    int k;
    for (k = 0; k < 3; k++) {
        float v = e[k] < lo[k] ? lo[k] - e[k] : e[k] > hi[k] ? e[k] - hi[k] : 0;
        d += v * v;
    }
    return sqrtf(d);
}

static void ortho(mat4 *m, float l, float r, float b, float t, float n, float f)
{
    m4_identity(m);
    m->m[0] = 2 / (r - l), m->m[5] = 2 / (t - b), m->m[10] = -2 / (f - n);
    m->m[12] = -(r + l) / (r - l), m->m[13] = -(t + b) / (t - b), m->m[14] = -(f + n) / (f - n);
}

static void load_mats(const mat4 *proj, const mat4 *view)
{
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj->m);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(view->m);
}

/* ---- Instances ---------------------------------------------------------------------------------------------- */
static int in_cone(const float *eye, const float *c, float r);
static int is_tree(int kind) { return kind <= GF_IN_BIRCH; }

/* instances by model: the camera's (cam 1: levels of detail by distance), the shadow map's (cam 0: the near model
 * near the eye, else the plain one), the god rays' occluders (cam 2: plain near, cards further) */
static void gather(forest *s, const float pl[6][4], const float *eye, int pass)
{
    int i;
    memset(s->nlist, 0, sizeof s->nlist);
    for (i = 0; i < s->nin; i++) {
        const gf_inst *in = &s->in[i];
        float c[3] = { in->pos[0], in->pos[1] + in->mid, in->pos[2] }, d, dx, dy, dz;
        int model;
        if (in->kind >= GF_IN_GRASS) {
            c[0] += GF_PATCH * 0.5f, c[2] += GF_PATCH * 0.5f;
        }
        dx = c[0] - eye[0], dy = c[1] - eye[1], dz = c[2] - eye[2];
        d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (is_tree(in->kind)) {
            int lod;
            dy = in->pos[1] - eye[1];           /* (a tree's level by its foot's distance, as its card's) */
            d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d >= (pass == 1 ? TREE_MID : pass == 0 ? SHADOW_MID : RAYS_MID) || !sphere_visible(pl, c, in->radius))
                continue;
            if (pass == 2 && !in_cone(eye, c, in->radius))
                continue;
            lod = pass == 1 ? d >= TREE_NEAR : 1;
            model = in->kind + 3 * lod;
        } else if (pass != 1)
            continue;
        else if (in->kind == GF_IN_FERN) {
            if (d > FERN_END || !sphere_visible(pl, c, in->radius))
                continue;
            model = in->var ? GF_MOD_FERN2 : GF_MOD_FERN;
        } else {
            if (d > GRASS_END + 3.0f || !sphere_visible(pl, c, in->radius))
                continue;
            model = in->kind == GF_IN_MEADOW ? GF_MOD_MEADOW : GF_MOD_GRASS;
        }
        if (s->nlist[model] < MAX_LIST)
            s->list[model][s->nlist[model]++] = i;
    }
}

/* draw a model's part for its list, eight instances a draw, their places in the vertex program's locals */
static void draw_insts(forest *s, int model, int part, const float *eye)
{
    const gmesh *g = &s->mod[model][part];
    int n = s->nlist[model], k, j;
    if (!g->ni || !n)
        return;
    arrays_of(g);
    for (k = 0; k < n; k += GF_SLOTS) {
        int m = n - k < GF_SLOTS ? n - k : GF_SLOTS;
        for (j = 0; j < m; j++) {
            const gf_inst *in = &s->in[s->list[model][k + j]];
            GLfloat a[4], b[4];
            if (in->kind >= GF_IN_GRASS) {
                a[0] = in->pos[0], a[1] = in->pos[1], a[2] = in->pos[2], a[3] = in->phase;
                b[0] = in->h[0], b[1] = in->h[1], b[2] = in->h[2], b[3] = in->h[3];
            } else {
                float sc = in->scale;
                if (in->kind == GF_IN_FERN) {   /* ferns grow in from their end: no popping */
                    float dx = in->pos[0] - eye[0], dz = in->pos[2] - eye[2], d = sqrtf(dx * dx + dz * dz);
                    float f = (FERN_END - d) / 6.0f;
                    sc *= f < 0 ? 0 : f > 1 ? 1 : f;
                }
                a[0] = in->pos[0], a[1] = in->pos[1], a[2] = in->pos[2], a[3] = sc;
                b[0] = cosf(in->yaw), b[1] = sinf(in->yaw), b[2] = in->phase, b[3] = in->tint / 127.5f - 1.0f;
            }
            rgl.program_local_4fv(GL_VERTEX_PROGRAM_ARB, (GLuint)j, a);
            rgl.program_local_4fv(GL_VERTEX_PROGRAM_ARB, (GLuint)(8 + j), b);
        }
        draw_n(s, g, m * g->per_ni);
    }
}

/* ---- Per frame ---------------------------------------------------------------------------------------------- */
typedef struct view {
    float eye[3], at[3], fwd[3], right[3], up[3], fov, time;
    r_cam nearc, farc;
    float pn[6][4], pf[6][4];
    mat4 lproj, lview;
    float pl[6][4];                     /* the shadow map's box */
    float rays;                         /* the god rays' strength (0: none this frame) */
    float sun_uv[2];
} view;

static const float SUN[3] = { GF_SUN_X, GF_SUN_Y, GF_SUN_Z };

static void v3(float *r, float x, float y, float z)
{
    r[0] = x, r[1] = y, r[2] = z;
}

static void set_env(const view *v)
{
    static const float off[4][2] = { { -0.4f, -1.1f }, { 1.1f, -0.4f }, { 0.4f, 1.1f }, { -1.1f, 0.4f } };
    mat4 bias, sm;
    const float t = v->time, cool[3] = { 0.60f, 0.68f, 0.75f }, warm[3] = { 0.74f, 0.68f, 0.54f };
    const float K = 2600.0f, kbias = 0.35f;     /* compare: a depth step of 1/K fades it; bias in steps */
    int i;
    /* the shadow matrix: world to the map's (s, t, r) */
    m4_identity(&bias);
    bias.m[0] = bias.m[5] = bias.m[10] = 0.5f;
    bias.m[12] = bias.m[13] = bias.m[14] = 0.5f;
    m4_mul(&sm, &bias, &v->lproj);
    m4_mul(&sm, &sm, &v->lview);
    for (i = 0; i < 4; i++)
        venv(i, sm.m[i], sm.m[4 + i], sm.m[8 + i], sm.m[12 + i]);
    venv(4, v->eye[0], v->eye[1], v->eye[2], 1);
    venv(5, SUN[0], SUN[1], SUN[2], 0);
    venv(6, -0.42f * 0.6f, 0.24f * 0.6f, t, 0.22f);
    venv(7, -GF_MIST_SLOPE, 1, 0, -GF_MIST_Y0);
    venv(8, -1.0f / GF_MIST_FALL, GF_MIST_DENS, GF_HAZE, -1.4427f);
    venv(9, cool[0], cool[1], cool[2], 0);
    venv(10, warm[0] - cool[0], warm[1] - cool[1], warm[2] - cool[2], 0);
    venv(11, GRASS_END, 1.0f / 8.0f, 0, 0);
    venv(12, MOTE_BOX, 1.0f / MOTE_BOX, t, 0.04f);
    venv(13, v->right[0], v->right[1], v->right[2], 0);
    venv(14, v->up[0], v->up[1], v->up[2], 0);
    venv(15, t * 0.10f, 0.0f, t * 0.30f, t * 0.02f);  /* (the stream flows west: its ripples go with it) */
    venv(16, TREE_MID - CARD_GROW, 1.0f / CARD_GROW, 0, 0);
    venv(19, t * 1.6f, 0, 0, 0);
    venv(20, GF_SUNC_R * SHAFT_GAIN, GF_SUNC_G * SHAFT_GAIN, GF_SUNC_B * SHAFT_GAIN, 0);
    {                                   /* the mist at the eye's height over its plane */
        float he = v->eye[1] - GF_MIST_SLOPE * v->eye[0] - GF_MIST_Y0, e = -he / GF_MIST_FALL;
        venv(17, powf(2.0f, e < 4.0f ? e : 4.0f), he, 0.693147f / GF_MIST_FALL, 0);
    }
    fenv(0, SUN[0], SUN[1], SUN[2], 0);
    fenv(1, GF_SUNC_R, GF_SUNC_G, GF_SUNC_B, 0);
    fenv(2, GF_SKY_R, GF_SKY_G, GF_SKY_B, 0);
    fenv(3, GF_GND_R, GF_GND_G, GF_GND_B, 0);
    for (i = 0; i < 4; i++)
        fenv(4 + i, off[i][0] * 1.25f / SHADOW_N, off[i][1] * 1.25f / SHADOW_N, 0, 0);
    fenv(8, K, 1.0f + kbias, 0.25f, 0);
    fenv(9, 0.07f, 0.10f, 0.085f, 0);     /* the stream's body: cool, a hint of green-brown */
    fenv(18, 0.065f, 0.075f, 0.07f, 0);   /* the fill under every surface's light: nothing goes black */
    fenv(10, 0.50f, 0.62f, 0.18f, 0);
    fenv(11, cool[0], cool[1], cool[2], 0);
    fenv(12, warm[0] - cool[0], warm[1] - cool[1], warm[2] - cool[2], 0);
    fenv(13, 0.30f, 0.50f, 0.82f, 0);
    fenv(14, 0.50f, 0.42f, 0.26f, 380.0f);      /* the sun's bloom: tight */
    fenv(15, 6.0f, 5.5f, 4.4f, 9000.0f);        /* its disc: small and fierce */
}

/* the frame's view: the camera, both depth ranges, the shadow map's box from the sun, the god rays' sun */
static void frame_view(forest *s, view *v, int f)
{
    const float upw[3] = { 0, 1, 0 };
    float c[3], R, a = (float)gb.w / (float)gb.h, le[3], fh[3], l;
    int k;
    v->time = f / GF_FPS;
    camera(s, v->time, v->eye, v->at, &v->fov);
    v3_sub(v->fwd, v->at, v->eye);
    v3_norm(v->fwd);
    v3_cross(v->right, v->fwd, upw);
    v3_norm(v->right);
    v3_cross(v->up, v->right, v->fwd);
    r_cam_persp(&v->nearc, v->fov, a, NEAR_Z, NEAR_FAR);
    r_cam_look(&v->nearc, v->eye, v->at, upw);
    r_cam_persp(&v->farc, v->fov, a, FAR_NEAR, FAR_FAR);
    v->farc.view = v->nearc.view;
    planes_of(&v->nearc.proj, &v->nearc.view, v->pn);
    planes_of(&v->farc.proj, &v->farc.view, v->pf);
    /* the shadow map: round a point ahead of the eye on the ground, wider as the camera rises */
    v3(fh, v->fwd[0], 0, v->fwd[2]);
    l = sqrtf(fh[0] * fh[0] + fh[2] * fh[2]);
    if (l > 1e-4f)
        fh[0] /= l, fh[2] /= l;
    {
        float rise = v->time < 33.0f ? 0.0f : v->time > 38.0f ? 1.0f : (v->time - 33.0f) / 5.0f;
        R = 38.0f + 52.0f * rise;
        for (k = 0; k < 3; k++)
            c[k] = v->eye[k] + fh[k] * (R * 0.55f);
        c[1] = v->eye[1] - 2.0f - 40.0f * rise;
    }
    for (k = 0; k < 3; k++)
        le[k] = c[k] + SUN[k] * 260.0f;
    m4_lookat(&v->lview, le, c, upw);
    ortho(&v->lproj, -R, R, -R, R, 260.0f - R - 45.0f, 260.0f + R + 10.0f);
    planes_of(&v->lproj, &v->lview, v->pl);
    /* the god rays: the sun on the screen, strong when looked towards */
    {
        float cs = v->fwd[0] * SUN[0] + v->fwd[1] * SUN[1] + v->fwd[2] * SUN[2], p[3], o[4];
        mat4 pv;
        for (k = 0; k < 3; k++)
            p[k] = v->eye[k] + SUN[k] * 1000.0f;
        m4_mul(&pv, &v->farc.proj, &v->farc.view);
        m4_xform(&pv, p, o);
        v->rays = 0;
        if (o[3] > 0) {
            float x = o[0] / o[3], y = o[1] / o[3], edge = maxf(fabsf(x), fabsf(y));
            v->sun_uv[0] = 0.5f + 0.5f * x, v->sun_uv[1] = 0.5f + 0.5f * y;
            v->rays = (cs - 0.25f) / 0.45f;
            v->rays = v->rays < 0 ? 0 : v->rays > 1 ? 1 : v->rays * v->rays * (3 - 2 * v->rays);
            if (edge > 1.6f)
                v->rays *= maxf(0.0f, 1.0f - (edge - 1.6f) / 1.2f);
        }
    }
}

/* whether a sphere lies within the god rays' cone round the sun (what can hide it, or light rays near it) */
static int in_cone(const float *eye, const float *c, float r)
{
    float d[3] = { c[0] - eye[0], c[1] - eye[1], c[2] - eye[2] }, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    float cs = l > r ? (d[0] * GF_SUN_X + d[1] * GF_SUN_Y + d[2] * GF_SUN_Z) / l : 1.0f;
    float ang = acosf(cs < -1 ? -1 : cs > 1 ? 1 : cs) - (l > r ? asinf(r / l) : 3.2f);
    return ang < 0.5f;                          /* (29 degrees: the blur reaches no further) */
}

/* each 2 x 2 block's nearest chunk, for the land's levels this frame */
static void land_levels(forest *s, const float *eye)
{
    int b, c;
    for (b = 0; b < GF_CX * GF_CZ / 4; b++)
        s->block_near[b] = 1e9f;
    for (c = 0; c < GF_CX * GF_CZ; c++) {
        int blk = (c / GF_CX / 2) * (GF_CX / 2) + (c % GF_CX) / 2;
        float d = box_dist(eye, s->chunk_lo[c], s->chunk_hi[c]);
        if (d < s->block_near[blk])
            s->block_near[blk] = d;
    }
}

enum { DS_MAIN, DS_RAYS };
#define CARD_FROM(d) ((int)(d) << 4)            /* draw_static's tree cards: where they start to grow (metres) */
/* the static meshes of material mat in view (pl): the land's chunks at their level by distance (a block of 2 x 2
 * chunks at the plainest where all four are far), small rocks near only; for the god rays the plainest land and
 * only what lies round the sun */
static void draw_static(forest *s, const view *v, const float pl[6][4], int mat, int mode)
{
    int k;
    for (k = 0; k < s->nm; k++) {
        const gmesh *g = &s->m[k];
        if (g->mat != mat || !box_visible(pl, g->lo, g->hi))
            continue;
        if (mode & DS_RAYS) {                   /* (only what can stand in front of the sun's glow) */
            float c[3], r, hx = maxf(maxf(g->lo[0] - v->eye[0], v->eye[0] - g->hi[0]), 0.0f);
            float hz = maxf(maxf(g->lo[2] - v->eye[2], v->eye[2] - g->hi[2]), 0.0f), hd = sqrtf(hx * hx + hz * hz);
            int j;
            if (atan2f(g->hi[1] - v->eye[1], hd) < asinf(GF_SUN_Y) - 0.22f)
                continue;
            for (j = 0; j < 3; j++)
                c[j] = 0.5f * (g->lo[j] + g->hi[j]);
            r = 0.5f * sqrtf((g->hi[0] - g->lo[0]) * (g->hi[0] - g->lo[0]) + (g->hi[1] - g->lo[1]) * (g->hi[1] - g->lo[1]) +
                             (g->hi[2] - g->lo[2]) * (g->hi[2] - g->lo[2]));
            if (!in_cone(v->eye, c, r))
                continue;
        }
        if (mat == GF_M_TREECARD) {             /* (every card nearer than its growth's start: nothing to draw) */
            float far2 = 0;
            int c;
            for (c = 0; c < 3; c++) {
                float e = maxf(fabsf(v->eye[c] - g->lo[c]), fabsf(v->eye[c] - g->hi[c]));
                far2 += e * e;
            }
            if (far2 < (float)(mode >> 4) * (float)(mode >> 4))
                continue;
        }
        if (mat == GF_M_GROUND) {
            if (g->flags & GF_MF_LOD2) {
                if (!(mode & DS_RAYS) && (g->chunk < 0 || s->block_near[g->chunk] < 130.0f))
                    continue;
            } else {
                int c = g->chunk, blk = (c / GF_CX / 2) * (GF_CX / 2) + (c % GF_CX) / 2;
                float d = box_dist(v->eye, g->lo, g->hi);
                if ((mode & DS_RAYS) || s->block_near[blk] >= 130.0f || ((g->flags & GF_MF_LOD1) != 0) != (d >= 55.0f))
                    continue;
            }
        }
        if (mat == GF_M_ROCK && box_dist(v->eye, g->lo, g->hi) > (g->flags & GF_MF_CAST ? 110.0f : 45.0f))
            continue;
        draw_mesh(s, g);
    }
}

static void cutout(forest *s, int on)
{
    if (on && s->a2c) {
        glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE_ARB);
        glDisable(GL_ALPHA_TEST);
    } else if (on) {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GEQUAL, 0.5f);
    } else {
        glDisable(GL_ALPHA_TEST);
        if (s->a2c)
            glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE_ARB);
    }
}

/* the fixed function's fragments for the depth and occluder passes: black, the foliage's cut-out when tex */
static void ff_tex(forest *s, int on)
{
    rgl.active_texture(GL_TEXTURE0_ARB);
    if (on) {
        bind(s, 0, s->tex[GF_T_FOLIAGE]);
        glEnable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GEQUAL, 0.5f);
    } else {
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_ALPHA_TEST);
    }
}

static void shadow_pass(forest *s, const view *v)
{
    int sp, k;
    r_rt_bind(&s->shadow);
    r_depth(1, 1);
    glClear(GL_DEPTH_BUFFER_BIT);
    load_mats(&v->lproj, &v->lview);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.6f, 3.0f);
    r_cull(0);
    use(s, GF_VP_DEPTH, -1);
    ff_tex(s, 0);
    for (k = 0; k < s->nm; k++) {
        const gmesh *g = &s->m[k];
        if ((g->flags & GF_MF_CAST) && g->mat != GF_M_TREECARD && box_visible(v->pl, g->lo, g->hi))
            draw_mesh(s, g);
    }
    gather(s, v->pl, v->eye, 0);
    use(s, GF_VP_DEPTH_INST, -1);
    for (sp = 0; sp < 3; sp++)
        for (k = 0; k < 2; k++)
            draw_insts(s, sp + 3 * k, GF_PART_BARK, v->eye);
    ff_tex(s, 1);
    for (sp = 0; sp < 3; sp++)
        for (k = 0; k < 2; k++)
            draw_insts(s, sp + 3 * k, GF_PART_LEAF, v->eye);
    use(s, GF_VP_CARD_DEPTH, -1);
    venv(16, SHADOW_MID - 4.0f, 0.25f, 0, 0);
    draw_static(s, v, v->pl, GF_M_TREECARD, CARD_FROM(SHADOW_MID - 4.0f));
    venv(16, TREE_MID - CARD_GROW, 1.0f / CARD_GROW, 0, 0);
    ff_tex(s, 0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    r_cull(1);
}

static void quad(forest *s)
{
    static const GLfloat p[4][3] = { { -1, -1, 0 }, { 1, -1, 0 }, { 1, 1, 0 }, { -1, 1, 0 } };
    static const GLfloat uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    static const GLushort ix[6] = { 0, 1, 2, 0, 2, 3 };
    if (rgl.bind_buffer) {
        rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
        rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
    }
    glVertexPointer(3, GL_FLOAT, 0, p);
    rgl.client_active_texture(GL_TEXTURE0_ARB);
    glTexCoordPointer(2, GL_FLOAT, 0, uv);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, ix);
    dgk_gfx_tris += 2;
    dgk_gfx_draws++;
    s->f_draws++;
    s->f_tris += 2;
}

static void sky(forest *s, const view *v, int fp)
{
    int k;
    r_depth(0, 0);
    r_cull(0);
    use(s, GF_VP_SKY, fp);
    for (k = 0; k < s->nm; k++)
        if (s->m[k].mat == GF_M_SKY)
            draw_mesh(s, &s->m[k]);
    (void)v;
    r_depth(1, 1);
}

/* the god rays: the sun's glow and what hides it into rays[0], blurred towards the sun into rays[1] and back */
static void rays_pass(forest *s, view *v)
{
    int sp, k;
    r_rt_bind(&s->rays[0]);
    r_clear(0, 0, 0, 1);
    load_mats(&v->farc.proj, &v->farc.view);
    sky(s, v, GF_FP_SUNMASK);
    use(s, GF_VP_DEPTH, -1);
    ff_tex(s, 0);
    glColor4f(0, 0, 0, 1);
    draw_static(s, v, v->pf, GF_M_FAR, DS_RAYS);
    r_depth(1, 1);
    glClear(GL_DEPTH_BUFFER_BIT);
    load_mats(&v->nearc.proj, &v->nearc.view);
    r_cull(1);
    draw_static(s, v, v->pn, GF_M_STONE, DS_RAYS);     /* (the detailed land lies far below the sun's glow) */
    gather(s, v->pn, v->eye, 2);
    r_cull(0);
    use(s, GF_VP_DEPTH_INST, -1);
    for (sp = 0; sp < 3; sp++)
        draw_insts(s, sp + 3, GF_PART_BARK, v->eye);
    ff_tex(s, 1);
    for (sp = 0; sp < 3; sp++)
        draw_insts(s, sp + 3, GF_PART_LEAF, v->eye);
    use(s, GF_VP_CARD_DEPTH, -1);
    venv(16, RAYS_MID - 4.0f, 0.25f, 0, 0);
    draw_static(s, v, v->pn, GF_M_TREECARD, DS_RAYS | CARD_FROM(RAYS_MID - 4.0f));
    venv(16, TREE_MID - CARD_GROW, 1.0f / CARD_GROW, 0, 0);
    ff_tex(s, 0);
    /* the blur: twice, the second's steps an eighth of the first's */
    r_depth(0, 0);
    use(s, GF_VP_POST, GF_FP_BLUR);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    for (k = 0; k < 2; k++) {
        r_rt_bind(&s->rays[1 - k]);
        bind(s, 0, s->rays[k].tex);
        fenv(16, v->sun_uv[0], v->sun_uv[1], k ? 0.11f / 8.0f : 0.11f, 0);
        quad(s);
    }
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    bind(s, 0, 0);
    r_depth(1, 1);
    r_cull(1);
}

/* a few crows wheeling over the valley ahead of the camera: round a point 40 m ahead and 15 m up */
static void build_birds(forest *s, const view *vw, int *nv, int *ni)
{
    int b, k = 0, i = 0;
    float time = vw->time, fh[3] = { vw->fwd[0], 0, vw->fwd[2] }, l0 = sqrtf(fh[0] * fh[0] + fh[2] * fh[2]);
    float px, pz, py;
    if (l0 > 1e-4f)
        fh[0] /= l0, fh[2] /= l0;
    px = vw->eye[0] + fh[0] * 40.0f, pz = vw->eye[2] + fh[2] * 40.0f, py = vw->eye[1] + 15.0f;
    for (b = 0; b < NBIRDS; b++) {
        float ph = b * 1.05f, a = time * (0.32f + 0.03f * b) + ph, R = 9.0f + 3.0f * b;
        float cx = px + cosf(a) * R, cz = pz + sinf(a) * R * 0.7f, cy = py + 3.0f * sinf(time * 0.4f + b * 1.3f);
        float dx = -sinf(a), dz = cosf(a) * 0.7f, l = sqrtf(dx * dx + dz * dz), rx, rz;
        float flap = sinf(time * 2 * 3.14159f * 2.6f + b * 1.7f), w = 0.62f, lift = flap * 0.4f;
        dx /= l, dz /= l;
        rx = -dz, rz = dx;
        v3(s->bird_v[k], cx + dx * 0.32f, cy, cz + dz * 0.32f);                          /* head */
        v3(s->bird_v[k + 1], cx - dx * 0.30f, cy, cz - dz * 0.30f);                      /* tail */
        v3(s->bird_v[k + 2], cx + rx * w * 0.5f, cy + lift * 0.5f, cz + rz * w * 0.5f);   /* wings */
        v3(s->bird_v[k + 3], cx + rx * w - dx * 0.12f, cy + lift, cz + rz * w - dz * 0.12f);
        v3(s->bird_v[k + 4], cx - rx * w * 0.5f, cy + lift * 0.5f, cz - rz * w * 0.5f);
        v3(s->bird_v[k + 5], cx - rx * w - dx * 0.12f, cy + lift, cz - rz * w - dz * 0.12f);
        v3(s->bird_v[k + 6], cx, cy - 0.03f, cz);
        s->bird_ix[i++] = (uint16_t)k, s->bird_ix[i++] = (uint16_t)(k + 1), s->bird_ix[i++] = (uint16_t)(k + 6);
        s->bird_ix[i++] = (uint16_t)k, s->bird_ix[i++] = (uint16_t)(k + 2), s->bird_ix[i++] = (uint16_t)(k + 3);
        s->bird_ix[i++] = (uint16_t)k, s->bird_ix[i++] = (uint16_t)(k + 4), s->bird_ix[i++] = (uint16_t)(k + 5);
        k += 7;
    }
    *nv = k, *ni = i;
}

/* the light shafts' slices: planes through the mist from 1.2 to 42 m, each holding the sun's direction (their
 * normal the view's direction less most of its part along the sun) so that a beam lies along a slice, not across
 * it; each a quad over the view, its thickness in aux[0] */
static void shafts(forest *s, const view *v)
{
    float n[3], cs = v->fwd[0] * SUN[0] + v->fwd[1] * SUN[1] + v->fwd[2] * SUN[2], d[NSLICE], r[4][3];
    float ty = tanf(v->fov * 3.14159265f / 360.0f) * 1.12f, tx = ty * (float)gb.w / (float)gb.h;
    int k, i, j;
    (void)cs;
    for (j = 0; j < 3; j++)                     /* (facing the view: tilted ones left their edges in sight) */
        n[j] = v->fwd[j];
    for (i = 0; i < 4; i++) {
        float sx = i == 1 || i == 2 ? 1.0f : -1.0f, sy = i >= 2 ? 1.0f : -1.0f;
        for (j = 0; j < 3; j++)
            r[i][j] = v->fwd[j] + v->right[j] * sx * tx + v->up[j] * sy * ty;
    }
    for (k = 0; k < NSLICE; k++)
        d[k] = 1.2f * powf(42.0f / 1.2f, (float)k / (NSLICE - 1));
    for (k = 0; k < NSLICE; k++) {
        float th = 0.5f * (d[k < NSLICE - 1 ? k + 1 : k] - d[k > 0 ? k - 1 : k]) * (k == 0 || k == NSLICE - 1 ? 2.0f : 1.0f);
        for (i = 0; i < 4; i++) {
            gf_vtx *o = &s->slices[k * 4 + i];
            float nr = n[0] * r[i][0] + n[1] * r[i][1] + n[2] * r[i][2], lr = sqrtf(v3_dot(r[i], r[i]));
            float t = nr > 0.05f ? d[k] / nr : 1e9f;
            if (t * lr > 2.5f * d[k])
                t = 2.5f * d[k] / lr;
            memset(o, 0, sizeof *o);
            for (j = 0; j < 3; j++)
                o->pos[j] = v->eye[j] + r[i][j] * t;
            o->rgba[0] = o->rgba[1] = o->rgba[2] = o->rgba[3] = 255;
            o->aux[0] = th;
        }
    }
}

static void main_pass(forest *s, view *v)
{
    int sp, k;
    if (s->ms_fb) {
        rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, s->ms_fb);
        glViewport(0, 0, gb.w, gb.h);
    } else
        r_rt_bind(NULL);
    r_clear(0.66f, 0.73f, 0.79f, 1);
    /* the far range: the sky, the far land, its trees */
    load_mats(&v->farc.proj, &v->farc.view);
    sky(s, v, GF_FP_SKY);
    mark(s, CAT_SKY);
    use(s, GF_VP_FAR, GF_FP_FAR);
    bind(s, 0, s->tex[GF_T_CANOPY]);
    draw_static(s, v, v->pf, GF_M_FAR, 0);
    use(s, GF_VP_FAR, GF_FP_FARCARD);
    bind(s, 0, s->tex[GF_T_FOLIAGE]);
    r_cull(0);
    cutout(s, 1);
    draw_static(s, v, v->pf, GF_M_FARCARD, 0);
    cutout(s, 0);
    r_cull(1);
    mark(s, CAT_FAR);
    /* the valley's range */
    r_depth(1, 1);
    glClear(GL_DEPTH_BUFFER_BIT);
    load_mats(&v->nearc.proj, &v->nearc.view);
    use(s, GF_VP_GROUND, GF_FP_GROUND);
    bind(s, 0, s->tex[GF_T_MACRO]);
    bind(s, 1, s->tex[GF_T_GRASS]);
    bind(s, 2, s->tex[GF_T_LITTER]);
    bind(s, 3, s->tex[GF_T_MOSS]);
    bind(s, 4, s->tex[GF_T_PEBBLE]);
    bind(s, 5, s->tex[GF_T_GROUND_N]);
    bind(s, 6, s->shadow.tex);
    draw_static(s, v, v->pn, GF_M_GROUND, 0);
    mark(s, CAT_GROUND);
    /* the solid things: rock, stone, wood, the trees' bark */
    use(s, GF_VP_SOLID, GF_FP_SOLID);
    bind(s, 2, s->tex[GF_T_MOSS]);
    bind(s, 3, s->shadow.tex);
    bind(s, 0, s->tex[GF_T_ROCK]);
    bind(s, 1, s->tex[GF_T_ROCK_N]);
    draw_static(s, v, v->pn, GF_M_ROCK, 0);
    bind(s, 0, s->tex[GF_T_STONE]);
    bind(s, 1, s->tex[GF_T_STONE_N]);
    draw_static(s, v, v->pn, GF_M_STONE, 0);
    bind(s, 0, s->tex[GF_T_DRY]);
    bind(s, 1, s->tex[GF_T_DRY_N]);
    draw_static(s, v, v->pn, GF_M_WALL, 0);
    bind(s, 0, s->tex[GF_T_BARK]);
    bind(s, 1, s->tex[GF_T_BARK_N]);
    draw_static(s, v, v->pn, GF_M_WOOD, 0);
    draw_static(s, v, v->pn, GF_M_LOG, 0);
    mark(s, CAT_SOLID);
    gather(s, v->pn, v->eye, 1);
    use(s, GF_VP_BARK, GF_FP_SOLID);
    for (sp = 0; sp < 3; sp++)
        for (k = 0; k < 2; k++)
            draw_insts(s, sp + 3 * k, GF_PART_BARK, v->eye);
    mark(s, CAT_BARK);
    /* foliage: two-sided cut-outs */
    r_cull(0);
    cutout(s, 1);
    use(s, GF_VP_LEAF, GF_FP_LEAF);
    bind(s, 0, s->tex[GF_T_FOLIAGE]);
    bind(s, 1, s->shadow.tex);
    for (sp = 0; sp < 3; sp++)
        for (k = 0; k < 2; k++)
            draw_insts(s, sp + 3 * k, GF_PART_LEAF, v->eye);
    mark(s, CAT_LEAF);
    use(s, GF_VP_CARD, GF_FP_FARCARD);
    draw_static(s, v, v->pn, GF_M_TREECARD, CARD_FROM(TREE_MID - CARD_GROW));
    mark(s, CAT_CARDS);
    use(s, GF_VP_LEAF, GF_FP_LEAF);
    draw_insts(s, GF_MOD_FERN, GF_PART_LEAF, v->eye);
    draw_insts(s, GF_MOD_FERN2, GF_PART_LEAF, v->eye);
    use(s, GF_VP_SLEAF, GF_FP_LEAF);
    draw_static(s, v, v->pn, GF_M_LEAFY, 0);
    use(s, GF_VP_GRASS, GF_FP_LEAF);
    draw_insts(s, GF_MOD_GRASS, GF_PART_LEAF, v->eye);
    draw_insts(s, GF_MOD_MEADOW, GF_PART_LEAF, v->eye);
    cutout(s, 0);
    r_cull(1);
    mark(s, CAT_PLANTS);
    /* the stream, over its bed */
    use(s, GF_VP_WATER, GF_FP_WATER);
    bind(s, 0, s->tex[GF_T_RIPPLE]);
    bind(s, 1, s->tex[GF_T_SKYMAP]);
    bind(s, 2, s->shadow.tex);
    r_blend(R_BLEND_ALPHA);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);        /* (premultiplied: the bed shows through, tinted) */
    r_depth(1, 0);
    draw_static(s, v, v->pn, GF_M_WATER, 0);
    r_cull(0);                                          /* the falls' sheets of water, streaming */
    use(s, GF_VP_FALL, GF_FP_FALL);
    bind(s, 0, s->tex[GF_T_STREAK]);
    bind(s, 1, s->shadow.tex);
    draw_static(s, v, v->pn, GF_M_FALL, 0);
    bind(s, 0, s->tex[GF_T_FOAM]);                      /* foam on the pools and round the stones */
    draw_static(s, v, v->pn, GF_M_FOAM, 0);
    if (!(gf_skip() & GF_SKIP_MIST)) {
        use(s, GF_VP_MIST, GF_FP_MIST);                 /* mist banks low over the stream */
        bind(s, 0, s->tex[GF_T_CLOUD]);
        draw_static(s, v, v->pf, GF_M_MIST, 0);
    }
    r_cull(1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);  /* (the cache's alpha blend again) */
    mark(s, CAT_WATER);
    /* spray over the falls, the light shafts in the mist, motes in the sun, birds overhead */
    {
        gmesh g;
        memset(&g, 0, sizeof g);
        g.v = s->spray, g.ix = s->spray_ix, g.nv = NSPRAY * 4, g.ni = NSPRAY * 6;
        use(s, GF_VP_SPRAY, GF_FP_SPRAY);
        bind(s, 0, s->tex[GF_T_MOTE]);
        bind(s, 1, s->shadow.tex);
        r_blend(R_BLEND_ADD);
        r_cull(0);
        draw_mesh(s, &g);
        if (!(gf_skip() & GF_SKIP_SHAFTS)) {
            shafts(s, v);
            g.v = s->slices, g.ix = s->slice_ix, g.nv = NSLICE * 4, g.ni = NSLICE * 6;
            use(s, GF_VP_SHAFT, GF_FP_SHAFT);
            bind(s, 0, s->shadow.tex);
            draw_mesh(s, &g);
        }
        mark(s, CAT_SHAFTS);
        g.v = s->motes, g.ix = s->mote_ix, g.nv = NMOTES * 4, g.ni = NMOTES * 6;
        use(s, GF_VP_MOTE, GF_FP_MOTE);
        bind(s, 0, s->tex[GF_T_MOTE]);
        bind(s, 1, s->shadow.tex);
        draw_mesh(s, &g);
    }
    r_blend(R_BLEND_OFF);
    r_depth(1, 1);
    {
        int nv, ni;
        GLfloat fogc[4] = { 0.60f, 0.68f, 0.75f, 1 };
        build_birds(s, v, &nv, &ni);
        use(s, -1, -1);
        rgl.active_texture(GL_TEXTURE0_ARB);
        glDisable(GL_TEXTURE_2D);
        if (rgl.bind_buffer) {
            rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
            rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
        }
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glColor4f(0.07f, 0.07f, 0.075f, 1);
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogf(GL_FOG_START, 30.0f);
        glFogf(GL_FOG_END, 260.0f);
        glFogfv(GL_FOG_COLOR, fogc);
        glEnable(GL_FOG);
        glVertexPointer(3, GL_FLOAT, 0, s->bird_v);
        glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_SHORT, s->bird_ix);
        dgk_gfx_tris += (uint32_t)(ni / 3);
        dgk_gfx_draws++;
        s->f_draws++;
        s->f_tris += (unsigned long)(ni / 3);
        glDisable(GL_FOG);
        glColor4f(1, 1, 1, 1);
        glEnableClientState(GL_COLOR_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        (void)nv;
    }
    r_cull(1);
    if (s->ms_fb) {                             /* resolve the samples onto the screen */
        rgl.bind_framebuffer(GL_READ_FRAMEBUFFER_EXT, s->ms_fb);
        rgl.bind_framebuffer(GL_DRAW_FRAMEBUFFER_EXT, 0);
        s->blit(0, 0, gb.w, gb.h, 0, 0, gb.w, gb.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, 0);
    }
}

static void forest_frame(tctx *t, int f)
{
    forest *s = (forest *)t->p;
    view v;
    int k;
    memset(&v, 0, sizeof v);
    s->f_draws = s->f_tris = 0;
    memset(s->bound, 0xFF, sizeof s->bound);
    frame_view(s, &v, f);
    land_levels(s, v.eye);
    set_env(&v);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    for (k = 0; k < 2; k++) {
        rgl.client_active_texture(GL_TEXTURE0_ARB + (GLenum)k);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    memset(s->cat, 0, sizeof s->cat);
    mark(s, -1);
    if (!(gf_skip() & GF_SKIP_SHADOW))
        shadow_pass(s, &v);
    mark(s, CAT_SHADOW);
    if (v.rays > 0.02f && !(gf_skip() & GF_SKIP_RAYS))
        rays_pass(s, &v);
    mark(s, CAT_RAYS);
    main_pass(s, &v);
    if (v.rays > 0.02f && !(gf_skip() & GF_SKIP_RAYS)) {   /* the god rays over the frame */
        r_rt_bind(NULL);
        r_depth(0, 0);
        r_blend(R_BLEND_ADD);
        use(s, GF_VP_POST, GF_FP_COMP);
        bind(s, 0, s->rays[0].tex);
        fenv(17, 0.45f * v.rays, 0.38f * v.rays, 0.27f * v.rays, 0);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_COLOR_ARRAY);
        quad(s);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        r_blend(R_BLEND_OFF);
        r_depth(1, 1);
    }
    mark(s, CAT_REST);
    use(s, -1, -1);
    bind(s, 0, 0);
    if (rgl.bind_buffer) {
        rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
        rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
    }
    for (k = 1; k >= 0; k--) {
        rgl.client_active_texture(GL_TEXTURE0_ARB + (GLenum)k);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    rgl.active_texture(GL_TEXTURE0_ARB);
    r_reset();
    {
        int draws = (int)s->f_draws, tris = (int)s->f_tris;
        if (s->log) {
            char b[400];
            int c, n = 0;
            for (c = 0; c < CAT_N; c++)
                n += snprintf(b + n, sizeof b - (size_t)n, " %s=%lu/%lu", cat_names[c], s->cat[c][0], s->cat[c][1]);
            dgk_log("GF-FRAME %d tris=%d draws=%d rays=%.2f%s", f, tris, draws, v.rays, b);
        }
        if (gb.phase == GB_PHASE_TIMED) {
            s->draws_sum += draws;
            s->frames++;
            if (draws > s->draws_max)
                s->draws_max = draws;
            if (tris > s->tris_max)
                s->tris_max = tris;
            t->tris_drawn += tris;
        } else if (gb.phase == GB_PHASE_AFTER && s->frames) {
            char sk[16] = "";
            if (gf_skip())
                snprintf(sk, sizeof sk, " skip=%d", gf_skip());
            snprintf(t->note, sizeof t->note, "draws=%.0f draws_max=%d tris_max=%d lite=%d samples=%d%s",
                     s->draws_sum / s->frames, s->draws_max, s->tris_max, s->lite, s->samples, sk);
        }
    }
}

const test_impl impl_gbforest = { forest_setup, forest_frame, forest_done };
