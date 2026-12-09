/* rmesh.h - GLBENCH's meshes on the CPU side: vertices with a position, a normal, a colour and two UV sets,
 * 16-bit triangle indices, the generators the tests use, and the split into draws of at most R_WINDOW
 * vertices. No GL (r.c uploads and draws them); tests/unit/test_glb.c checks the split.
 *
 * Why the split: DOS-GL's Matrox fast path keeps transformed vertices in 256 slots keyed by index & 255
 * (RetroGPU conformance t63; Pilot Islands' render/mesh.c). Two corners of a triangle in one slot cost a cold
 * copy, and a vertex used again after another has taken its slot is transformed again. rm_windows rewrites a
 * mesh so that each draw (span) uses only the vertices first..first+255 of its own run: no two of its vertices
 * share a slot, and each is transformed once per draw. Vertices on a span's edge are copied into the next. */
#ifndef RMESH_H
#define RMESH_H
#include <stdint.h>

#define R_WINDOW 256

typedef struct r_vtx {
    float pos[3], nrm[3];
    uint8_t rgba[4];
    float uv0[2], uv1[2];
} r_vtx;

typedef struct r_span {
    int first, count;           /* indices [first, first + count) */
    int vmin, vmax;             /* the vertices they use: vmax - vmin < R_WINDOW after rm_windows */
} r_span;

typedef struct r_mesh {
    r_vtx *v;
    uint16_t *idx;
    int nv, ni, max_v, max_i;
    r_span *span;
    int nspan;
    int overflow;               /* a vertex or index did not fit: the mesh is incomplete */
    unsigned vbo, ibo;          /* GL buffers (r.c); 0: client arrays */
} r_mesh;

int  rm_init(r_mesh *m, int max_v, int max_i);       /* 0, or -1 out of memory */
void rm_free(r_mesh *m);                             /* the CPU arrays */
int  rm_vertex(r_mesh *m, const r_vtx *v);           /* its index */
void rm_tri(r_mesh *m, int a, int b, int c);
/* A torus about the y axis: ring radius R, tube radius r, seg segments round the ring and ring round the tube;
 * uv0 tiles 4 x 2 over it, uv1 12 x 6 (a detail layer), colours a gradient round the ring and back.
 * (seg+1)(ring+1) vertices, 2 seg ring triangles. */
void rm_torus(r_mesh *m, float R, float r, int seg, int ring);
/* A quad (two triangles) from four corners in order, with uv0 and uv1 from uv[4][2], one colour. */
void rm_quad(r_mesh *m, const float p[4][3], const float uv[4][2], uint32_t rgba);
/* Rewrite the mesh into spans of at most R_WINDOW vertices (above): 0, or -1 when it would need more than
 * 65535 vertices or memory runs out (the mesh is left as it was, one span). Call it once, after building. */
int  rm_windows(r_mesh *m);
/* One span over the whole mesh (no split), for meshes far under R_WINDOW vertices. */
int  rm_one_span(r_mesh *m);

#endif
