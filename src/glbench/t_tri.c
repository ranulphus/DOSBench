/* t_tri.c - the triangle tests (docs/tests.md): DOSBench's S2 rebuilt (synth.c's tri tests, their meaning kept),
 * the same draws through the card's transform where it has one, lit by GL and by a vertex program.
 *
 * A grid of cells of two right isosceles triangles each (so "16 pixels" is a triangle's area), laid out in pixels
 * and drawn through the full perspective transform (r_cam_pixels), as synth.c does: independent triangles (three
 * vertices of their own each) or a mesh sharing them. Copies of the grid, each shifted a few pixels, make up about
 * 16384 triangles a frame. Gouraud colours; no depth, blend or cull. Ktris/s. The registry's param is the area in
 * pixels (4, 16, 64) + 1000 x mesh + 10000 x textured (a 64x64 checker, bilinear) + 100000 x the path:
 *
 *   0  client arrays: DOSBench's default (GF2L*, GF2M*, GF2T16 as S2L*, S2M*, S2T16)
 *   1  immediate mode, a glBegin/glEnd for the grid (GF2I16, as S2SI16)
 *   2  vertex buffer objects (GF2V16)
 *   3  vertex buffer objects on a card that transforms in hardware (GL_DGL_hw_tnl): GF2H16
 *   4  the same lit by one GL light, directional, the colours as the material (GF2HLT)
 *   5  path 4's transform and light by an ARB vertex program instead (GF5VP: GL_ARB_vertex_program)
 *
 * The lit paths' normals wave across the grid. The pixel view scales x and y by s and z by 1, so a normal comes to
 * eye space through diag(1/s, -1/s, 1): each is stored as (s nx, -s ny, nz), and arrives as (nx, ny, nz), a unit
 * vector, without GL_NORMALIZE. Each copy of a grid is one draw: its rows are under 128 vertices, so on DOS-GL's
 * Matrox fast path (256 slots by index & 255: rmesh.h) a vertex keeps its slot from its first use to its last. */
#include "gb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EYE_D 10.0f
#define TARGET 16384                    /* triangles a frame, about */

enum { P_ARRAYS, P_IMMEDIATE, P_VBO, P_TNL, P_TNL_LIT, P_VPROG };
static const char *const path_name[] = { "arrays", "immediate", "vbo", "vbo", "vbo", "vbo" };

/* The light: towards it in eye space, its ambient and diffuse (no specular; GL's light model ambient off). */
static const float light_dir[4] = { 0.3f, 0.45f, 0.84f, 0.0f };
static const float light_amb[4] = { 0.3f, 0.3f, 0.3f, 1.0f }, light_dif[4] = { 0.8f, 0.8f, 0.8f, 1.0f };

/* GL's lighting of path 4, as a program: the position by the modelview-projection, the normal by the modelview's
 * inverse transpose and normalised, colour x (ambient + diffuse x max(N.L, 0)). */
static const char vp_text[] =
    "!!ARBvp1.0\n"
    "ATTRIB pos = vertex.position;\n"
    "ATTRIB nrm = vertex.normal;\n"
    "PARAM mvp[4] = { state.matrix.mvp };\n"
    "PARAM mvit[4] = { state.matrix.modelview.invtrans };\n"
    "PARAM light = program.env[0];\n"
    "PARAM amb = program.env[1];\n"
    "PARAM dif = program.env[2];\n"
    "TEMP n, d;\n"
    "DP4 result.position.x, mvp[0], pos;\n"
    "DP4 result.position.y, mvp[1], pos;\n"
    "DP4 result.position.z, mvp[2], pos;\n"
    "DP4 result.position.w, mvp[3], pos;\n"
    "DP3 n.x, mvit[0], nrm;\n"
    "DP3 n.y, mvit[1], nrm;\n"
    "DP3 n.z, mvit[2], nrm;\n"
    "DP3 d.w, n, n;\n"
    "RSQ d.w, d.w;\n"
    "MUL n.xyz, n, d.w;\n"
    "DP3 d.x, n, light;\n"
    "MAX d.x, d.x, 0;\n"
    "MAD d.x, d.x, dif.x, amb.x;\n"
    "MUL result.color.xyz, vertex.color, d.x;\n"
    "MOV result.color.w, vertex.color.w;\n"
    "END\n";

typedef struct tri {
    r_mesh mesh;
    GLuint tex, vp;
    int copies, path, textured;
} tri;

static void vtx(r_vtx *v, float x, float y, uint32_t c, float s)
{
    float nx = 0.4f * sinf(0.045f * x + 0.013f * y), ny = 0.4f * cosf(0.06f * y - 0.021f * x), nz = 1.0f;
    float l = sqrtf(nx * nx + ny * ny + nz * nz);
    v->pos[0] = x;
    v->pos[1] = y;
    v->pos[2] = 0.0f;
    v->nrm[0] = s * nx / l;                     /* (eye space's normal through the pixel view: above) */
    v->nrm[1] = -s * ny / l;
    v->nrm[2] = nz / l;
    v->rgba[0] = (uint8_t)(c >> 24);
    v->rgba[1] = (uint8_t)(c >> 16);
    v->rgba[2] = (uint8_t)(c >> 8);
    v->rgba[3] = (uint8_t)c;
    v->uv0[0] = v->uv1[0] = x / 64.0f;
    v->uv0[1] = v->uv1[1] = y / 64.0f;
}

static int tri_setup(tctx *t)
{
    tri *s = (tri *)calloc(1, sizeof *s);
    int p = t->def->param, area = p % 1000, mesh = p / 1000 % 10, path = p / 100000;
    float leg = sqrtf(2.0f * (float)area), cell = mesh ? leg : leg + 1.0f, sc;
    int cols, rows, x, y, nv, ni;
    r_cam cam;
    t->p = s;
    if (!s)
        return -1;
    s->path = path;
    s->textured = p / 10000 % 10;
    if ((path == P_TNL || path == P_TNL_LIT) && !gb_tnl())
        return gb_skip(t, "GL_DGL_hw_tnl");
    if (path == P_VPROG && !caps.vp)
        return gb_skip(t, "GL_ARB_vertex_program");
    if (path >= P_VBO && !caps.vbo)
        return gb_skip(t, "GL_ARB_vertex_buffer_object");
    /* synth.c's grid: a square of TARGET / 2 cells, cut to the screen, copied to make up TARGET */
    cols = (int)sqrt(TARGET / 2.0);
    if (cols * cell > gb.w - 20)
        cols = (int)((gb.w - 20) / cell);
    rows = cols > 0 ? TARGET / 2 / cols : 0;
    if (rows * cell > gb.h - 20)
        rows = (int)((gb.h - 20) / cell);
    if (cols < 1 || rows < 1)
        return gb_skip(t, "a_larger_screen");
    s->copies = (int)(TARGET / (2.0 * cols * rows) + 0.5);
    if (s->copies < 1)
        s->copies = 1;
    nv = mesh ? (cols + 1) * (rows + 1) : cols * rows * 6;
    ni = cols * rows * 6;
    if (nv > 65535 || rm_init(&s->mesh, nv, ni) < 0)
        return -1;
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    sc = cam.view.m[0];
    if (mesh) {
        for (y = 0; y <= rows; y++)
            for (x = 0; x <= cols; x++) {
                uint32_t c = 0xFFu | (uint32_t)(64 + x * 191 / cols) << 24 | (uint32_t)(64 + y * 191 / rows) << 16 |
                             (uint32_t)(((x ^ y) & 1) ? 220 : 90) << 8;
                r_vtx v;
                vtx(&v, 10 + x * cell, 10 + y * cell, c, sc);
                rm_vertex(&s->mesh, &v);
            }
        for (y = 0; y < rows; y++)
            for (x = 0; x < cols; x++) {
                int i0 = y * (cols + 1) + x;
                rm_tri(&s->mesh, i0, i0 + cols + 1, i0 + 1);
                rm_tri(&s->mesh, i0 + 1, i0 + cols + 1, i0 + cols + 2);
            }
    } else {
        for (y = 0; y < rows; y++)
            for (x = 0; x < cols; x++) {
                float x0 = 10 + x * cell, y0 = 10 + y * cell;
                uint32_t c = 0xFFu | (uint32_t)(64 + x * 191 / cols) << 24 | (uint32_t)(64 + y * 191 / rows) << 16 |
                             (uint32_t)(((x ^ y) & 1) ? 220 : 90) << 8;
                r_vtx v[6];
                int k, b = s->mesh.nv;
                vtx(&v[0], x0, y0, c, sc);
                vtx(&v[1], x0, y0 + leg, c ^ 0x30300000u, sc);
                vtx(&v[2], x0 + leg, y0, c ^ 0x00303000u, sc);
                v[3] = v[2];
                v[4] = v[1];
                vtx(&v[5], x0 + leg, y0 + leg, c ^ 0x30003000u, sc);
                for (k = 0; k < 6; k++)
                    rm_vertex(&s->mesh, &v[k]);
                rm_tri(&s->mesh, b, b + 1, b + 2);
                rm_tri(&s->mesh, b + 3, b + 4, b + 5);
            }
    }
    if (s->mesh.overflow || rm_one_span(&s->mesh) < 0)
        return -1;
    if (path >= P_VBO && (r_mesh_upload(&s->mesh) < 0 || !s->mesh.vbo))
        return -1;
    if (s->textured) {
        uint8_t *img = (uint8_t *)malloc(64 * 64 * 4);
        if (!img)
            return -1;
        ri_checker(img, 64, 64, 8, 0xE0C890u, 0x6878A0u, 5);
        s->tex = r_tex_make(img, 64, 64, 0);
        free(img);
        if (!s->tex)
            return -1;
    }
    if (path == P_VPROG && !(s->vp = r_prog_make(GL_VERTEX_PROGRAM_ARB, vp_text, "GF5VP"))) {
        char *c;
        snprintf(t->note, sizeof t->note, "why=program:%.48s", r_prog_error);
        for (c = t->note + 4; *c; c++)
            if (*c == ' ' || *c == '=')
                *c = '_';
        return -1;
    }
    t->tris = (double)s->copies * cols * rows * 2;
    t->pixels = t->tris * area;
    x = snprintf(t->note, sizeof t->note, "copies=%d grid=%dx%d submit=%s", s->copies, cols, rows, path_name[path]);
    if (path == P_TNL || path == P_TNL_LIT)
        snprintf(t->note + x, sizeof t->note - (size_t)x, " tnl=%d%s", caps.hw_tnl, path == P_TNL_LIT ? " lit=1" : "");
    return 0;
}

static void tri_frame(tctx *t, int f)
{
    tri *s = (tri *)t->p;
    int c, lit = s->path == P_TNL_LIT, prog = s->path == P_VPROG;
    r_cam cam;
    mat4 m;
    (void)f;                                    /* every frame the same */
    r_clear(16 / 255.0f, 16 / 255.0f, 16 / 255.0f, 0);
    r_cam_pixels(&cam, gb.w, gb.h, EYE_D);
    r_depth(0, 0);
    r_cull(0);
    r_blend(R_BLEND_OFF);
    r_tex(0, s->tex);
    r_texenv(0, GL_MODULATE);
    r_tex(1, 0);
    if (lit) {
        static const float black[4] = { 0, 0, 0, 1 };
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();                       /* (the light's direction is in eye space) */
        glLightfv(GL_LIGHT0, GL_POSITION, light_dir);
        glLightfv(GL_LIGHT0, GL_AMBIENT, light_amb);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, light_dif);
        glLightfv(GL_LIGHT0, GL_SPECULAR, black);
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, black);
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        glEnable(GL_COLOR_MATERIAL);
        glEnable(GL_LIGHT0);
        glEnable(GL_LIGHTING);
    } else if (prog) {
        glEnable(GL_VERTEX_PROGRAM_ARB);
        rgl.bind_program(GL_VERTEX_PROGRAM_ARB, s->vp);
        rgl.program_env_4fv(GL_VERTEX_PROGRAM_ARB, 0, light_dir);
        rgl.program_env_4fv(GL_VERTEX_PROGRAM_ARB, 1, light_amb);
        rgl.program_env_4fv(GL_VERTEX_PROGRAM_ARB, 2, light_dif);
    }
    for (c = 0; c < s->copies; c++) {          /* each copy shifted, as synth.c's */
        m4_identity(&m);
        m4_translate(&m, (float)(c % 4) * 3.0f, (float)(c / 4 % 4) * 2.0f, 0.0f);
        r_cam_load(&cam, &m);
        if (s->path == P_IMMEDIATE)
            r_mesh_immediate(&s->mesh, s->textured, 0);
        else
            r_mesh_draw(&s->mesh, s->textured, lit || prog);
    }
    if (lit) {
        glDisable(GL_LIGHTING);
        glDisable(GL_LIGHT0);
        glDisable(GL_COLOR_MATERIAL);
    } else if (prog)
        glDisable(GL_VERTEX_PROGRAM_ARB);
    r_tex(0, 0);
}

static void tri_done(tctx *t)
{
    tri *s = (tri *)t->p;
    if (s) {
        r_prog_free(&s->vp);
        r_tex_free(&s->tex);
        r_mesh_release(&s->mesh);
    }
    free(s);
    t->p = NULL;
}

const test_impl impl_gbtri = { tri_setup, tri_frame, tri_done };
