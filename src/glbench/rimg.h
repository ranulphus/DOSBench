/* rimg.h - GLBENCH's textures made on the host: procedural images and DXT1 blocks (mipmap levels are
 * src/core/texutil.c's box filter). No GL and integer arithmetic only, so every platform and optimisation level
 * makes the same bytes (the host test's frame CRCs, tests/unit/test_glb.c). Images are RGBA8, rows top first. */
#ifndef RIMG_H
#define RIMG_H
#include <stddef.h>
#include <stdint.h>

/* A checker of cells x cells squares in colours a and b (0xRRGGBB), shaded by a gradient across and a little
 * hashed grain (seed). */
void ri_checker(uint8_t *rgba, int w, int h, int cells, uint32_t a, uint32_t b, int seed);
/* Grey value noise from lo to hi, tiling (lattice of cells x cells, interpolated): a detail texture. */
void ri_noise(uint8_t *rgba, int w, int h, int cells, int lo, int hi, int seed);
/* A tangent-space normal map of round bumps, cells x cells of them (each a hemisphere's normals inside a circle
 * of 7/16 of its cell, flat (0, 0, 1) between), packed as colour: 128 + 127 x the component. Tiles. */
void ri_bumps(uint8_t *rgba, int w, int h, int cells);
/* DXT1 (GL_COMPRESSED_RGB_S3TC_DXT1_EXT): bytes for a w x h level, and the blocks of an opaque image (each 4x4
 * block's colour bounding box as its two end points, every texel the nearest of the four colours; blocks past
 * a side smaller than 4 repeat its last texel). */
size_t ri_dxt1_size(int w, int h);
void ri_dxt1(const uint8_t *rgba, int w, int h, uint8_t *out);

#endif
