# Tests

Every test runs through both APIs from one portable core (`src/core/`), with
the render backend (`src/backend/rb.h`) the only difference. IDs are at most
seven characters because saved frames are named `<tag><id>.PPM` (8.3).

The catalogue is the registry, `src/core/tests.json`: its order is the run
order, and both programs, the menu and the tools are built from it
(`tools/registry.py`). Related tests form a suite (Model gallery, Fill rate,
Triangle rate, Texture memory, State changes, Quake level); each keeps its own
ID and result line, marked `parent=<suite>`. `BENCHG --list` or
`BENCHGL --list` prints the registry. `--tests` takes IDs, three-character
prefixes (`S2M`), suites (`FILL`), groups (`basic`, `scene`, `model`, `synth`,
`level`), presets (`full`: scenes, models and feature tests; `scenes`;
`features`) or `all`, comma-separated; `--tests-from FILE` reads the list from
a file.

## Basic

| ID | Draws | Checks |
|---|---|---|
| B0TRI | clear, one Gouraud triangle, one bilinear textured quad | the whole path works: load, open, draw, read back, results |
| B1SCN | `GSTEST.DBS`, 100 frames: every game-scene feature in one small scene (a lit model with a distant level of detail, a banked track, an orbit, spinning and animated models, a decal, blended, additive and glowing quads, scrolling, warping, ramping and flickering surfaces, smoke, sparks and a shockwave, sky, fog, and a camera shot of each kind) | the scene runtime draws the same through both APIs and on every card |

## Game scenes (group `scene`, scored)

Short game-like 3D sequences, the bulk of a run and the only tests in the
DOSBench score (docs/methodology.md). Each is a version 2 `.DBS` file made by
a generator in `tools/` (procedural, permissively licensed or built from
LibreQuake) and drawn by the scene runtime (`src/core/gs.c`): every frame of
its story once, at 25 story frames per second, with camera shots cut between
them. Frame f is a pure function of f, so every card draws the same frames;
what differs is how long they take. `make scene-stats` shows what each asks of
a card per frame, from a host replay.

| ID | Scene | Per frame (host replay, 640x480) | Stresses |
|---|---|---|---|
| G1ARNA | Arena (`ARENA.DBS`, `tools/scene_arena.py`), 1000 frames: LibreQuake's e0m1 walked with a rocket launcher in hand; 30 rockets with smoke trails at soldiers and dogs (LibreQuake's MDLs, animated and lit on the CPU) that shoot back or run at the player and fall dead, exploding boxes, embers over the torches, Quake's two-layer scrolling sky, warped water and lava, two cut-aways watching fights | about 11k triangles (the world twice: two-pass lightmaps), 75 draw calls, 4 screens of fill | the game's CPU work (visibility, vertex animation and lighting), two passes, overdraw from smoke and the sky |
| G2RACE | Canyon race (`CANYON.DBS`, `tools/scene_canyon.py`), 1000 frames: six buggies with spinning wheels round a 2.4 km banked dirt loop in a sandstone canyon, natural arches over the road, boulders and cacti, dust behind every car, backfires, haze from 300 m; a helicopter view, chase, trackside, bumper, orbiting and under-the-arch shots | about 7k triangles, 4 screens of fill (up to 9, from dust) | geometry, fog, blended dust close to the camera |
| G3SPAC | Space battle (`SPACE.DBS`, `tools/scene_space.py`), 1000 frames: a station with a spinning ring, a cruiser crossing the field, 200 spinning asteroids at three levels of detail, two teams of nine fighters on banked loops, laser bolts, five fighters lost (fireball, sparks, debris, smoke, shockwave), a last explosion on the cruiser; stars, nebulae and a planet around the camera | about 12k triangles, 100 draw calls, 2.8 screens of fill | many objects, each with its own transform and CPU lighting; draw calls; additive particles |
| G4CITY | City at dusk (`CITY.DBS`, `tools/scene_city.py`), 900 frames: 14 x 14 blocks with towers downtown, a river and bridges; the sky darkens and stars come out while windows light up one by one (an additive window pass over every facade), street lamps come on, 300 cars with head and tail lights, a helicopter with a searchlight; an orbit over downtown, the helicopter, a street corner, a dashboard, round the tallest tower, along the river | about 9k triangles, 290 draw calls (420 over the whole city), 5.5 screens of fill | fill and overdraw, many small draws, additive lights |

## Synthetic (group `synth`)

Geometry is laid out in pixels and drawn through the standard perspective
projection at a fixed eye distance, so it goes through the same transform
path as the scenes. Depth testing is off.

| ID | Draws | Reported |
|---|---|---|
| S1FLAT, S1GOUR | 8 full-screen layers (2 in `--quick`), flat or Gouraud | Mpixels/s |
| S1TEXP, S1TEXB | the same, textured 256x256, point-sampled or bilinear | Mpixels/s |
| S1BLND | textured bilinear, alpha-blended layers (the first is opaque) | Mpixels/s |
| S1FOG | textured bilinear, linear fog at 50% | Mpixels/s |
| S2L4, S2L16, S2L64 | 16384 Gouraud triangles of 4, 16 and 64 pixels, independent vertices | Ktris/s |
| S2M4, S2M16, S2M64 | the same as a shared-vertex grid mesh | Ktris/s |
| S2T16 | 16-pixel mesh, textured bilinear | Ktris/s |
| S2SA16, S2SL16, S2SI16 | 16-pixel mesh through GL vertex arrays, display lists, immediate mode (OpenGL only) | Ktris/s |
| S3UPL | a 256x256 texture replaced and drawn 4 times a frame | Mtexels/s uploaded |
| S3WS8, S3WS24 | 8 or 24 mipmapped 256x256 textures, one 64x64 quad each | fps, KB uploaded per frame |
| S3SUB | a 128x128 texture drawn as 16 quads, its 16 32x32 rectangles replaced first each frame (GLQuake's lightmaps; OpenGL only) | Mtexels/s uploaded |
| S3SUBI | the same, each rectangle replaced just before its quad is drawn (Quake 2 refilling its dynamic lightmap; OpenGL only) | Mtexels/s uploaded |
| S4D1, S4D16 | 8192 textured 16-pixel triangles, a draw call per 1 or 16 triangles | Ktris/s |
| S4T1, S4T16 | the same with a texture change per draw call | Ktris/s |
| S4B1, S4B16 | the same with a blend change per draw call | Ktris/s |

Notes:
- S2 triangles are right isosceles triangles, so "16 pixels" is the area.
- S3WS8 fits a 2 MB Glide TMU (8 x 171 KB); S3WS24 does not, so the Glide
  backend evicts and re-downloads every frame. DOS-GL keeps textures in the
  card's VRAM, so on a 16 or 32 MB card S3WS24 does not thrash there: that
  difference is what the test shows.
- The state-change cost (microseconds per change) is derived by
  `tools/report.py`: (S4Tk or S4Bk frame time - S4Dk frame time) / changes.

## Models (group `model`)

A camera orbits the model (360 frames a revolution), depth-tested, back faces
culled (the teapot is two-sided), textures modulated, bilinear and
mipmapped. Neither API path lights vertices, so `tools/assets.py` bakes a
fixed directional light into the vertex colours.

| ID | Scene | Triangles |
|---|---|---|
| M1TP4K, M1TP16, M1TP64 | Utah teapot, tessellated from the Bezier patches | 4.5k, 16k, 65k |
| M2BUNY | Stanford bunny (`bun_zipper.ply`) | 69k |
| M2DRGN | Stanford dragon (`dragon_vrip_res3.ply`) | 48k |
| M3LANT | Lantern (Khronos glTF sample, CC0), textured | 5.4k |
| M3SUZ | Suzanne (Khronos glTF sample, CC0), textured | 3.9k |
| M3AVOC | Avocado (Khronos glTF sample, CC0), textured | 682 |

## Level (group `level`)

A fly-through of LibreQuake's `lq_e0m1` on a fixed camera path (643 frames
at Quake's run speed; a timedemo: every run draws the same frames). Each
frame does what Quake's renderer did: find the camera's BSP leaf,
decompress its potentially visible set, keep the visible leaves inside the
frustum, and gather their faces' triangles per texture into index lists.
Then: sky, world textures, lightmaps, fences (alpha-tested), flame sprites
(alpha-tested camera-facing quads built each frame at the map's light
entities) and water (alpha-blended).

| ID | Lighting |
|---|---|
| L1LQ2P | two passes: textures, then lightmaps multiplied in with `DST_COLOR, ZERO` (GLQuake on one TMU) |
| L1LQBK | one pass: the lightmaps sampled at the vertices, as vertex colours |

The scene's textures fit a 2 MB TMU: world textures at 16 bits with mip
chains, lightmaps as 8-bit intensity (1.25 MB for e0m1 with nothing scaled
down; `tools/bsp.py` halves the largest textures when a map does not fit).

## GLBENCH (groups `smoke`, `game`, `feature`)

GLBENCH.EXE's tests (docs/glosbench.md): DOS-GL on the dgk kit, each written
for a feature tier (`tier` in the registry and the T line), skipped with
`why=needs_<tier>:...` on a card below it (unless the registry gives it a
`floor`, a lower tier its own fallback runs on), and with
`why=needs_<extension>` where the card's tier allows the test but not the
extension it uses. Records `prog=GLBENCH`, `tag=B`; saved frames `B<ID>.PPM`.

### Smoke tests

| ID | Tier | Draws | Reported |
|---|---|---|---|
| GB0SMK | base | a torus (48 x 24 segments, 2304 triangles, in 6 spans of at most 256 vertices) spinning, 300 frames: GL lighting from one directional light over vertex colours, a 256x256 checker (mipmapped) on unit 0 and, where the card has two units, a 64x64 detail noise (DXT1 where offered) on unit 1 with its own UV set; vertex buffers where offered; depth-tested, back faces culled. Frame 150 is saved | fps, Ktris/s; notes `units`, `vbo`, `dxt1`, `draws` |
| GB0SM9 | dx9 | the same torus through an ARB vertex program (transform, the same light) and an ARB fragment program (both textures times the colour) into a 256x256 render target (a colour texture, a depth renderbuffer), then the target on a square quad in the middle of the screen; 300 frames, frame 150 saved | fps, Ktris/s; notes `vbo`, `dxt1`, `rt` |

The smoke tests prove the pipeline (registry, tiers, renderer, timing,
records) end to end rather than measure a feature; GB0SM9 is there so that
the program loader and the render targets run, and so that the tier skip has
a test to skip. Neither is scored.

### Game tests (scored)

They make the GLOS Bench score: 10 x the weighted sum of their average frame
rates (`scorever` 3; weights Canyon 1, Toy Town 1.6, Harbour 3, Forest 20).
A game test above the card's tier is skipped and counts 0, as in 3DMark2001,
so every card gets a score; any other skip leaves it incomplete
(docs/glosbench.md, "The score").

| ID | Tier | Scene | Reported |
|---|---|---|---|
| GCANY | base | Canyon (GCANY.PAK, `tools/gen/canyongen.c`), 875 frames: a desert canyon at midday behind a red biplane: low over the desert among the cacti (dust from its shadow), over the rim and down into the canyon, under a natural bridge, between hoodoos, under a timber trestle as a little train crosses it, past a ranch on the river, a climb out and a turn along the north rim into a panorama of mesas. One texture unit over baked vertex light (banded strata, cool shadows, the rock's warm bounce), vertex-colour haze (no fog), blended cut-outs (no alpha test), a blob shadow, hawks. One pass at every tier. Frame 505 saved | fps (scored, weight 1); `tris_frame`; notes `passes`, `draws`, `draws_max`, `tris_max` |
| GTOWN | dx6 (runs on base by its fallback) | Toy Town (GTOWN.PAK, `tools/gen/towngen.c`), 875 frames: a toy town at dusk in its farmland; the camera follows a yellow car round the square at street level past the church and the shops, crosses the square (a compass rose, planters, market stalls, a cafe, people) into the sun, swings round to the church, rises into an overview of the town, its fields, river and windmill. Two-unit lightmaps (base texture and baked lightmap, both modulated; the farmland's colours baked into its pages), baked vertex light on the props, trees and people by distance (models near, billboards far), linear haze in the sky's colour, a dusk sky with lit clouds, cars, vans, trucks and a bus with spinning, steering wheels and headlights, additive glows and lamp pools. On one unit the lightmaps are a second pass (`passes=2`). Frame 450 saved | fps (scored, weight 1); `tris_frame`; notes `passes`, `draws`, `draws_max`, `tris_max` |

About 5,100 triangles and 70 draw calls a frame (at most about 7,100 and 105,
rising into the overview), within a Pentium II 400 and G400's budget for
DOS-GL. docs/glosbench.md describes it; its review frames are
`--story-shots 75,240,330,450,560,650,760,874`.

| ID | Tier | Scene | Reported |
|---|---|---|---|
| GHARB | dx7 (none below: skipped, 0 in the score) | Harbour (GHARB.PAK, `tools/gen/harbgen.c`), 950 frames: a working harbour on a bright morning; in from the sea past the lighthouse, after the ferry into the harbour, along the town's quay past the fishing boats, into the sun's glitter, up a crane's lattice, over the container yard, out to the harbour and the town on the hill. The static world in vertex buffers; dot3 bump-mapped stone and containers (the sun's tangent-space way per vertex) with baked lightmaps (a third unit, else a second pass: `passes=2`); GL-lit boats with glossy cube-map paint; water of the sea's colour and a cube-map reflection of the sky mixed per pixel by the ripples' dot3 Fresnel term, the sun's glitter and small glints added, darker where walls and hulls are mirrored, foam along them and in the wakes; S3TC textures (decoded where not offered). Without cube maps (the Quadro2) a hemisphere map for the water and a sphere map for the paint (`refl=sphere`). The paint's reflection only where DOS-GL says the card draws its mix exactly (`GL_DGL_texture_env_exact`; every DX7 card it draws does), else the paint alone (`boats=plain`). Frame 420 saved | fps (scored, weight 1); `tris_frame`; notes `passes`, `refl`, `boats`, `draws`, `draws_max`, `tris_max` |

About 16,600 triangles and 137 draw calls a frame (at most about 22,500 and
194, the wide views): the DX7 tier's transform engines' showcase, the cranes'
lattice most of it. docs/glosbench.md describes it; its review frames are
`--story-shots 100,250,420,500,600,650,800,949`.

GCANY is the base tier's: it runs on every card, the lowest ones (G100, G200,
ViRGE) included, and is drawn the DX5 way (docs/glosbench.md). About 3,250
triangles and 41 draw calls a frame (at most about 4,990 and 60, crossing the
rim), within a Pentium II 266 and G200's budget for DOS-GL; its review frames
are `--story-shots 75,188,330,400,505,610,760,874`.

| GFORS | dx9 | Forest (GFORS.PAK, `tools/gen/forestgen.c`), 1000 frames: a forest valley on an early misty morning, walked west with the low sun behind; by the stream in the mist below a fall, up through the trees to a sunlit meadow clearing (into the sun through the birches), a ruined rubble chapel with a traceried east window, climbing ivy, nettles and gravestones, over a stile, down to a footbridge, a side-lit fall close to (sheets of streaming water, a churning pool, mossy stones in the foam, spray), beams between the trunks across the stream, up over the canopy down the misty valley. The sun's shadow map (a depth framebuffer, compared softly in the fragment programs), light shafts (slices through the mist lit where the shadow map lets the sun through), trees, ferns and grass swards instanced eight a draw by their slots picking program locals, swaying in the vertex program, three levels of detail (the far trees cards grown in by the vertex program), normal-mapped bark, faceted rock and rubble stone, leaves lit from behind, a clear stream reflecting its banks over a pebbly bed, the falls' streaming sheets, foam and spray, milky mist banks lit gold, height mist, god rays (a 256 x 256 target blurred towards the sun), alpha to coverage with samples. Each fragment family's cheaper variant past a card's native limits or with `GFORS_LITE=1`. Frame 875 saved | fps (scored, weight 1); `tris_frame`; notes `draws`, `draws_max`, `tris_max`, `lite` (the families on their cheaper variant: 1 ground, 2 solid, 4 leaf, 8 water), `samples` |

About 45,900 triangles and 136 draw calls a frame (at most about 65,800 and
196) counting its shadow map and god rays.
docs/glosbench.md describes it; its review frames are `--story-shots
50,175,250,375,500,750,875,999`.

### Feature tests

Timed micro-tests of what each card does at DOS-GL's level, reported and not
scored: the GPU rating's measures. Each runs for `--secs` (the group's 3 s)
and at least 20 frames; every frame is a pure function of its number, and
frame 0 is saved (`--shots`). GF1 to GF4 rebuild DOSBench's S1 to S4 (above)
with their meaning kept: the same layouts in pixels through the full
perspective transform, the same counts and the same submission (client arrays
unless the test is about another path), so their numbers compare with BENCHGL's.
GF5 is a test an extension.

| ID | Tier, extension | Measures | Reported |
|---|---|---|---|
| GF1FLT | base | fill (S1FLAT): 8 layers covering the screen (and 2 pixels past each edge), flat colour, a colour a layer; no depth, blend or cull | Mpix/s (8 screens a frame) |
| GF1GOU | base | fill (S1GOUR): the same, Gouraud | Mpix/s |
| GF1PNT | base | fill (S1TEXP): the same, white modulated by a 256x256 checker at a texel a pixel, point sampled | Mpix/s |
| GF1FIL | base | fill (S1TEXB): the same, bilinear (no mipmaps: none would be chosen) | Mpix/s |
| GF1BLD | base | fill (S1BLND): the same, the layers after the first alpha blended at half | Mpix/s |
| GF1FOG | base | fill (S1FOG): the same under linear fog at 50% (every pixel 10 units away, fog 0 to 20) | Mpix/s |
| GF1MTX | dx6 | multitexture fill: GF1FIL with a 256x256 noise modulated over the checker on unit 1, its own shift | Mpix/s |
| GF1ZON | base | Z-only fill, back to front: 8 quads covering the screen at depths of their own, each nearer than the last, colour writes off (glColorMask all false), depth tested GL_LESS and written; colour and depth cleared each frame (not counted). Every pixel passes and writes its depth: the shadow pass's rate (NV3x and NV4x double theirs with colour writes off) | Mpix/s; notes `order=b2f`, `depth_bits` |
| GF1ZFB | base | the same layers front to back: the first passes, the other seven fail the depth test (what early and hierarchical Z reject) | Mpix/s; `order=f2b` |
| GF1BWD | base | bandwidth: GF1FIL's 8 layers all alpha blended at half over a clear, depth tested (GL_LEQUAL against the cleared depth, not written): each pixel reads colour and depth and writes colour. At the screen's own colour and depth (a test can't change them, as GF5MSA): run it at the default 16-bit colour and again with `-colour 32` | Mpix/s; `mbyte_s`: Mpix/s times `bytes_px` (2 x colour + depth, 2 bytes at 16 bits and 4 at 24 or 32; textures not counted), an estimate; notes `colour_bits`, `depth_bits`, `bytes_px` (`samples` when the screen has some) |
| GF2L4, GF2L16, GF2L64 | base | triangles (S2L*): about 16384 Gouraud right isosceles triangles a frame of 4, 16 and 64 pixels (a grid of cells, copies of it shifted), independent vertices, client arrays, a draw a copy | Ktris/s; notes `copies`, `grid`, `submit` |
| GF2M4, GF2M16, GF2M64 | base | the same as a shared-vertex mesh (S2M*) | Ktris/s |
| GF2T16 | base | the 16-pixel mesh textured, a 64x64 checker, bilinear (S2T16) | Ktris/s |
| GF2I16 | base | the 16-pixel mesh in immediate mode, glBegin/glEnd (S2SI16) | Ktris/s |
| GF2V16 | base, `GL_ARB_vertex_buffer_object` | the 16-pixel mesh from vertex buffer objects | Ktris/s |
| GF2H16 | dx7, `GL_DGL_hw_tnl` | GF2V16 on a card that transforms in hardware: the same draws, the card's transform (DOS-GL's own choice, `DGL_TNL`); skipped elsewhere | Ktris/s; note `tnl` |
| GF2HLT | dx7, `GL_DGL_hw_tnl` | the same lit by one GL light (directional; the vertex colours as ambient and diffuse material; normals waving across the grid): the transform engine's lighting | Ktris/s; notes `tnl`, `lit` |
| GF2HL1 | base | high polygon count (3DMark2001's, one light): four tori with bumps, 10,000 triangles each (40,000 a frame, about half of them back faces, culled), in vertex buffers, each spinning; smooth normals from the surface's derivatives; GL lighting from one directional light over the vertex colours (glColorMaterial's ambient and diffuse, no specular), depth-tested. The card's lighting engine where it has `GL_DGL_hw_tnl`, DOS-GL's CPU lighting elsewhere | Ktris/s; notes `lights`, `tnl` (1: the card lit them; 0: the CPU), `submit`, `draws` |
| GF2HL8 | base | the same lit by eight lights: two directional, three point (attenuated) and three spot | Ktris/s; the same notes |
| GF3UPL | base | texture upload (S3UPL): a 256x256 texture replaced whole 4 times a frame (glTexSubImage2D of level 0), each time drawn on a 64x64 quad | Mtexels/s uploaded |
| GF3SUB | base | sub-images (S3SUB, GLQuake's lightmaps): a 128x128 page's 16 32x32 blocks replaced, then the page drawn on 16 quads | Mtexels/s uploaded |
| GF3SBI | base | the same, each block replaced just before its quad (S3SUBI, Quake 2's dynamic lightmap) | Mtexels/s uploaded |
| GF3W8, GF3W24 | base | working sets (S3WS8, S3WS24): 8 or 24 mipmapped 256x256 textures, one 64x64 quad each | Mtexels/s: the set's texels drawn (a card that holds 24 keeps GF3W8's rate a texture); `tex_kb_frame` what was sent |
| GF4D1, GF4D16 | base | state (S4D*): 8192 textured 16-pixel triangles, a draw call a 1 or 16 triangles, client arrays | Ktris/s; notes `changes`, `draws`, `k` |
| GF4T1, GF4T16 | base | the same, a texture change before each draw (S4T*) | Ktris/s; `us_change`: microseconds a change against GF4D1/GF4D16 |
| GF4B1, GF4B16 | base | the same, a blend change before each draw (S4B*) | Ktris/s; `us_change` |
| GF5RGB | base | GF5S3T's uncompressed twin: 8 layers of a 512x512 mipmapped checker at a texel a pixel, bilinear, RGBA8 | Mpix/s; notes `tex`, `dxt1=0` |
| GF5S3T | base, `GL_EXT_texture_compression_s3tc` | the same texture in DXT1 (compressed by GLBENCH): S3TC's fill against GF5RGB's | Mpix/s; `dxt1=1` |
| GF5BIL | base | filtering: a floor receding from under the camera to 2 degrees below the horizon (conformance t37's), 4 layers covering the screen, a mipmapped 256x256 checker, bilinear (GL_LINEAR_MIPMAP_NEAREST); the preset's anisotropy not applied | Mpix/s; notes `filter`, `af` |
| GF5TRI | base | the same floor, trilinear (GL_LINEAR_MIPMAP_LINEAR) | Mpix/s |
| GF5ANI | base, `GL_EXT_texture_filter_anisotropic` | the same floor, trilinear at 16x anisotropy (the card's most, if less: `af`) | Mpix/s |
| GF5DOT | dx7, `GL_ARB_texture_env_dot3` | dot3 bump fill: GF1MTX's layers, unit 0 a 256x256 normal map DOT3_RGB with the primary colour (each layer's light direction), unit 1 the checker modulated (conformance t38's set-up) | Mpix/s |
| GF5CUB | dx7, `GL_ARB_texture_cube_map` | cube-map reflection fill: 8 layers covering the screen, each a wall of 16x12 cells with normals bulging like a lens, GL_REFLECTION_MAP_ARB into a cube map of six 128x128 faces (linear, no mipmaps; conformance t42's) | Mpix/s |
| GF5VP | dx9, `GL_ARB_vertex_program` | vertex program transform rate: GF2HLT's mesh in vertex buffers, transformed and lit (the same light) by an ARB vertex program of 15 instructions | Ktris/s |
| GF5FP | dx9, `GL_ARB_fragment_program` | fragment program fill: GF1MTX's layers through a program of four instructions (two TEX, MUL, MAD) | Mpix/s |
| GF5FPS, GF5FPM, GF5FPL | dx9, `GL_ARB_fragment_program` | fragment program fill by length: GF5FP's layers and two texture fetches, then 4, 16 or 48 ALU instructions (blocks of MAD, MUL, DP3, MAD, each on the last), within the R300 family's native limits (64 ALU, 32 TEX, 4 indirections) | Mpix/s; notes `alu`, `tex` (GL's counts), `nalu` (the card's own ALU count, -1 where it can't be asked), `native` (GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB at load: 0 where the card says no, drawn anyway) |
| GF5RTT | dx9, `GL_EXT_framebuffer_object` | render to texture: 4 passes a frame into two 256x256 targets in turn (cleared, then the last one's texture drawn turned over it), then the last target over the screen | Mpix/s (the targets' and the screen's); notes `passes`, `rt` |
| GF5SHD | dx9, `GL_ARB_depth_texture`, `GL_ARB_shadow` | a shadow-map pass as conformance t54 makes one: a 512x512 depth-only framebuffer drawn from the sun (orthographic, polygon offset), the scene from the camera, then the compare pass (eye-linear coordinates through the texture matrix, GL_EQUAL, multiplied onto the frame); a 40x40 ground and three spinning tori | Mpix/s (the map once, the screen twice); note `map` |
| GF5MSA | base | MSAA's cost: 4 layers covering the screen, each a 32x24 grid of triangles with its inner corners jittered, Gouraud and textured, depth-tested and written, at the samples the screen has; skipped if samples were asked for and none given. Run it with `-samples 0` and `-samples 4` (`-colour 32` where the card needs it): the cost is one rate over the other | Mpix/s; note `samples` |
| GF5SPR | base, `GL_ARB_point_sprite` (or `GL_NV_point_sprite`) | point sprites: 1024 of 32 pixels and 4096 of 8 a frame from a vertex buffer, each a soft round particle (a 32x32 mipmapped texture over the point by GL_COORD_REPLACE, as conformance t58 uses it, modulated by the point's colour), alpha blended over a clear, no depth; the cloud turning about the middle of the screen and always inside it. Skipped with `why=needs_GL_ARB_point_sprite` where neither is listed | Kpoints/s (`kpoint_s`); Mpix/s (the sprites' squares); notes `points`, `px32`, `px8` |
| GF5OCC | base, `GL_ARB_occlusion_query` | occlusion queries: a wall sliding across, then 256 16x16 quads behind its plane, each in a query of its own, from a pool of 64 query objects (DOS-GL holds 64 at most): 4 rounds a frame, each round's results read before the pool is used again | Kqueries/s (`kquery_s`); notes `pool`, `visible`, `samples` (the saved frame's) |

Notes:
- Fill tests at a texel a pixel sample texel centres, so on OSMesa GF1PNT's
  frame is GF1FIL's; the filtering costs still differ.
- GF2I16's frame may differ from GF2M16's by a level of rounding in a few
  pixels: GL converts immediate-mode colours its own way.
- On cards with `GL_DGL_hw_tnl` DOS-GL transforms every draw it can on the
  card, GF2V16 too; GF2H16 and GF2HLT name the card's transform in their
  records and add its lighting. `DGL_TNL=0` keeps the CPU's transform (and
  strikes the extension, so they skip): GF2V16 and GF5VP then show the CPU.
- The host test draws GF2H16 and GF2HLT on OSMesa with `GLBENCH_FAKE_TNL=1`
  (their notes say `tnl=0`).
- GF2HL1 and GF2HL8 run on every card: on a card with `GL_DGL_hw_tnl` they
  measure its lighting engine, elsewhere DOS-GL's CPU lighting, and `tnl`
  says which: 1 where the extension is listed and neither `DGL_TNL` nor
  `DGL_TNL_LIGHT` is 0, read from GL_EXTENSIONS itself (a forced tier strikes
  it from GLBENCH's features but not from DOS-GL). GF2HLT stays the dx7
  grid lit on the card.
- GF1ZON's and GF1ZFB's saved frame is the clear's colour alone: their layers
  have colours of their own, so a card that ignored the colour mask would
  show them.

## Games (group `game`)

Timedemos of the Quake ports and Half-Life built on DOS-GL (DOS-GL's
`tools/quake`: the forks `qdos-dosgl` and `q2dos-dosgl`; `tools/halflife`:
Xash3D FWGS and hlsdk-portable), run by `tools/run.py games` from the
owner's game data (local fixtures, never committed). The games write their
own H and T lines (`-dosbench` in Quake, `td_dbtest` in Quake 2 and
Half-Life) and save frame 200 as `L<ID>.PPM`; game time advances a fixed
step per frame (`-fixedtime`, `fixedtime 14`, `host_framerate 0.02`, with
Half-Life's random numbers seeded by `td_seed`), so every run and every card
draws the same frames. Vsync is off, as everywhere in DOSBench (`DGL_VSYNC=0`:
GLQuake and Quake 2 have no switch for it).

Each timedemo saves frame 200 for the image checks (`L<ID>.PPM` and the `crc`).
That capture (the frame read back from the card, its CRC, the file) takes
about a second on a G400, and since 2026-10-28 it is left out of the frame
times and `secs`: results before that count it in the frame after it, so their
`max_ms` is the capture and their fps are low by that second (3% for
GLQuake's demo1, 10% for a demo as short as `q2bench1`). Until 2026-10-28,
Q2D1 played `q2bench1`, a scripted walk through base1 recorded by DOS-GL's
`tools/quake/q2record.sh`: those results don't compare with id's `demo1`.

The catalogue is `tools/games.json`.

| ID | Timedemo | Checked against |
|---|---|---|
| Q1D1 | GLQuake `demo1` (retail), two-pass lightmaps | the first card |
| Q1D1M | the same with multitexture lightmaps (`-mtex`) | Q1D1; skipped until DOS-GL has `GL_ARB_multitexture` |
| Q1D1P | the same with 8-bit paletted textures (`-8bit`) | Q1D1 |
| Q1LQ1 | GLQuake `demo1` on LibreQuake (free data) | the first card |
| Q2D1 | Quake 2 `demo1`: id's own demo in the retail `pak0.pak` (Installation), recorded with the first release (protocol 26); q2dos plays it through id's own allowance for release demos | the first card |
| Q2D1M | the same with multitexture lightmaps | Q2D1; skipped until DOS-GL has `GL_ARB_multitexture` |
| Q2D1P | the same with 8-bit paletted textures | Q2D1, looser: Quake 2 re-quantises its textures to the palette |
| Q2D2 | Quake 2 `demo2`: id's own (Pumping Station 1) | the first card |
| HLD1 | Half-Life (WON) `hlbench1`: the c0a0 tram ride, world geometry (recorded by DOS-Ports' `tools/halflife/run.sh record`); 128 MB PC, no sound | the first card |
| HLD2 | Half-Life (WON) `hlbench2`: c1a2, the map with the most monsters, MP5 fire | the first card |
| HLD1V | HLD1 on Xash3D's VBO path (`gl_vbo 1`): world lightmaps in the second texture unit, one pass (G400/G450: DOS-GL's buffer objects and combine) | HLD1 |
| HLD2V | HLD2 on the VBO path | HLD2 |
| FW1 | Fifth Wheel (`FIFTHWHEEL`: its game and the dgk kit on DOS-GL): 3,000 frames of the autopilot touring its generated 4 x 4 km world, one tick per frame, vsync off; no retail data, the files go on C: | the first card |
| FW1L, FW1H | FW1 at Fifth Wheel's LOW detail preset, and at HIGH with the camera pulled right back (`-detail`, `-zoom 2`); `BUDGET.CFG` (the presets' numbers) goes beside the game | none: they bracket FW1 for the presets' tuning |
| FW3 | Fifth Wheel's mission, highlights: one deterministic job by the job autopilot (`-job 6:0:0 -autojob -highlights`), depot 6 to depot 0 bay 0, the same at every preset; three records: `FW3-couple` (reversing under the trailer in depot 6's yard, 875 frames), `FW3-town` (1.65 km through the middle of town 4 with the traffic, 1,539) and `FW3-dock` (the reverse into the bay, 1,442); the drive between them fast-forwarded, not timed. The game writes nothing on serial without `-test`: DOSBench reads `RESULTS.TXT` | the first card |
| FW3L, FW3H | FW3 at the LOW and HIGH detail presets (`-detail`); records `FW3L-*`, `FW3H-*` | none: they bracket FW3 |
| FWP | Fifth Wheel's performance probe: one record per case, `FWP-<tris>-arr`/`-list`/`-imm` (1,000-8,000 triangles through vertex arrays, display lists, immediate mode), `-arr-tex` (textured), `FWP-2000-d<draws>` (50-400 draw calls), and an `FWP` summary; the game writes them itself (`dgk/bench.h`) | none: the records feed Fifth Wheel's budget model (its `docs/perf.md`) |
| PBD1 | PrBoom-plus (DOS-Ports' doom: the fork on SDL3 and DOS-GL) Doom II `demo1` (MAP11) on the OpenGL renderer: compatibility mode, the sky as a screen quad; the owner's IWADs, 640x480, no sound; the game writes its own H/T lines (`-dosbench`) | the first card |
| PBD1S | the same demo on the software renderer (8-bit VESA mode: the CPU's work, GL idle) | the first card |
| PBD2 | PrBoom-plus The Ultimate Doom `demo4` (E4M2) on the OpenGL renderer | the first card |
| PBD2S | the same demo on the software renderer | the first card |

