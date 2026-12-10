/* r.h - GLBENCH's renderer: the first pieces of the tiered renderer its tests draw through (docs/glosbench.md).
 *
 *   state     a small cache of what the tests change most: texture binds per unit, blend, depth, cull, the
 *             client arrays; only changes reach GL (r_changes counts them)
 *   meshes    rmesh.h's, uploaded to vertex buffers where the card has GL_ARB_vertex_buffer_object, else drawn
 *             from client arrays; one draw per 256-vertex span (rmesh.h), or one for the whole mesh on cards
 *             that transform in hardware (GL_DGL_hw_tnl: no Matrox fast path to suit)
 *   textures  RGBA8 with mipmaps box-filtered on the CPU (texutil.c), DXT1 where asked and
 *             GL_EXT_texture_compression_s3tc is listed, anisotropic filtering as set (r_tex_aniso) where offered
 *   programs  ARB vertex and fragment programs from text; errors from GL_PROGRAM_ERROR_STRING_ARB
 *   targets   a colour texture with a depth renderbuffer (GL_EXT_framebuffer_object), as Fifth Wheel's rt.c; or a
 *             depth texture alone (GL_ARB_depth_texture: shadow maps, as conformance t54's)
 *   queries   GL_ARB_occlusion_query's functions, where listed
 *   camera    perspective, look-at and DOSBench's pixel view, over src/core/vmath.c
 *
 * Extension functions are reached by name (dgk_gl_proc) only where caps.c found the extension, so a DOS-GL
 * without them links and runs as before. */
#ifndef R_H
#define R_H
#include <GL/gl.h>
#include <GL/glext.h>
#include "rimg.h"
#include "rmesh.h"
#include "vmath.h"

#define R_UNITS 4                       /* texture units the cache follows */

typedef struct r_gl {
    void (APIENTRY *active_texture)(GLenum unit);
    void (APIENTRY *client_active_texture)(GLenum unit);
    void (APIENTRY *gen_buffers)(GLsizei n, GLuint *ids);
    void (APIENTRY *delete_buffers)(GLsizei n, const GLuint *ids);
    void (APIENTRY *bind_buffer)(GLenum target, GLuint id);
    void (APIENTRY *buffer_data)(GLenum target, GLsizeiptrARB size, const void *data, GLenum usage);
    void (APIENTRY *draw_range_elements)(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type,
                                         const void *indices);
    void (APIENTRY *compressed_tex_image_2d)(GLenum target, GLint level, GLenum format, GLsizei w, GLsizei h,
                                             GLint border, GLsizei size, const void *data);
    void (APIENTRY *gen_programs)(GLsizei n, GLuint *ids);
    void (APIENTRY *delete_programs)(GLsizei n, const GLuint *ids);
    void (APIENTRY *bind_program)(GLenum target, GLuint id);
    void (APIENTRY *program_string)(GLenum target, GLenum format, GLsizei len, const void *text);
    void (APIENTRY *program_env_4fv)(GLenum target, GLuint index, const GLfloat *v);
    void (APIENTRY *program_local_4fv)(GLenum target, GLuint index, const GLfloat *v);
    void (APIENTRY *gen_framebuffers)(GLsizei n, GLuint *ids);
    void (APIENTRY *delete_framebuffers)(GLsizei n, const GLuint *ids);
    void (APIENTRY *bind_framebuffer)(GLenum target, GLuint id);
    void (APIENTRY *framebuffer_texture_2d)(GLenum target, GLenum attachment, GLenum textarget, GLuint tex,
                                            GLint level);
    void (APIENTRY *framebuffer_renderbuffer)(GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb);
    void (APIENTRY *gen_renderbuffers)(GLsizei n, GLuint *ids);
    void (APIENTRY *delete_renderbuffers)(GLsizei n, const GLuint *ids);
    void (APIENTRY *bind_renderbuffer)(GLenum target, GLuint id);
    void (APIENTRY *renderbuffer_storage)(GLenum target, GLenum format, GLsizei w, GLsizei h);
    GLenum (APIENTRY *check_framebuffer_status)(GLenum target);
    void (APIENTRY *gen_queries)(GLsizei n, GLuint *ids);
    void (APIENTRY *delete_queries)(GLsizei n, const GLuint *ids);
    void (APIENTRY *begin_query)(GLenum target, GLuint id);
    void (APIENTRY *end_query)(GLenum target);
    void (APIENTRY *get_query_objectuiv)(GLuint id, GLenum pname, GLuint *v);
} r_gl;

extern r_gl rgl;
extern unsigned long r_changes;         /* state changes the cache let through to GL */
extern unsigned long r_tex_bytes;       /* texture bytes uploaded */

/* Once the screen is open, after caps_detect: the functions of every extension caps found (an extension whose
 * functions are missing is struck off caps), and GL set to the cache's defaults. */
void r_init(int screen_w, int screen_h);
void r_shutdown(void);
/* Forget the cache and set GL to its defaults: no texture on any unit, no blend, depth test and writes on,
 * GL_LEQUAL, back faces culled (counter-clockwise front), no client arrays, the screen bound; and what tests set
 * by hand put back: no fog, lighting, texture-coordinate generation, cube maps, texture matrices, programs,
 * polygon offset or alpha test, lights 1 to 7, colour masks, point size and sprites, GL's light model ambient, a
 * white current colour, no GL error left. */
void r_reset(void);

/* ---- State ---------------------------------------------------------------------------------------------- */
enum { R_BLEND_OFF, R_BLEND_ALPHA, R_BLEND_ADD, R_BLEND_MUL };
enum { R_ARR_POS = 1, R_ARR_NRM = 2, R_ARR_COL = 4, R_ARR_UV0 = 8, R_ARR_UV1 = 16 };
void r_tex(int unit, GLuint tex);       /* bind tex there and enable 2D texturing; 0 disables the unit */
void r_texenv(int unit, GLenum mode);   /* GL_MODULATE, GL_REPLACE, ... on a unit */
void r_unit(int unit);                  /* make a unit the active one, for state a test sets itself (combiners) */
void r_blend(int mode);
void r_depth(int test, int write);
void r_cull(int on);
void r_arrays(int mask);                /* the client arrays enabled (R_ARR_*) */
/* Clear the colour to (r, g, b) and, with depth, the depth buffer: depth writes are turned on first, since a
 * clear honours glDepthMask. */
void r_clear(float r, float g, float b, int depth);

/* ---- Meshes --------------------------------------------------------------------------------------------- */
int  r_mesh_upload(r_mesh *m);          /* vertex buffers where offered (0; the CPU copy stays for client arrays) */
/* Draw with uvs texture-coordinate sets (0, 1 or 2) and normals when nrm. */
void r_mesh_draw(const r_mesh *m, int uvs, int nrm);
/* The same with col 0: no colour array, the current colour (glColor) for every vertex. */
void r_mesh_draw_col(const r_mesh *m, int uvs, int nrm, int col);
/* Any coordinate set on either unit: unit 0's from set src0 and unit 1's from src1 (0 uv0, 1 uv1, -1 none); a
 * lightmap on one unit (a second pass) draws with src0 1. Colours when col, normals when nrm. */
void r_mesh_draw_map(const r_mesh *m, int src0, int src1, int nrm, int col);
/* The same with unit 2's coordinates from set src2 too (-1 none: as r_mesh_draw_map), where there is a third unit:
 * its array is enabled for this draw only (GHARB's bump-mapped surfaces: their lightmap on the third unit). */
void r_mesh_draw_map3(const r_mesh *m, int src0, int src1, int src2, int nrm, int col);
/* Indices [first, first + count) as one draw call, from the mesh's buffers or arrays (state-change tests, a quad
 * at a time). */
void r_mesh_draw_part(const r_mesh *m, int first, int count, int uvs, int nrm);
/* Vertices [first, first + count) as points (glDrawArrays), from the mesh's buffers or arrays: positions, and
 * colours when col; no coordinates (point sprites make their own). */
void r_mesh_draw_points(const r_mesh *m, int first, int count, int col);
/* The whole mesh in immediate mode (glBegin/glEnd, a call a vertex attribute): unit 0's coordinates only. */
void r_mesh_immediate(const r_mesh *m, int uvs, int nrm);
void r_mesh_release(r_mesh *m);         /* the buffers and the CPU arrays */
int  r_mesh_draws(const r_mesh *m);     /* draw calls r_mesh_draw makes for it */

/* ---- Textures ------------------------------------------------------------------------------------------- */
/* R_TEX_CUTOUT: alpha only 0 or 1 at every mipmap level (a cut-out keeps one bit of alpha on the card) */
enum { R_TEX_MIPMAP = 1, R_TEX_DXT1 = 2, R_TEX_CLAMP = 4, R_TEX_POINT = 8, R_TEX_TRILINEAR = 16, R_TEX_CUTOUT = 32 };
void   r_tex_aniso(float a);            /* anisotropy for mipmapped textures made after this (1: off), clamped */
GLuint r_tex_make(const uint8_t *rgba, int w, int h, int flags);   /* 0 out of memory */
int    r_tex_dxt1(void);                /* whether R_TEX_DXT1 compresses here */
void   r_tex_free(GLuint *tex);
/* Replace a w x h rectangle of an RGBA8 texture's level 0 at (x, y) (glTexSubImage2D; counted in r_tex_bytes). */
void   r_tex_sub(GLuint tex, int x, int y, int w, int h, const uint8_t *rgba);

/* ---- Programs ------------------------------------------------------------------------------------------- */
/* Compile an ARB program (GL_VERTEX_PROGRAM_ARB or GL_FRAGMENT_PROGRAM_ARB) from text: its name, or 0 with
 * r_prog_error saying where and why (also logged as GB-PROG). */
GLuint r_prog_make(GLenum target, const char *text, const char *name);
void   r_prog_free(GLuint *prog);
extern char r_prog_error[96];

/* ---- Render targets ------------------------------------------------------------------------------------- */
typedef struct r_rt {
    GLuint fb, tex, depth;
    int w, h;
} r_rt;
int  r_rt_make(r_rt *rt, int w, int h); /* 0, or -1 (GL_EXT_framebuffer_object missing, or incomplete: logged) */
/* A depth texture (24 bits, else 16; nearest, clamped to the edge) as the framebuffer's only attachment, no colour
 * drawn or read (glDrawBuffer and glReadBuffer GL_NONE): rt->tex is the depth texture, rt->depth 0. 0, or -1
 * (no GL_ARB_depth_texture or framebuffer objects, or incomplete: logged). */
int  r_rt_make_depth(r_rt *rt, int w, int h);
void r_rt_bind(const r_rt *rt);         /* draw into it (and its viewport); NULL: the screen */
void r_rt_free(r_rt *rt);

/* ---- Camera --------------------------------------------------------------------------------------------- */
typedef struct r_cam {
    mat4 proj, view;
} r_cam;
void r_cam_persp(r_cam *c, float fovy, float aspect, float znear, float zfar);
void r_cam_look(r_cam *c, const float eye[3], const float at[3], const float up[3]);
/* DOSBench's pixel view (synth.c): pixel coordinates (x right, y down) at eye distance d, fovy 60, drawn through
 * the full perspective transform as the scenes are. */
void r_cam_pixels(r_cam *c, int w, int h, float d);
/* GL's projection and modelview: proj, and view x model (model NULL: the view alone). */
void r_cam_load(const r_cam *c, const mat4 *model);

/* The frame drawn so far (the back buffer), RGB rows top first: 0, or -1. */
int r_read_rgb(uint8_t *rgb, int w, int h);

#endif
