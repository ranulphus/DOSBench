/* test_glb.c - GLBENCH's CPU-side helpers: the split of meshes into 256-vertex spans (DOS-GL's fast-path slots,
 * rmesh.h), DXT1 blocks and the procedural images (rimg.h), the normal map among them. */
#include "unit.h"
#include "rimg.h"
#include "rmesh.h"
#include <stdlib.h>
#include <string.h>

/* Every span's indices lie in its window of at most 256 vertices, the spans cover the indices in order, and each
 * triangle's corners are the same vertices as before the split. */
static void check_split(const r_mesh *before_v, const uint16_t *before_i, int ntri, const r_mesh *m)
{
    int s, k, next = 0, bad_window = 0, bad_slot = 0, bad_geom = 0;
    CHECK(m->ni == ntri * 3);
    for (s = 0; s < m->nspan; s++) {
        const r_span *p = &m->span[s];
        CHECK(p->first == next);
        next = p->first + p->count;
        bad_window += p->vmax - p->vmin >= R_WINDOW || p->vmin < 0 || p->vmax >= m->nv;
        for (k = p->first; k < p->first + p->count; k++)
            bad_slot += m->idx[k] < p->vmin || m->idx[k] > p->vmax;
    }
    CHECK(next == m->ni);
    CHECK(bad_window == 0);
    CHECK(bad_slot == 0);
    for (k = 0; k < ntri * 3; k++)
        bad_geom += memcmp(&before_v->v[before_i[k]], &m->v[m->idx[k]], sizeof(r_vtx)) != 0;
    CHECK(bad_geom == 0);
}

static void split_case(r_mesh *m)
{
    r_mesh copy;
    uint16_t *idx = (uint16_t *)malloc((size_t)m->ni * sizeof *idx);
    int ntri = m->ni / 3;
    CHECK(idx != NULL);
    if (!idx)
        return;
    memcpy(idx, m->idx, (size_t)m->ni * sizeof *idx);
    CHECK(rm_init(&copy, m->nv, 3) == 0);
    memcpy(copy.v, m->v, (size_t)m->nv * sizeof *copy.v);
    CHECK(rm_windows(m) == 0);
    check_split(&copy, idx, ntri, m);
    rm_free(&copy);
    free(idx);
}

void unit_run(void)
{
    r_mesh m;
    uint8_t img[16 * 4], a[64 * 64 * 4], b[64 * 64 * 4], blk[8];
    int i, lo = 255, hi = 0, same, clear = 0;

    /* A torus far over 256 vertices: several spans. */
    CHECK(rm_init(&m, 49 * 25, 48 * 24 * 6) == 0);
    rm_torus(&m, 1.0f, 0.4f, 48, 24);
    CHECK(!m.overflow && m.nv == 49 * 25 && m.ni == 48 * 24 * 6);
    split_case(&m);
    CHECK(m.nspan >= 5);
    rm_free(&m);

    /* Triangles whose corners are 256 apart (RetroGPU t63's clash): each lands in its own window. */
    CHECK(rm_init(&m, 600, 600 * 3) == 0);
    for (i = 0; i < 600; i++) {
        r_vtx v;
        memset(&v, 0, sizeof v);
        v.pos[0] = (float)i;
        rm_vertex(&m, &v);
    }
    for (i = 0; i + 257 < 600; i++)
        rm_tri(&m, i, i + 256, i + 1);
    rm_tri(&m, 5, 5, 300);                      /* a degenerate one keeps its shape */
    split_case(&m);
    rm_free(&m);

    /* An empty mesh and a small one: one span. */
    CHECK(rm_init(&m, 4, 6) == 0);
    CHECK(rm_windows(&m) == 0 && m.nspan == 1 && m.span[0].count == 0);
    rm_free(&m);

    /* DXT1: sizes, one colour, two colours. */
    CHECK(ri_dxt1_size(1, 1) == 8 && ri_dxt1_size(4, 4) == 8 && ri_dxt1_size(8, 4) == 16 &&
          ri_dxt1_size(256, 256) == 64 * 64 * 8);
    for (i = 0; i < 16; i++) {
        img[i * 4 + 0] = 255; img[i * 4 + 1] = 0; img[i * 4 + 2] = 0; img[i * 4 + 3] = 255;
    }
    ri_dxt1(img, 4, 4, blk);
    CHECK(blk[0] == 0x00 && blk[1] == 0xF8 && blk[2] == 0x00 && blk[3] == 0xF8);     /* red, both ends */
    CHECK(blk[4] == 0 && blk[5] == 0 && blk[6] == 0 && blk[7] == 0);
    for (i = 0; i < 16; i++)                    /* black and white, alternating */
        img[i * 4 + 0] = img[i * 4 + 1] = img[i * 4 + 2] = (uint8_t)(i & 1 ? 0 : 255);
    ri_dxt1(img, 4, 4, blk);
    CHECK(blk[0] == 0xFF && blk[1] == 0xFF && blk[2] == 0x00 && blk[3] == 0x00);     /* white > black */
    CHECK(blk[4] == 0x44 && blk[5] == 0x44 && blk[6] == 0x44 && blk[7] == 0x44);     /* 0,1,0,1,... */
    ri_dxt1(img, 2, 2, blk);                    /* a level under 4x4: its texels repeat */
    CHECK(blk[0] == 0xFF && blk[2] == 0x00);

    /* The images: in range, opaque, the same for the same seed. */
    ri_noise(a, 64, 64, 8, 150, 255, 2);
    for (i = 0; i < 64 * 64; i++) {
        lo = a[i * 4] < lo ? a[i * 4] : lo;
        hi = a[i * 4] > hi ? a[i * 4] : hi;
        clear += a[i * 4 + 3] != 255;
    }
    CHECK(lo >= 150 && hi <= 255 && hi > lo && !clear);
    ri_noise(b, 64, 64, 8, 150, 255, 2);
    CHECK(!memcmp(a, b, sizeof a));
    ri_noise(b, 64, 64, 8, 150, 255, 3);
    CHECK(memcmp(a, b, sizeof a) != 0);
    ri_checker(a, 64, 64, 8, 0xE8D8B0u, 0x8090A8u, 1);
    ri_checker(b, 64, 64, 8, 0xE8D8B0u, 0x8090A8u, 1);
    same = !memcmp(a, b, sizeof a);
    CHECK(same && a[3] == 255 && a[64 * 64 * 4 - 1] == 255);

    /* The normal map: unit normals (127 a unit, within rounding), facing out of the surface, flat between the
     * bumps, tilted away from each bump's centre inside it, the same every time. 64x64 in 4x4 bumps: cells of 16. */
    ri_bumps(a, 64, 64, 4);
    for (i = same = 0; i < 64 * 64; i++) {
        int nx = a[i * 4] - 128, ny = a[i * 4 + 1] - 128, nz = a[i * 4 + 2] - 128, l2 = nx * nx + ny * ny + nz * nz;
        same += l2 < 125 * 125 || l2 > 129 * 129 || nz < 0 || a[i * 4 + 3] != 255;
    }
    CHECK(same == 0);
    CHECK(a[0] == 128 && a[1] == 128 && a[2] == 255);                       /* a cell's corner: flat */
    CHECK(a[(8 * 64 + 2) * 4] < 128 && a[(8 * 64 + 13) * 4] > 128);         /* left and right of a centre */
    CHECK(a[(2 * 64 + 8) * 4 + 1] < 128 && a[(13 * 64 + 8) * 4 + 1] > 128); /* rows before and after it */
    CHECK(!memcmp(a, a + 16 * 4, 16 * 4));                                  /* the next cell along the same */
    ri_bumps(b, 64, 64, 4);
    CHECK(!memcmp(a, b, sizeof a));
}
