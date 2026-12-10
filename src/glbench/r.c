/* r.c - GLBENCH's renderer (r.h). */
#include "r.h"
#include "caps.h"
#include "texutil.h"
#include "dgk/gfx.h"
#include "dgk/log.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

r_gl rgl;
unsigned long r_changes, r_tex_bytes;
char r_prog_error[96];

static struct {
    GLuint tex[R_UNITS];
    GLenum env[R_UNITS];
    int unit, cunit, units;
    int blend, depth_test, depth_write, cull, arrays;
    GLuint array_buf, element_buf;
} c;
static int screen_w, screen_h;
static float aniso = 1.0f;

#define PROC(field, name) (*(void **)&rgl.field = dgk_gl_proc(name))

void r_init(int w, int h)
{
    memset(&rgl, 0, sizeof rgl);
    screen_w = w;
    screen_h = h;
    if (caps.units > 1 && !(PROC(active_texture, "glActiveTextureARB") &&
                            PROC(client_active_texture, "glClientActiveTextureARB")))
        caps.units = 1;
    if (caps.vbo && !(PROC(gen_buffers, "glGenBuffersARB") && PROC(delete_buffers, "glDeleteBuffersARB") &&
                      PROC(bind_buffer, "glBindBufferARB") && PROC(buffer_data, "glBufferDataARB")))
        caps.vbo = 0;
    if (caps.dre && !PROC(draw_range_elements, "glDrawRangeElementsEXT"))
        caps.dre = 0;
    if (caps.s3tc && !PROC(compressed_tex_image_2d, "glCompressedTexImage2DARB"))
        caps.s3tc = 0;
    if ((caps.vp || caps.fp) &&
        !(PROC(gen_programs, "glGenProgramsARB") && PROC(delete_programs, "glDeleteProgramsARB") &&
          PROC(bind_program, "glBindProgramARB") && PROC(program_string, "glProgramStringARB") &&
          PROC(program_env_4fv, "glProgramEnvParameter4fvARB") &&
          PROC(program_local_4fv, "glProgramLocalParameter4fvARB")))
        caps.vp = caps.fp = 0;
    if (caps.fbo &&
        !(PROC(gen_framebuffers, "glGenFramebuffersEXT") && PROC(delete_framebuffers, "glDeleteFramebuffersEXT") &&
          PROC(bind_framebuffer, "glBindFramebufferEXT") &&
          PROC(framebuffer_texture_2d, "glFramebufferTexture2DEXT") &&
          PROC(framebuffer_renderbuffer, "glFramebufferRenderbufferEXT") &&
          PROC(gen_renderbuffers, "glGenRenderbuffersEXT") &&
          PROC(delete_renderbuffers, "glDeleteRenderbuffersEXT") &&
          PROC(bind_renderbuffer, "glBindRenderbufferEXT") &&
          PROC(renderbuffer_storage, "glRenderbufferStorageEXT") &&
          PROC(check_framebuffer_status, "glCheckFramebufferStatusEXT")))
        caps.fbo = 0;
    if (caps.occ && !(PROC(gen_queries, "glGenQueriesARB") && PROC(delete_queries, "glDeleteQueriesARB") &&
                      PROC(begin_query, "glBeginQueryARB") && PROC(end_query, "glEndQueryARB") &&
                      PROC(get_query_objectuiv, "glGetQueryObjectuivARB")))
        caps.occ = 0;
    c.units = caps.units < R_UNITS ? caps.units : R_UNITS;
    r_changes = r_tex_bytes = 0;
    aniso = 1.0f;
    r_reset();
}

void r_shutdown(void)
{
    r_reset();
}

static void unit(int u)
{
    if (u != c.unit && rgl.active_texture) {
        rgl.active_texture(GL_TEXTURE0_ARB + (GLenum)u);
        c.unit = u;
    }
}

static void client_unit(int u)
{
    if (u != c.cunit && rgl.client_active_texture) {
        rgl.client_active_texture(GL_TEXTURE0_ARB + (GLenum)u);
        c.cunit = u;
    }
}

static void bind_buffer(GLenum target, GLuint id)
{
    GLuint *cur = target == GL_ARRAY_BUFFER_ARB ? &c.array_buf : &c.element_buf;
    if (rgl.bind_buffer && *cur != id) {
        rgl.bind_buffer(target, id);
        *cur = id;
    }
}

void r_reset(void)
{
    static const GLfloat model_ambient[4] = { 0.2f, 0.2f, 0.2f, 1.0f };     /* (GL's default) */
    int u;
    for (u = c.units - 1; u >= 0; u--) {
        c.unit = -1;
        if (rgl.active_texture)
            rgl.active_texture(GL_TEXTURE0_ARB + (GLenum)u);
        c.unit = u;
        glBindTexture(GL_TEXTURE_2D, 0);
        glDisable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glDisable(GL_TEXTURE_GEN_S);
        glDisable(GL_TEXTURE_GEN_T);
        glDisable(GL_TEXTURE_GEN_R);
        glDisable(GL_TEXTURE_GEN_Q);
        if (caps.cube) {
            glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, 0);
            glDisable(GL_TEXTURE_CUBE_MAP_ARB);
        }
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        c.tex[u] = 0;
        c.env[u] = GL_MODULATE;
    }
    glMatrixMode(GL_MODELVIEW);
    c.unit = 0;
    for (u = c.units - 1; u >= 0; u--) {
        c.cunit = -1;
        if (rgl.client_active_texture)
            rgl.client_active_texture(GL_TEXTURE0_ARB + (GLenum)u);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    c.cunit = 0;
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    c.arrays = 0;
    if (rgl.bind_buffer) {
        rgl.bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
        rgl.bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
    }
    c.array_buf = c.element_buf = 0;
    glDisable(GL_BLEND);
    c.blend = R_BLEND_OFF;
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    c.depth_test = c.depth_write = 1;
    glFrontFace(GL_CCW);
    glCullFace(GL_BACK);
    glEnable(GL_CULL_FACE);
    c.cull = 1;
    glShadeModel(GL_SMOOTH);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_NORMALIZE);
    for (u = 1; u < 8; u++)                     /* (GL has 8 lights at least: GF2HL8 uses them all) */
        glDisable(GL_LIGHT0 + (GLenum)u);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPointSize(1.0f);
#ifdef GL_POINT_SPRITE_ARB
    if (caps_ext("GL_ARB_point_sprite") || caps_ext("GL_NV_point_sprite"))
        glDisable(GL_POINT_SPRITE_ARB);
#endif
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, model_ambient);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (caps.vp)
        glDisable(GL_VERTEX_PROGRAM_ARB);
    if (caps.fp)
        glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    if (rgl.bind_framebuffer)
        rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, 0);
    glViewport(0, 0, screen_w, screen_h);
    while (glGetError() != GL_NO_ERROR)         /* (a test's leftovers: none reach the next one's checks) */
        continue;
}

/* ---- State ------------------------------------------------------------------------------------------------ */
void r_tex(int u, GLuint tex)
{
    if (u < 0 || u >= c.units || c.tex[u] == tex)
        return;
    unit(u);
    if (tex) {
        if (!c.tex[u])
            glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex);
    } else
        glDisable(GL_TEXTURE_2D);
    c.tex[u] = tex;
    r_changes++;
}

void r_unit(int u)
{
    if (u >= 0 && u < c.units)
        unit(u);
}

void r_texenv(int u, GLenum mode)
{
    if (u < 0 || u >= c.units || c.env[u] == mode)
        return;
    unit(u);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, (GLint)mode);
    c.env[u] = mode;
    r_changes++;
}

void r_blend(int mode)
{
    if (mode == c.blend)
        return;
    if (mode == R_BLEND_OFF)
        glDisable(GL_BLEND);
    else {
        if (c.blend == R_BLEND_OFF)
            glEnable(GL_BLEND);
        if (mode == R_BLEND_ALPHA)
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        else if (mode == R_BLEND_ADD)
            glBlendFunc(GL_ONE, GL_ONE);
        else
            glBlendFunc(GL_DST_COLOR, GL_ZERO);
    }
    c.blend = mode;
    r_changes++;
}

void r_depth(int test, int write)
{
    if (test != c.depth_test) {
        if (test)
            glEnable(GL_DEPTH_TEST);
        else
            glDisable(GL_DEPTH_TEST);
        c.depth_test = test;
        r_changes++;
    }
    if (write != c.depth_write) {
        glDepthMask(write ? GL_TRUE : GL_FALSE);
        c.depth_write = write;
        r_changes++;
    }
}

void r_cull(int on)
{
    if (on == c.cull)
        return;
    if (on)
        glEnable(GL_CULL_FACE);
    else
        glDisable(GL_CULL_FACE);
    c.cull = on;
    r_changes++;
}

static void array(int mask, int bit, GLenum what)
{
    if ((mask ^ c.arrays) & bit) {
        if (mask & bit)
            glEnableClientState(what);
        else
            glDisableClientState(what);
        r_changes++;
    }
}

void r_arrays(int mask)
{
    int u;
    if (mask == c.arrays)
        return;
    array(mask, R_ARR_POS, GL_VERTEX_ARRAY);
    array(mask, R_ARR_NRM, GL_NORMAL_ARRAY);
    array(mask, R_ARR_COL, GL_COLOR_ARRAY);
    for (u = 0; u < 2 && u < c.units; u++) {
        int bit = u ? R_ARR_UV1 : R_ARR_UV0;
        if ((mask ^ c.arrays) & bit) {
            client_unit(u);
            array(mask, bit, GL_TEXTURE_COORD_ARRAY);
        }
    }
    c.arrays = mask;
}

void r_clear(float r, float g, float b, int depth)
{
    if (depth)
        r_depth(c.depth_test, 1);
    glClearColor(r, g, b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | (depth ? GL_DEPTH_BUFFER_BIT : 0));
}

/* ---- Meshes ----------------------------------------------------------------------------------------------- */
int r_mesh_upload(r_mesh *m)
{
    GLuint b[2] = { 0, 0 };
    if (!caps.vbo || m->vbo)
        return 0;
    rgl.gen_buffers(2, b);
    if (!b[0] || !b[1])
        return -1;
    bind_buffer(GL_ARRAY_BUFFER_ARB, b[0]);
    rgl.buffer_data(GL_ARRAY_BUFFER_ARB, (GLsizeiptrARB)m->nv * (GLsizeiptrARB)sizeof(r_vtx), m->v,
                    GL_STATIC_DRAW_ARB);
    bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, b[1]);
    rgl.buffer_data(GL_ELEMENT_ARRAY_BUFFER_ARB, (GLsizeiptrARB)m->ni * 2, m->idx, GL_STATIC_DRAW_ARB);
    if (glGetError() != GL_NO_ERROR) {
        rgl.delete_buffers(2, b);
        c.array_buf = c.element_buf = 0;
        bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
        return -1;
    }
    m->vbo = b[0];
    m->ibo = b[1];
    return 0;
}

int r_mesh_draws(const r_mesh *m)
{
    return caps.hw_tnl ? 1 : m->nspan;
}

/* The mesh's buffers bound and its arrays pointed at: unit 0's coordinates from set src0 and unit 1's from src1
 * (0 uv0, 1 uv1, -1 none), normals, colours: the indices' base. */
static const char *arrays_map(const r_mesh *m, int src0, int src1, int nrm, int col)
{
    const char *base = m->vbo ? NULL : (const char *)m->v;
    const GLsizei stride = (GLsizei)sizeof(r_vtx);
    if (c.units < 2)
        src1 = -1;
    bind_buffer(GL_ARRAY_BUFFER_ARB, m->vbo);
    bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, m->ibo);
    r_arrays(R_ARR_POS | (col ? R_ARR_COL : 0) | (nrm ? R_ARR_NRM : 0) | (src0 >= 0 ? R_ARR_UV0 : 0) |
             (src1 >= 0 ? R_ARR_UV1 : 0));
    glVertexPointer(3, GL_FLOAT, stride, base + offsetof(r_vtx, pos));
    if (col)
        glColorPointer(4, GL_UNSIGNED_BYTE, stride, base + offsetof(r_vtx, rgba));
    if (nrm)
        glNormalPointer(GL_FLOAT, stride, base + offsetof(r_vtx, nrm));
    if (src0 >= 0) {
        client_unit(0);
        glTexCoordPointer(2, GL_FLOAT, stride, base + (src0 ? offsetof(r_vtx, uv1) : offsetof(r_vtx, uv0)));
    }
    if (src1 >= 0) {
        client_unit(1);
        glTexCoordPointer(2, GL_FLOAT, stride, base + (src1 ? offsetof(r_vtx, uv1) : offsetof(r_vtx, uv0)));
    }
    return m->ibo ? NULL : (const char *)m->idx;
}

static const char *arrays_for(const r_mesh *m, int uvs, int nrm, int col)
{
    return arrays_map(m, uvs > 0 ? 0 : -1, uvs > 1 ? 1 : -1, nrm, col);
}

static void draw_range(int vmin, int vmax, int first, int count, const char *ibase)
{
    const char *ix = ibase + (size_t)first * 2;
    if (rgl.draw_range_elements)
        rgl.draw_range_elements(GL_TRIANGLES, (GLuint)vmin, (GLuint)vmax, count, GL_UNSIGNED_SHORT, ix);
    else
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, ix);
    dgk_gfx_tris += (uint32_t)(count / 3);
    dgk_gfx_draws++;
}

static void draw_spans(const r_mesh *m, const char *ibase)
{
    int s;
    if (caps.hw_tnl || m->nspan <= 1) {             /* one draw: the card transforms, or one span anyway */
        draw_range(0, m->nv ? m->nv - 1 : 0, 0, m->ni, ibase);
        return;
    }
    for (s = 0; s < m->nspan; s++)
        draw_range(m->span[s].vmin, m->span[s].vmax, m->span[s].first, m->span[s].count, ibase);
}

void r_mesh_draw_map(const r_mesh *m, int src0, int src1, int nrm, int col)
{
    draw_spans(m, arrays_map(m, src0, src1, nrm, col));
}

void r_mesh_draw_map3(const r_mesh *m, int src0, int src1, int src2, int nrm, int col)
{
    const char *ibase = arrays_map(m, src0, src1, nrm, col);
    if (src2 >= 0 && c.units > 2) {             /* unit 2's array for this draw only: the cache follows units 0-1 */
        const char *base = m->vbo ? NULL : (const char *)m->v;
        client_unit(2);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_FLOAT, (GLsizei)sizeof(r_vtx), base + (src2 ? offsetof(r_vtx, uv1) : offsetof(r_vtx, uv0)));
        draw_spans(m, ibase);
        client_unit(2);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        return;
    }
    draw_spans(m, ibase);
}

void r_mesh_draw_col(const r_mesh *m, int uvs, int nrm, int col)
{
    draw_spans(m, arrays_for(m, uvs, nrm, col));
}

void r_mesh_draw(const r_mesh *m, int uvs, int nrm)
{
    r_mesh_draw_col(m, uvs, nrm, 1);
}

void r_mesh_draw_part(const r_mesh *m, int first, int count, int uvs, int nrm)
{
    const char *ibase = arrays_for(m, uvs, nrm, 1);
    int k, vmin = 65535, vmax = 0;
    for (k = first; k < first + count; k++) {
        if (m->idx[k] < vmin)
            vmin = m->idx[k];
        if (m->idx[k] > vmax)
            vmax = m->idx[k];
    }
    if (count > 0)
        draw_range(vmin, vmax, first, count, ibase);
}

void r_mesh_draw_points(const r_mesh *m, int first, int count, int col)
{
    arrays_map(m, -1, -1, 0, col);
    glDrawArrays(GL_POINTS, first, count);
    dgk_gfx_draws++;
}

void r_mesh_immediate(const r_mesh *m, int uvs, int nrm)
{
    int k;
    r_arrays(0);
    glBegin(GL_TRIANGLES);
    for (k = 0; k < m->ni; k++) {
        const r_vtx *v = &m->v[m->idx[k]];
        glColor4ubv(v->rgba);
        if (nrm)
            glNormal3fv(v->nrm);
        if (uvs > 0)
            glTexCoord2fv(v->uv0);
        glVertex3fv(v->pos);
    }
    glEnd();
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    dgk_gfx_tris += (uint32_t)(m->ni / 3);
    dgk_gfx_draws++;
}

void r_mesh_release(r_mesh *m)
{
    if (m->vbo || m->ibo) {
        GLuint b[2];
        b[0] = m->vbo;
        b[1] = m->ibo;
        if (c.array_buf == m->vbo)
            bind_buffer(GL_ARRAY_BUFFER_ARB, 0);
        if (c.element_buf == m->ibo)
            bind_buffer(GL_ELEMENT_ARRAY_BUFFER_ARB, 0);
        rgl.delete_buffers(2, b);
    }
    m->vbo = m->ibo = 0;
    rm_free(m);
}

/* ---- Textures --------------------------------------------------------------------------------------------- */
void r_tex_aniso(float a)
{
    aniso = a < 1.0f ? 1.0f : a;
}

int r_tex_dxt1(void)
{
    return caps.s3tc && rgl.compressed_tex_image_2d;
}

GLuint r_tex_make(const uint8_t *rgba, int w, int h, int flags)
{
    GLuint tex = 0;
    int level = 0, dxt = (flags & R_TEX_DXT1) && r_tex_dxt1();
    uint8_t *a = NULL, *b = NULL, *z = NULL;
    const uint8_t *cur = rgba;
    if ((flags & R_TEX_MIPMAP) && (w > 1 || h > 1)) {
        a = (uint8_t *)malloc((size_t)(w / 2 > 0 ? w / 2 : 1) * (size_t)(h / 2 > 0 ? h / 2 : 1) * 4);
        b = (uint8_t *)malloc((size_t)(w / 4 > 0 ? w / 4 : 1) * (size_t)(h / 4 > 0 ? h / 4 : 1) * 4);
        if (!a || !b)
            goto out;
    }
    if (dxt && !(z = (uint8_t *)malloc(ri_dxt1_size(w, h))))
        goto out;
    glGenTextures(1, &tex);
    r_tex(0, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (;;) {
        if (dxt) {
            GLsizei n = (GLsizei)ri_dxt1_size(w, h);
            ri_dxt1(cur, w, h, z);
            rgl.compressed_tex_image_2d(GL_TEXTURE_2D, level, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, w, h, 0, n, z);
            r_tex_bytes += (unsigned long)n;
        } else {
            glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, cur);
            r_tex_bytes += (unsigned long)w * (unsigned long)h * 4;
        }
        if (!(flags & R_TEX_MIPMAP) || (w == 1 && h == 1))
            break;
        {
            uint8_t *dst = cur == a ? b : a;     /* ping-pong between two buffers, a level each */
            tu_mip(cur, w, h, dst);
            if (flags & R_TEX_CUTOUT) {         /* a cut-out stays one: alpha 0 or 1 at every level */
                long k, n = (long)(w > 1 ? w / 2 : 1) * (h > 1 ? h / 2 : 1);
                for (k = 0; k < n; k++)
                    dst[k * 4 + 3] = dst[k * 4 + 3] >= 128 ? 255 : 0;
            }
            cur = dst;
        }
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        level++;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flags & R_TEX_POINT ? GL_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                    flags & R_TEX_MIPMAP ? (flags & R_TEX_POINT ? GL_NEAREST_MIPMAP_NEAREST
                                            : flags & R_TEX_TRILINEAR ? GL_LINEAR_MIPMAP_LINEAR
                                                                      : GL_LINEAR_MIPMAP_NEAREST)
                                         : (flags & R_TEX_POINT ? GL_NEAREST : GL_LINEAR));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, flags & R_TEX_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, flags & R_TEX_CLAMP ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    if ((flags & R_TEX_MIPMAP) && aniso > 1.0f && caps.max_aniso > 1.0f)     /* (minification: mipmapped only) */
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso < caps.max_aniso ? aniso : caps.max_aniso);
out:
    free(a);
    free(b);
    free(z);
    return tex;
}

void r_tex_free(GLuint *tex)
{
    int u;
    if (!*tex)
        return;
    for (u = 0; u < c.units; u++)
        if (c.tex[u] == *tex)
            r_tex(u, 0);
    glDeleteTextures(1, tex);
    *tex = 0;
}

void r_tex_sub(GLuint tex, int x, int y, int w, int h, const uint8_t *rgba)
{
    r_tex(0, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    r_tex_bytes += (unsigned long)w * (unsigned long)h * 4;
}

/* ---- Programs --------------------------------------------------------------------------------------------- */
GLuint r_prog_make(GLenum target, const char *text, const char *name)
{
    GLuint p = 0;
    GLint pos = -1;
    const char *msg;
    r_prog_error[0] = 0;
    if (!rgl.program_string || !(target == GL_VERTEX_PROGRAM_ARB ? caps.vp : caps.fp)) {
        snprintf(r_prog_error, sizeof r_prog_error, "%s: no %s", name,
                 target == GL_VERTEX_PROGRAM_ARB ? "GL_ARB_vertex_program" : "GL_ARB_fragment_program");
        return 0;
    }
    while (glGetError() != GL_NO_ERROR)
        continue;
    rgl.gen_programs(1, &p);
    rgl.bind_program(target, p);
    rgl.program_string(target, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(text), text);
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &pos);
    if (glGetError() != GL_NO_ERROR || pos != -1) {
        msg = (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB);
        snprintf(r_prog_error, sizeof r_prog_error, "%s at %d: %s", name, (int)pos, msg && *msg ? msg : "?");
        dgk_log("GB-PROG %s", r_prog_error);
        rgl.bind_program(target, 0);
        rgl.delete_programs(1, &p);
        return 0;
    }
    rgl.bind_program(target, 0);
    return p;
}

void r_prog_free(GLuint *prog)
{
    if (*prog && rgl.delete_programs)
        rgl.delete_programs(1, prog);
    *prog = 0;
}

/* ---- Render targets --------------------------------------------------------------------------------------- */
int r_rt_make(r_rt *rt, int w, int h)
{
    static const GLenum depths[2] = { GL_DEPTH_COMPONENT24_ARB, GL_DEPTH_COMPONENT16_ARB };
    GLenum status = 0;
    int k;
    memset(rt, 0, sizeof *rt);
    if (!caps.fbo)
        return -1;
    rt->w = w;
    rt->h = h;
    glGenTextures(1, &rt->tex);
    r_tex(0, rt->tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    r_tex(0, 0);
    rgl.gen_framebuffers(1, &rt->fb);
    rgl.gen_renderbuffers(1, &rt->depth);
    rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, rt->fb);
    rgl.framebuffer_texture_2d(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, rt->tex, 0);
    for (k = 0; k < 2; k++) {                   /* a 24-bit depth buffer, else 16 */
        rgl.bind_renderbuffer(GL_RENDERBUFFER_EXT, rt->depth);
        rgl.renderbuffer_storage(GL_RENDERBUFFER_EXT, depths[k], w, h);
        rgl.framebuffer_renderbuffer(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, rt->depth);
        status = rgl.check_framebuffer_status(GL_FRAMEBUFFER_EXT);
        if (status == GL_FRAMEBUFFER_COMPLETE_EXT)
            break;
    }
    rgl.bind_renderbuffer(GL_RENDERBUFFER_EXT, 0);
    rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE_EXT) {
        dgk_log("GB-RT %dx%d incomplete (status %04x)", w, h, (unsigned)status);
        r_rt_free(rt);
        return -1;
    }
    return 0;
}

int r_rt_make_depth(r_rt *rt, int w, int h)
{
    static const GLenum depths[2] = { GL_DEPTH_COMPONENT24_ARB, GL_DEPTH_COMPONENT16_ARB };
    GLenum status = 0;
    int k;
    memset(rt, 0, sizeof *rt);
    if (!caps.fbo || !caps.depth_tex)
        return -1;
    rt->w = w;
    rt->h = h;
    glGenTextures(1, &rt->tex);
    rgl.gen_framebuffers(1, &rt->fb);
    for (k = 0; k < 2; k++) {                   /* 24 bits, else 16 */
        r_tex(0, rt->tex);
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)depths[k], w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        r_tex(0, 0);
        rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, rt->fb);
        rgl.framebuffer_texture_2d(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, rt->tex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        status = rgl.check_framebuffer_status(GL_FRAMEBUFFER_EXT);
        if (status == GL_FRAMEBUFFER_COMPLETE_EXT)
            break;
    }
    rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, 0);
    while (glGetError() != GL_NO_ERROR)
        continue;
    if (status != GL_FRAMEBUFFER_COMPLETE_EXT) {
        dgk_log("GB-RT depth %dx%d incomplete (status %04x)", w, h, (unsigned)status);
        r_rt_free(rt);
        return -1;
    }
    return 0;
}

void r_rt_bind(const r_rt *rt)
{
    if (!rgl.bind_framebuffer)
        return;
    rgl.bind_framebuffer(GL_FRAMEBUFFER_EXT, rt ? rt->fb : 0);
    if (rt)
        glViewport(0, 0, rt->w, rt->h);
    else
        glViewport(0, 0, screen_w, screen_h);
}

void r_rt_free(r_rt *rt)
{
    if (rt->fb && rgl.delete_framebuffers)
        rgl.delete_framebuffers(1, &rt->fb);
    if (rt->depth && rgl.delete_renderbuffers)
        rgl.delete_renderbuffers(1, &rt->depth);
    r_tex_free(&rt->tex);
    memset(rt, 0, sizeof *rt);
}

/* ---- Camera ----------------------------------------------------------------------------------------------- */
void r_cam_persp(r_cam *cam, float fovy, float aspect, float znear, float zfar)
{
    m4_perspective(&cam->proj, fovy, aspect, znear, zfar);
}

void r_cam_look(r_cam *cam, const float eye[3], const float at[3], const float up[3])
{
    m4_lookat(&cam->view, eye, at, up);
}

void r_cam_pixels(r_cam *cam, int w, int h, float d)
{
    float s = 2.0f * d * (float)tan(60.0 * VM_PI / 360.0) / (float)h;
    m4_perspective(&cam->proj, 60.0f, (float)w / (float)h, 1.0f, 4096.0f);
    m4_identity(&cam->view);
    cam->view.m[0] = s;
    cam->view.m[5] = -s;
    cam->view.m[12] = -0.5f * (float)w * s;
    cam->view.m[13] = 0.5f * (float)h * s;
    cam->view.m[14] = -d;
}

void r_cam_load(const r_cam *cam, const mat4 *model)
{
    mat4 mv;
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(cam->proj.m);
    glMatrixMode(GL_MODELVIEW);
    if (model) {
        m4_mul(&mv, &cam->view, model);
        glLoadMatrixf(mv.m);
    } else
        glLoadMatrixf(cam->view.m);
}

int r_read_rgb(uint8_t *rgb, int w, int h)
{
    long row = (long)w * 3;
    int y;
    uint8_t *tmp = (uint8_t *)malloc((size_t)row);
    if (!tmp)
        return -1;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    if (glGetError() != GL_NO_ERROR) {
        free(tmp);
        return -1;
    }
    for (y = 0; y < h / 2; y++) {               /* GL's rows are bottom-up */
        memcpy(tmp, rgb + y * row, (size_t)row);
        memcpy(rgb + y * row, rgb + (h - 1 - y) * row, (size_t)row);
        memcpy(rgb + (h - 1 - y) * row, tmp, (size_t)row);
    }
    free(tmp);
    return 0;
}
