/* rmesh.c - meshes on the CPU side (rmesh.h). */
#include "rmesh.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f

int rm_init(r_mesh *m, int max_v, int max_i)
{
    memset(m, 0, sizeof *m);
    m->v = (r_vtx *)calloc((size_t)max_v, sizeof *m->v);
    m->idx = (uint16_t *)calloc((size_t)max_i, sizeof *m->idx);
    if (!m->v || !m->idx) {
        rm_free(m);
        return -1;
    }
    m->max_v = max_v;
    m->max_i = max_i;
    return 0;
}

void rm_free(r_mesh *m)
{
    free(m->v);
    free(m->idx);
    free(m->span);
    m->v = NULL;
    m->idx = NULL;
    m->span = NULL;
    m->nv = m->ni = m->nspan = m->max_v = m->max_i = 0;
}

int rm_vertex(r_mesh *m, const r_vtx *v)
{
    if (m->nv >= m->max_v || m->nv >= 65536) {
        m->overflow = 1;
        return 0;
    }
    m->v[m->nv] = *v;
    return m->nv++;
}

void rm_tri(r_mesh *m, int a, int b, int c)
{
    if (m->ni + 3 > m->max_i) {
        m->overflow = 1;
        return;
    }
    m->idx[m->ni++] = (uint16_t)a;
    m->idx[m->ni++] = (uint16_t)b;
    m->idx[m->ni++] = (uint16_t)c;
}

void rm_torus(r_mesh *m, float R, float r, int seg, int ring)
{
    int i, j, base = m->nv;
    for (i = 0; i <= seg; i++) {
        float a = 2 * PI_F * i / seg, ca = cosf(a), sa = sinf(a);
        for (j = 0; j <= ring; j++) {
            float b = 2 * PI_F * j / ring, cb = cosf(b), sb = sinf(b);
            r_vtx v;
            float t = (float)i / seg, w = 0.5f - 0.5f * ca;   /* w: 0 to 1 and back round the ring */
            v.nrm[0] = cb * ca;
            v.nrm[1] = sb;
            v.nrm[2] = cb * sa;
            v.pos[0] = (R + r * cb) * ca;
            v.pos[1] = r * sb;
            v.pos[2] = (R + r * cb) * sa;
            v.rgba[0] = (uint8_t)(140 + 115 * w);           /* cool to warm and back round the ring */
            v.rgba[1] = (uint8_t)(170 + 50 * sb * sb);
            v.rgba[2] = (uint8_t)(255 - 115 * w);
            v.rgba[3] = 255;
            v.uv0[0] = 4.0f * t;
            v.uv0[1] = 2.0f * j / ring;
            v.uv1[0] = 12.0f * t;
            v.uv1[1] = 6.0f * j / ring;
            rm_vertex(m, &v);
        }
    }
    for (i = 0; i < seg; i++)
        for (j = 0; j < ring; j++) {
            int a = base + i * (ring + 1) + j, b = a + ring + 1;
            rm_tri(m, a, a + 1, b);
            rm_tri(m, b, a + 1, b + 1);
        }
}

void rm_quad(r_mesh *m, const float p[4][3], const float uv[4][2], uint32_t rgba)
{
    int k, base = m->nv;
    float e1[3], e2[3], n[3], l;
    for (k = 0; k < 3; k++) {
        e1[k] = p[1][k] - p[0][k];
        e2[k] = p[3][k] - p[0][k];
    }
    n[0] = e1[1] * e2[2] - e1[2] * e2[1];
    n[1] = e1[2] * e2[0] - e1[0] * e2[2];
    n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (k = 0; k < 4; k++) {
        r_vtx v;
        int c;
        for (c = 0; c < 3; c++) {
            v.pos[c] = p[k][c];
            v.nrm[c] = l > 0 ? n[c] / l : 0;
        }
        v.rgba[0] = (uint8_t)(rgba >> 24);
        v.rgba[1] = (uint8_t)(rgba >> 16);
        v.rgba[2] = (uint8_t)(rgba >> 8);
        v.rgba[3] = (uint8_t)rgba;
        v.uv0[0] = v.uv1[0] = uv[k][0];
        v.uv0[1] = v.uv1[1] = uv[k][1];
        rm_vertex(m, &v);
    }
    rm_tri(m, base, base + 1, base + 2);
    rm_tri(m, base, base + 2, base + 3);
}

int rm_one_span(r_mesh *m)
{
    free(m->span);
    m->span = (r_span *)malloc(sizeof *m->span);
    if (!m->span)
        return -1;
    m->span[0].first = 0;
    m->span[0].count = m->ni;
    m->span[0].vmin = 0;
    m->span[0].vmax = m->nv ? m->nv - 1 : 0;
    m->nspan = 1;
    return 0;
}

int rm_windows(r_mesh *m)
{
    /* Each index can bring at most one new vertex into its span: ni vertices at most. */
    int cap = m->ni > 0 ? m->ni : 1, ntri = m->ni / 3, t, k, nv = 0, base = 0, inwin = 0, ns = 0;
    int *map = (int *)malloc((size_t)(m->nv > 0 ? m->nv : 1) * sizeof *map);
    int *win = (int *)malloc(R_WINDOW * sizeof *win);       /* the source vertices in the open span */
    r_vtx *v = (r_vtx *)malloc((size_t)cap * sizeof *v);
    uint16_t *idx = (uint16_t *)malloc((size_t)cap * sizeof *idx);
    r_span *span = (r_span *)malloc((size_t)(ntri > 0 ? ntri : 1) * sizeof *span);
    if (!map || !win || !v || !idx || !span)
        goto fail;
    for (k = 0; k < m->nv; k++)
        map[k] = -1;
    span[0].first = 0;
    for (t = 0; t < ntri; t++) {
        const uint16_t *c = m->idx + t * 3;
        int need = 0;
        for (k = 0; k < 3; k++)
            need += map[c[k]] < 0 && (k == 0 || c[k] != c[0]) && (k < 2 || c[k] != c[1]);
        if (inwin + need > R_WINDOW) {                      /* close the span, start another */
            span[ns].count = t * 3 - span[ns].first;
            span[ns].vmin = base;
            span[ns].vmax = nv - 1;
            ns++;
            span[ns].first = t * 3;
            for (k = 0; k < inwin; k++)
                map[win[k]] = -1;
            base = nv;
            inwin = 0;
        }
        for (k = 0; k < 3; k++) {
            if (map[c[k]] < 0) {
                if (nv >= 65536)
                    goto fail;
                map[c[k]] = nv;
                v[nv++] = m->v[c[k]];
                win[inwin++] = c[k];
            }
            idx[t * 3 + k] = (uint16_t)map[c[k]];
        }
    }
    span[ns].count = ntri * 3 - span[ns].first;
    span[ns].vmin = base;
    span[ns].vmax = nv > base ? nv - 1 : base;
    ns++;
    free(m->v);
    free(m->idx);
    free(m->span);
    m->v = v;
    m->idx = idx;
    m->span = span;
    m->nv = nv;
    m->ni = ntri * 3;
    m->max_v = cap;
    m->max_i = cap;
    m->nspan = ns;
    free(map);
    free(win);
    return 0;
fail:
    free(map);
    free(win);
    free(v);
    free(idx);
    free(span);
    rm_one_span(m);
    return -1;
}
