# GLBENCH: DOS-GL's feature tiers

`GLBENCH.EXE` is the frame of GLOS Bench, the 3DMark-like benchmark for DOS-GL
(RetroGPU's OpenGL 1.x with extensions on retro cards): one program on the
dgk kit (`~/dgk`) that runs a list of tests in sequence, each written for the
**feature tier** a card reaches, from single-texture cards to DX9-class ones.
G1 built the runner, the tier detection, the first pieces of the tiered
renderer and the smoke tests that prove the pipeline end to end; G2 added the
feature tests (below and docs/tests.md): DOSBench's S1 to S4 rebuilt, and a
test for each DOS-GL extension a card may have, timed and reported for the
GPU rating. G3 added the first scored game test, the DX6 tier's: GTOWN, "Toy
Town" (below). The DX7 and DX9 game tests and the GLOS front end come later.

GCANY, "Canyon", is the base tier's game test (DX5: one texture unit), so the
lowest cards (the G100 and G200, the ViRGE, later the Permedia 2, SiS 6326 and
Rage Pro) have a scene of their own: it runs on every card and is scored
(below).

It shares DOSBench's core (`src/core/`): the timer (`timer.c`), the frame-time
statistics (`stats.c`), the records (`results.c`), the score (`score.c`) and
the registry (`tests.json` through `tools/registry.py`), so its records are
DOSBench's and `tools/report.py` reads them as it reads BENCHGL's
(docs/methodology.md). `BENCHG.EXE` and `BENCHGL.EXE` are unchanged.

## Running

    GLBENCH [--tests ID,...|all] [--preset default|high] [--modes WxH,...] [--secs S] [--frames N]
            [--out DIR] [--session ID] [--tier base|dx6|dx7|dx9] [--shots] [--story-shots F,...] [--vsync] [--list]
            [-mode WxH] [-colour 16|32] [-samples 2|4] [-stencil 8] [-novsync] [-fixed] [-test] [-noexit]
            [-shot F:NAME]

| Option | Meaning |
|---|---|
| `--tests` | as BENCHGL's: IDs, prefixes of up to 3 characters (`GB0`, `GF2`), groups (`smoke`, `feature`) or `all` (default) |
| `--preset` | `default`: 640x480, 16-bit colour, no multisampling, no anisotropy; `high`: 1024x768, 32-bit colour, 4 samples a pixel, 16x anisotropic filtering where the card offers it |
| `--modes`, `-mode` | the screen sizes, run one after the other (the screen is reopened for each); default the preset's |
| `-colour`, `-samples`, `-stencil` | dgk's, overriding the preset; the H line says what the screen got |
| `--secs` | seconds per timed test (default the registry's: 3 for feature tests) |
| `--frames N` | exactly N timed frames for timed tests, at most N for fixed-count ones (quick runs, the host test); the H line says `quick=1` |
| `--out` | where `RESULTS.TXT` and the saved frames go: default `C:\OUT` (`HX_OUT` if set), `out` off DOS |
| `--shots` | save each test's fixed frame as `<out>\B<ID>.PPM` (first mode only: 8.3 names) |
| `--story-shots F,...` | after each test's fixed frame, draw and save these frames of its story too (up to 16), as `<out>\<the ID's first 3><F, 5 digits>.PPM` (`GTO00450.PPM`), first mode only, never in the timing: the game tests' review frames |
| `--tier`, `GLBENCH_TIER` | hold the card to a lower tier (below) |
| `--session` | the H line's `session` (a profiling session's id) |
| `--vsync` | swaps wait for the retrace (default off, as everywhere in DOSBench) |
| `-fixed`, `-shot F:NAME` | passed to dgk: one tick a frame; save dgk's frame F (`C:\OUT\NAME.PPM`, `out/NAME.ppm` off DOS) |
| `-test`, `-noexit` | report to Loop A over COM1 (`HX-START`, an `HX-TEST` line a test, `HX-DONE`); on the desktop the same lines on stdout |
| `--list` | GLBENCH's tests with their groups and tiers |

Sound is off (`-nosound`) and Esc ends the run after the current test.

### Timing

As BENCHGL (docs/methodology.md), one frame a dgk draw call: per test, setup
(content made and uploaded), 3 warm-up frames, `glFinish`, then the timed
frames, each timed from one swap's return to the next with `timer.c` (the
TSC calibrated against the BIOS tick on DOS), and the submit time (the test's
own drawing) apart; then `glFinish` and the whole time taken. A test either
draws a fixed number of frames (the smoke tests: 300) or runs until its time
(`--secs`) and 20 frames have passed, at most 2000. Frame *n* is a pure
function of *n*. After the timing the test's fixed frame is drawn and read
back: its CRC goes in the T line (`crc=`), and `--shots` saves it. dgk's own
frame loop (events, a tick) runs between frames and is inside the frame time.

### Records

`RESULTS.TXT`, appended, one line a record, as BENCHGL's with `prog=GLBENCH`
and `tag=B`, plus:

- **H** (a mode): `preset`, `colour`, `depth`, `samples` (what the screen
  got), `aniso` (in force), `tier` (in force), `tier_card` (the card's, before
  any forcing), `rated` (the tier came from `GL_DGL_rating`), `caps` (the
  features in force: `mtN` texture units, `vbo`, `dot3`, `cube`, `tnl`, `vp`,
  `fp`, `fbo`, `dtex`, `s3tc`, `npot`, `ms`, `afN`); `submit` is `vbo` or
  `arrays`; `card` is DOS-GL's `chip revN NMB`, as BENCHGL's, or GL_RENDERER
  off DOS.
- **T** (a test): `tier` (what the test needs), then its notes. A test above
  the card's tier is `status=skip` with `why=needs_<tier>:` and the
  extensions the card lacks, and `forced=<tier>` when the tier was forced:
  `why=needs_dx9:GL_ARB_vertex_program,GL_ARB_fragment_program,GL_EXT_framebuffer_object,GL_ARB_depth_texture forced=dx6`.
  A test the tier allows but whose extension the card lacks skips with
  `why=needs_<extension>` (`why=needs_GL_EXT_texture_filter_anisotropic`;
  `forced=` too when a tier was forced). The rates are the per-frame work
  over the measured time: `ktris_s`, `mpix_s`, `mtexel_s`, and a test's own
  (GF5OCC's `kquery_s`); the registry's `metric` names the one a test is
  judged by. A state-change test (one with a `derive` baseline in the
  registry) whose baseline ran earlier in the same mode gets `us_change`:
  its average frame time less the baseline's, over its `changes`, in
  microseconds (what `tools/report.py` derives from any two records).
- **S** only when a scored test ran: the game tests (GTOWN, weight 1 for now:
  the weights are G7's, once the first cards are measured). It is DOSBench's
  S line (`score.c`) over GLBENCH's own scored tests; `tools/report.py`
  recomputes each program's from its own (`registry.score(..., prog)`).

The same lines go to COM1 as `HX-STAT bench ...` under `-test` (stdout off DOS).

## Tiers

`src/glbench/caps.c`, from `GL_EXTENSIONS` once the screen is open; the
highest that holds:

| Tier | Rule |
|---|---|
| `dx9` | `GL_ARB_vertex_program`, `GL_ARB_fragment_program`, `GL_EXT_framebuffer_object` and `GL_ARB_depth_texture` |
| `dx7` | `dx6`, `GL_ARB_texture_env_dot3`, and `GL_ARB_texture_cube_map` or `GL_DGL_hw_tnl` |
| `dx6` | `GL_ARB_multitexture` with 2 or more units (`GL_MAX_TEXTURE_UNITS_ARB`) |
| `base` | anything else |
| `sw` | GL_RENDERER `DOS-GL on Software`: its own tier, whatever it lists |

- The DX7 rule takes hardware transform (`GL_DGL_hw_tnl`) in place of cube
  maps because DOS-GL's Quadro2 has no cube maps. `GL_ARB_vertex_buffer_object`
  decides nothing: DOS-GL lists it on every card (buffers in system memory).
- The software renderer lists nearly everything but is no card: `sw` runs
  every test, and its H line says `tier=sw`.
- A test names the tier it is written for in the registry (`tier`); on a card
  below it the test is skipped (above), unless the registry gives it a
  `floor`: the least tier it runs on, by a fallback of its own (GTOWN, a DX6
  test, draws its lightmaps as a second pass on one unit; its T line still
  says `tier=dx6`, its note `passes=2`). The tests also check the features
  they use, and take lower paths where a feature is optional (the smoke
  test's second texture unit, vertex buffers).
- **Forcing**: `GLBENCH_TIER=dx6` (or `--tier dx6`) holds a card to a lower
  tier: every feature above it is struck off (`dx6`: programs, framebuffer
  objects, depth textures and shadow compares, dot3, cube maps, hardware
  transform; `base`: the second texture unit and the combiners too), so the
  tests take the paths a card of that tier would and skip the rest. A tier
  above the card's is ignored. Extensions no tier rests on (S3TC,
  anisotropy, multisampling, occlusion queries) are left as the card has
  them.
- **GLBENCH_FAKE_TNL=1** (the host test's): the tests that need
  `GL_DGL_hw_tnl` (GF2H16, GF2HLT) run without it. Their draws are plain GL
  either way, so OSMesa draws them for the reference frames; their notes say
  `tnl=0`. Never on a card: the records would name a transform it lacks.
- **GL_DGL_rating** (planned in DOS-GL): where the extension is listed and
  DOS-GL's `<GL/glext.h>` defines `GL_DGL_FEATURE_LEVEL`, `glGetIntegerv` of
  it gives the tier instead (the level in tenths: 91 and up dx9, 70 and up dx7,
  60 and up dx6, else base) and the H line says `rated=1`; the extensions still decide which
  features a test may use. Until then the code compiles to the extension rules.

Each card's own GL_EXTENSIONS decide; the H line's `tier` and `caps` record
what a run found (Mesa's llvmpipe on the host: `dx9`; `caps` adds `shad` for
`GL_ARB_shadow` and `occ` for `GL_ARB_occlusion_query`).

## The renderer (`src/glbench/r.c`)

The first pieces of the tiered renderer, which the tests draw through:

- **State cache**: texture binds and environment per unit (4 followed),
  blend (off, alpha, add, multiply), depth test and writes, culling, the
  client arrays; only changes reach GL. `r_clear` turns depth writes on
  before clearing depth (a clear honours `glDepthMask`). `r_unit` selects a
  unit for state a test sets itself (the combiners). Before each test
  `r_reset` puts back what tests set by hand: fog, lighting and the light
  model's ambient, texture-coordinate generation, cube maps, texture
  matrices, programs, polygon offset, the alpha test, a white current
  colour; and clears any GL error left.
- **Meshes** (`rmesh.c`): position, normal, RGBA colour and two UV sets a
  vertex (44 bytes), 16-bit indices; in vertex buffers where
  `GL_ARB_vertex_buffer_object` is listed, else client arrays; drawn with
  `glDrawRangeElementsEXT` where listed.
- **DOS-GL's 256-slot vertex cache**: the Matrox fast path keeps transformed
  vertices in 256 slots keyed by `index & 255` (RetroGPU's conformance t63).
  `rm_windows` rewrites a mesh into spans whose indices lie within 256
  consecutive vertices, copying the vertices on a span's edge, so no two of a
  draw's vertices share a slot and each is transformed once a draw; a span is
  a draw call. On cards with `GL_DGL_hw_tnl` (no fast path of that kind) the
  whole mesh is one draw. The torus (1225 vertices) becomes 6 spans. Grids
  whose rows are under 128 vertices (the feature tests') keep the slot rule as
  one span, and are drawn so. A mesh draws whole (`r_mesh_draw`; without its
  colour array, `r_mesh_draw_col`), a range of its indices as one draw call
  (`r_mesh_draw_part`: a quad, a chunk of triangles), or in immediate mode
  (`r_mesh_immediate`, unit 0's coordinates only). `r_mesh_draw_map` puts
  either UV set on either unit (a lightmap pass on one unit takes uv1 on unit
  0). A mesh filled each frame (GTOWN's vehicles, trees, people and glows) is
  drawn from client arrays with spans of its own, each within 256 vertices.
- **Textures**: RGBA8 uploads with every mipmap level box-filtered on the CPU
  (`texutil.c`'s), bilinear (`GL_LINEAR_MIPMAP_NEAREST`) or point sampled;
  DXT1 (`GL_COMPRESSED_RGB_S3TC_DXT1_EXT`, compressed here by `rimg.c`) where
  asked and `GL_EXT_texture_compression_s3tc` is listed; anisotropic
  filtering on mipmapped textures at the preset's level, clamped to the
  card's; trilinear where asked (`R_TEX_TRILINEAR`); cut-outs keep one bit of
  alpha at every mipmap level (`R_TEX_CUTOUT`: DOS-GL keeps them 1555 on the
  Matrox, not 4444). `r_tex_sub` replaces a rectangle of level 0
  (glTexSubImage2D), counted with the uploads.
- **Programs**: ARB vertex and fragment programs from text; a failure names
  the position and `GL_PROGRAM_ERROR_STRING_ARB`'s message (a `GB-PROG` line).
- **Render targets**: a colour texture (RGBA8) and a depth renderbuffer (24
  bits, else 16), after Fifth Wheel's `rt.c`; or a depth texture as the only
  attachment, no colour drawn or read (`r_rt_make_depth`: shadow maps, as
  conformance t54's). Incomplete ones are refused and logged (`GB-RT`).
- **Queries**: `GL_ARB_occlusion_query`'s functions where it is listed.
- **Camera**: perspective, look-at (`vmath.c`) and DOSBench's pixel view (the
  synthetic tests' pixel layout through the full perspective transform).

Extension functions are reached by name (`dgk_gl_proc`) only where the
extension is listed, so GLBENCH links against any DOS-GL and runs on Mesa.

## Building

GLBENCH needs RetroGPU's DOS-GL builds (`gl/build/lib/libGL.a`,
`gl/build/sdl/dos/lib/libSDL3.a`, as they are: nothing is built in RetroGPU's
tree) and dgk's checkout (`DGK`, default `~/dgk`, in `config.mk`).

    make glbench          build/dos/GLBENCH.EXE (DJGPP, dgk on SDL3, DOS-GL's libGL.a) and build/data/GTOWN.PAK
    make glbench-host     build/host/glbench: dgk's headless platform on OSMesa, in RetroGPU's dev container
    make glbench-test     the host test (also the last step of make tests-host)
    make glbench-loopa CARD=g400   one Loop A run, every test: out/loopa-glbench-g400/

GTOWN's content is `build/data/GTOWN.PAK`, made by `build/tools/towngen`
(`tools/gen/`, host C, about 30 s: the baking) and put beside GLBENCH.EXE
(`C:\TEST` in Loop A: the target passes `--file`); off DOS GLBENCH finds it in
`DGK_DATA_DIR` (the host test sets `build/data`). Without it GTOWN fails with
`why=no_GTOWN.PAK`.

GCANY's is `build/data/GCANY.PAK` (3.6 MB), made the same way by
`build/tools/canyongen` (`tools/gen/canyongen.c` and its `cg*.c`, about 15 s)
and put beside it too (the Loop A target passes both); without it GCANY fails
with `why=no_GCANY.PAK`. `canyongen OUT.PAK MAP.PPM` also draws a map of the
land, the river, the flight and the plants, and its log the flight's clearance
over the land a second at a time.

The host test (`tools/glbench_test.py`, in the dev container) runs every
GLBENCH test headless with `-fixed` and 6 frames (`GLBENCH_FAKE_TNL=1`):
twice (well-formed H and T records, every test ok with its registry metric,
the same frame CRCs, saved frames and occlusion counts both times,
`us_change` on the state-change tests), held to DX6 and to the base tier
(every test above the tier skipped with `why=needs_<tier>:...` and
`forced=`, the rest drawn exactly as before, the smoke test on one unit at
the base tier), in two modes in one run, without the fake transform (GF2H16
and GF2HLT skipped with `why=needs_GL_DGL_hw_tnl`) and with `-samples 4`
(OSMesa has none: GF5MSA skipped). GTOWN's record is checked in the first run
(group `game`, `tier=dx6`, one pass, its draws and triangles a frame within the
budget, a frame neither dark nor blank, the S line its score) and its base-tier
fallback both ways (`--tier base`, and `GLBENCH_TIER=base` drawing the same
frame). GCANY's record is checked in the first run the same way (group
`game`, `tier=base`, one pass, a frame neither dark nor blank, the S line), its
whole story in a run of its own (875 frames: its triangles and draws a frame
within the budget below) and its frame at every tier (DX6 and the base tier in
the runs held there, DX7 by `--tier`, DX9 by `GLBENCH_TIER`) the same as the
first run's. Its frames in `out/glbench-test/a/` are the tests' OSMesa references. `tests/unit/test_glb.c` checks the
256-vertex spans, the DXT1 encoder and the procedural images (the normal map
among them).

`make glbench-loopa CARD=g400` runs every test in 86Box with 5 frames each
(`GLBENCH_ARGS`): which run and which skip, not speed (86Box's is no card's).
GTOWN's whole story with its review frames takes about 6 minutes there and
reports only at its end, past run.py's idle limit:
`GLBENCH_ARGS="--tests GTOWN --frames 875 -fixed -test --story-shots
75,240,330,450,560,650,760,874" LOOPA_FLAGS="--idle 1800 --timeout 3600"`.
GCANY's likewise: `GLBENCH_LOOPA=gcany-g200 GLBENCH_ARGS="--tests GCANY
--frames 875 -fixed -test --story-shots 75,170,330,400,505,610,760,874"`, with
the same `LOOPA_FLAGS`.
`GLBENCH_LOOPA` names the run and `LOOPA_FLAGS` passes run.py's own, after
the target's (`--idle`, `--timeout` override them): DOS-GL's software
renderer is `GLBENCH_LOOPA=glbench-soft LOOPA_FLAGS='--pre "SET
DGL_DEVICE=mem"'` with `GLBENCH_ARGS="--tests all --modes 320x240 --frames 3
-fixed -test"` (tier `sw`: every test but the hardware-transform ones; at
640x480 a two-unit fill frame takes about 9 s in 86Box, near run.py's idle
limit), 86Box's interpreter `--dynarec 0`.

## The feature tests

docs/tests.md lists them (GF1 fill, GF2 triangles, GF3 textures, GF4 state
changes: DOSBench's S1 to S4 rebuilt, their meaning kept; GF5 a test an
extension). They measure what a card does at DOS-GL's level, a rate each
(`metric`): fill in Mpix/s, triangles in Ktris/s, uploads in Mtexels/s,
queries in Kqueries/s, a state change in microseconds (`us_change`). Each
pair or family is built to be compared: GF5S3T against GF5RGB (the same
texture, DXT1 or RGBA8), GF5BIL, GF5TRI and GF5ANI (one floor, three
filters), GF5FP against GF1MTX (the same two textures by a program or the
combiners), GF5DOT against GF1MTX (dot3 on unit 0), GF2HLT and GF5VP (one
light by the fixed function or a program), GF3W24 against GF3W8.

**MSAA**: a test can't change its own screen, so GF5MSA measures at the
samples the screen has and says so (`samples=`). Run it once per setting:

    GLBENCH --tests GF5MSA -colour 32              (no samples)
    GLBENCH --tests GF5MSA -colour 32 -samples 4

32-bit colour because the X1650 Pro draws samples only there (the 7600 GT at
16 too). A run that asks for samples and gets none skips it
(`why=needs_samples:asked_4_got_0`); the cost is the first rate over the
second.

**The card's transform**: on cards with `GL_DGL_hw_tnl` DOS-GL transforms
on the card whatever it can (`DGL_TNL=0` keeps the CPU's and strikes the
extension). GF2H16 and GF2HLT run only there, so their records name the
card's transform and lighting; GF2V16 and GF5VP run either way, so the same
card with `DGL_TNL=0` gives the CPU's figures beside them.

## The game tests

Scored, a story of fixed frames each (25 a second, frame *n* a pure function
of *n*, every frame drawn), one per tier, the GLOS Bench score's measure
(docs/tests.md). Their content is ours (CC0), made on the host by C tools in
`tools/gen/` into a DGKP pack (dgk's `pak.h`) that the test loads whole and
frees once its meshes and textures are with GL.

### GTOWN, Toy Town (DX6)

A toy town at dusk in its farmland, after Fifth Wheel's look ("Transport
Tycoon x Ignition x Fortnite"): `tools/gen/towngen.c` lays the town out,
`gtland.c` the farmland, `gtmodel.c` the models the test builds each frame,
`gtmesh.c` the shapes (rounded lofts, prisms, frustums, cones, blobs and domes,
walls of facade bays), `gtpaint.c` paints the textures, `gtbake.c` lights it,
and `src/glbench/gtown.h` is the plan and the pack's layout both sides share.

- **The town**: 3 x 3 blocks of 52 m round a square; the church north of it
  (nave, clock tower at the square, spire); twelve shops facing the square
  (gables to the street with their own windows, striped awnings, signs:
  BAKERY, CAFE, TOYS...); 36 houses (plaster in eight pastel paints or brick,
  pitched roofs in seven colours, chimneys, door canopies, front gardens with
  paths and picket fences or hedges); a ring road; lamps; lollipop, cone and
  oak trees in the gardens, the square and the churchyard. Kerbs, pavements,
  junctions, bold road markings.
- **The square**: a border of dark setts, four paths of slabs to a compass
  rose round the fountain (its own texture: an eight-point star, a granite
  band), cobbles between; raised round planters (stone rims, flowers heaped
  in them); three market stalls with striped canopies and crates of fruit; a
  cafe's tables under parasols; a statue on a plinth; a phone box, a post
  box, bollards across the paths' ends, bicycles in a rack, benches round the
  fountain; peg people (round bodies, ball heads, bright clothes) standing
  about, six more walking round the rose and round the square.
- **The farmland**: past the ring road a strip of fields to 133 m, then eight
  squares of farmland to 400 m (hills rolling up from the town, a knoll, a
  river's valley), then hazy land to the horizon. A patchwork of fields in
  rows (pasture with mown stripes, young crops in rows, ploughed furrows,
  yellow rapeseed, gold wheat with tramlines and bales, meadows), hedgerows
  between them with trees along them, a river winding round the town's north
  and east, two lanes from the ring road to two farms (farmhouse, barn, silos,
  shed), a hump-backed bridge, a windmill on its knoll (its sails turn), woods
  on the hills. The fields' colours are baked with their light into the
  farmland's lightmap pages (a pale detail texture over them): the patchwork
  is texels, not triangles; its trees are billboards.
- **Textures** (mipmapped, bilinear): grass, asphalt with its markings,
  paving, cobbles, roof tiles (tinted), the compass rose, the farmland's
  pale detail (128x128); a house facade atlas and a civic one at 512x512 (bays two storeys
  tall at 2.6 cm a texel: windows with lintels or brick arches, frames,
  glazing bars, curtains, sills, shutters and window boxes, panelled doors,
  shop fronts with goods, the church's stained glass, clock and door; the
  gables' own pictures with their windows); a props atlas of 256x512 (leaves,
  bark, wood, the fence's cut-out, awnings, signs, crates and fruit, barn,
  farmhouse and weatherboard walls, stone, bronze, a phone box, a bicycle's
  cut-out, the billboards: three trees and a person); a vehicle atlas (side
  windows with their pillars and frames, windscreens, rear windows, the
  bus's windows and destination board, lamps, grille, number plates, hubs,
  tyres, a sail's lattice); a glow, a shadow blob, and four clouds whose
  alpha fades to nothing well inside their edges.
- **Light**, baked by a small ray tracer over every shadow caster: the dusk
  sky's light by what a surface sees of it (ambient occlusion, a warm bounce
  from the ground), the sun 8 degrees up in the west-south-west by eight
  jittered rays (long soft shadows), the 22 lamps' pools, lit windows' and
  shop windows' glow on the pavements; on the walls lit windows glow whatever
  falls on them. A wall's paint goes in its light, so its windows and doors
  keep their own colours. Over 1 the light is scaled down whole (a sunlit
  wall stays orange). Into 21 lightmap pages (the 9 blocks' at 256x256, the
  four strips' at 256x64, the farmland's at 128x128 with its colours) for the
  ground, walls and roofs; into vertex colours for the props and the land
  past the farmland; for each tree and person the sun and sky at its crown.
  Warm orange sun, lavender shade, no darker than about half.
- **Drawing**: per cell (the 9 blocks, the 4 strips, the 8 farmland squares,
  the 4 sides of the land past them, the square's 4 quarters' props, the
  sky's 6 sectors and cap), frustum-culled: each lightmapped batch with its
  base texture on unit 0 and the cell's page on unit 1, both `GL_MODULATE`
  over the vertex colour (a tint): the G400's combiner. One texture unit (the
  base tier, `floor`): the same batches, then the lightmap pass
  `GL_DST_COLOR, GL_ZERO` with depth writes off and the fog's colour white
  (so the haze is applied once). The props: the props atlas over baked
  colours, alpha-tested cut-outs, near and far models by the cell's distance
  (42 m). Linear fog from 150 m (thinning as the camera rises) in the sky's
  colour at the horizon in each cell's direction, on only for cells reaching
  past its start (a fogged triangle leaves the Matrox's WARP for its fog
  slicing). The farmland's detail texture is as big as its pages (128x128):
  on that CPU path DOS-GL's G400 samples a second map smaller than the first
  at the first's size (seen 2026-12-10 with 128x128 pages under a 256x256
  detail: the fields repeated, garbage past them). The sky (a dusk gradient: gold and orange low towards the sun,
  rose, mauve, a deep dusk blue overhead; two ranges of far hills; clouds lit
  gold and pink from below) round the eye; the sun's glow behind the clouds;
  lamps, their pools on the ground, headlights and their pools on the road,
  tail lamps as additive sprites; a soft shadow under each vehicle
  (`GL_DST_COLOR`).
- **Trees and people** by their distance: a smooth model near (trees to 26 m,
  people to 16 m), a plainer one further (to 40 m), then a billboard (a quad
  turned to the camera about the vertical, alpha-tested, its corners lit by
  where they face); the farmland's trees always billboards. Built each frame
  on the CPU and lit by the sun and sky the baker found for each.
- **Traffic**: toy cars, vans, little trucks and a bus (rounded bodies,
  glasshouses with pillars, bumpers, wheel arches, lamps, plates), each on a
  lane round a block (clockwise, the block on its right) or round the ring
  road (the other way, its outer lane), so no two lanes cross; built from the
  pack's models each frame on the CPU (big wheels spinning and the front ones
  steering), lit by the same sun and sky as the bake, darker in the
  buildings' shadows (a sun map of the ground), with a plastic glint; plainer
  models past 45 m, no wheels past 110 m. Headlights on.
- **The story** (875 frames, 35 s): following the yellow car round the square
  at street level past the church and the shop row (0-12 s), across the
  square into the sun to the fountain and the church across it (12-21 s), up
  to the clock tower (21-27 s), rising into an overview of the town and its
  fields, the river and the windmill from the south-west (27-35 s).
  Catmull-Rom keys every 2 s, the chase blended in. Frame 450 is the fixed
  frame.
- **Budget** (a Pentium II 400 with a G400: DOS-GL about 9,000 cycles a
  triangle): about 5,000 triangles and 74 draws a frame over the story, at
  most about 6,500 (the fountain and the church, frame 465) and 106 draws
  (the overview); the detail is in textures, lightmaps, levels of detail and
  culling rather than triangles. The T line's `tris_frame` is the average,
  its note `draws`, `draws_max`, `tris_max` and `passes`. `GTOWN_LOG=1` logs
  each frame's (`GT-FRAME`). On one unit (the base tier) the lightmapped
  batches are drawn twice: about 6,700 triangles and 111 draws a frame.
- The higher tiers draw it the same way: the test is the DX6 tier's.

Its review frames: `--story-shots 75,240,330,450,560,650,760,874`.

### GCANY, Canyon (base: DX5)

A desert canyon at midday behind a red biplane, for one texture unit and a
Pentium II with a G200. `tools/gen/canyongen.c` lays it out, `cgterrain.c` makes
the land and its meshes, `cgmodel.c` the craft, the train, the hawks and what
stands in the canyon, `cgpaint.c` paints the textures, `cgbake.c` lights it;
`src/glbench/gcany.h` is the plan and the pack's layout both sides share, and
`gcpath.c` the river's line and the flight, built into the generator and
GLBENCH alike.

- **The land**: a plateau of red and buff sandstone with mesas and buttes
  (lobed outlines, a sheer caprock, a ledge and a talus apron), a dirt road;
  dry washes from both rims out over the plateau (branching, oblique to the
  canyon, their margins grown with brush), low swells of slickrock ringed with
  varnish, patches of darker red-brown desert pavement, low rock ledges,
  clusters of juniper, sage and rabbitbrush; the canyon cut along a meandering river: an inner gorge (the river's bed and
  green banks, a floor, talus, a sheer inner wall) under a bench, then outer
  walls (talus, cliff) up to the rim. The canyon's widths wander by smooth
  noise over the land (no seams where a bend's nearest point jumps) and swell or
  narrow at the places the story visits; the outer walls follow the river's
  line smoothed, the gorge the river itself. A far ring of the same land, and
  great mesas and buttes, to 7 km.
- **In the canyon**: a natural bridge over the gorge; hoodoos on a wide floor
  (columns of soft rock bulging and pinching in to a neck, leaning, each its own
  height and colour, under an overhanging cap of darker rock, smooth-shaded);
  the river in five columns across (lighter shallows, a dark channel, riffles at
  the bends and white water in patches, the sky's colour at grazing angles from
  the CPU each frame), low domed sandbars with wet rims at the bends; a railway
  along the benches, over
  the gorge on a timber trestle (a lattice of bents and braces, a deck) where a
  little train (a green engine with brass, a red cab, a green tender, yellow
  cars, smoke) crosses as the
  craft passes under; a ranch on a floodplain (false fronts with their signs, a
  barn, an adobe house, a windmill pump with a turning wheel, a water tank, a
  corral); cottonwoods along the river (near ones a trunk and limbs with clumps
  of leaves on them); saguaros old and young, barrel cactus, prickly pear, sage,
  rabbitbrush and junipers on the desert and the benches; hawks circling.
- **The craft**: a biplane (a lofted fuselage, two wings, struts, a tailplane
  and fin, a cowling and spinner, landing gear, the pilot in his helmet and
  goggles, a number on its sides, a two-bladed propeller turning and its faint
  blur), 366 triangles near, 83 far; banked into its turns.
- **The meshes**: the land outside the canyon is a right-triangle network
  (after Martini's) over a 2 m heightfield, its error the height's and the
  baked light's (so shadows' edges get vertices), in 128 m chunks at two levels
  of detail; the far level keeps the near one's vertices on the chunks' borders,
  so the two meet without cracks or skirts. The canyon, whose sheer walls such a
  network spends thousands of slivers on, is its own strip of cross-sections
  along its line (every 24 m near; a segment of 96 m far is its two end columns,
  which both levels share), each a knot where the profile's pieces meet and
  more where its height or light bends, and stitched by the pieces' rank across
  the canyon; a segment's level goes by its distance to the canyon itself, not
  to the plateau either side. The mesas are rays out from their middles the
  same way, in cells of their own with a third, very coarse level past 650 m.
  The ring is a coarse network and simple mesas.
- **Textures** (square, at most 256 x 256, mipmapped, bilinear): banded strata
  (its period 48 m up the walls: pale massive beds and red thin-bedded slopes,
  ledges, cross-bedding, joints, streaks of desert varnish), sand and grit
  with pebbles and tufts (tinted green on the floodplain by the vertex
  colours), rippled water, a wood atlas (boards, tin, shingles, the false
  fronts with SALOON, HOTEL, STORE and ASSAY, the track's ties, the deck, the
  tank), a cut-out atlas (saguaro, sage, prickly pear, cottonwood, juniper, the
  windmill's wheel and vane, the corral's fence), the trestle's lattice (a
  cut-out that repeats), a craft atlas (doped fabric with its ribs, the number,
  the pilot, the propeller, the engine, the cars, a hawk's feathers), a cumulus,
  and a soft puff at four opacities.
- **Light**, baked: the sun 52 degrees up from the south-south-west, its
  shadows by marching the heightfield and tracing the casters (the bridge, the
  hoodoos, the trestle's deck, the buildings); the deep blue sky by what each
  point sees of it (and a little scattered into the deepest shade); the
  sunlit rock's warm bounce into what the sky can't reach. Into the vertex
  colours (MODULATE with the texture): orange-red sunlit walls, cool violet shadows. The craft, the train and the hawks are lit the
  same way on the CPU each frame, in the canyon's shadow where the ground grid's
  height of sun says so, the craft's dope with a glint, the train's sides in the
  sun's light wrapped part way round (its livery bright from either side).
- **Drawing (the DX5 way)**: one pass a surface on one texture unit, MODULATE
  over the vertex colours, the same picture at every tier. No GL fog (it costs
  the Matrox cards CPU): past 650 m the vertex colours are drawn towards the
  horizon's pale blue on the CPU, the hazed batches copied into a few shared
  windows of 256 vertices; before that, past 120 m, the ground's greens and the
  water are drawn towards a dull olive and a slate grey-green (the rock and the
  cool shade left alone) (aerial perspective: the far
  river a quiet ribbon, no bright bands in 16-bit). Cut-outs (the plants as billboards turned to the
  camera about the vertical, the lattices, the fence, the wheel) are one bit
  of alpha, blended SRC_ALPHA, ONE_MINUS_SRC_ALPHA with no alpha test, depth
  writes off, sorted back to front; the soft things (the craft's blob shadow,
  dust from its shadow over sand, the engine's smoke, the propeller's blur)
  likewise, from a puff texture whose cells are four opacities so the vertex
  alpha stays 1. The sky is a dome of vertex colours by elevation alone (no
  term round the sun: its large triangles never show) with blended cumulus
  whose alpha is exactly 0 for the outer 12 of their 128 texels on every side
  (the generator checks it: no rectangle shows round them at any angle).
- **Card limits designed round**: every texture square (the ViRGE pads others)
  and no larger than 256; no second texture unit, no combiners; one blend,
  SRC_ALPHA with ONE_MINUS_SRC_ALPHA (the ViRGE's only one; the G100 stipples
  it), so no additive or multiplying blends; no alpha test (the ViRGE has none;
  the G100 keys only 1-bit alpha); MODULATE's alpha never the product of the
  texel's and the vertex's (the ViRGE takes one or the other); no fog; colours
  bold and bright for RGB565 and the ViRGE's RGB555.
- **Culling**: the frustum a cell at a time; from inside the canyon (below the
  rim) the plateau's flat chunks, the far ring, the mesas whose tops the rim
  hides and the canyon's own segments that rays over the ground grid find
  hidden; from outside it, a far segment's interior on the eye's own side when
  the sight line crosses that rim below it (the bench's far edge hidden: the
  eye further out from the rim's line than 2.3 times its height), with the
  river, the sandbars, the hoodoos, the bridge and the ranch at its bottom; the
  train when the rim hides it, its last cars past 350 m. The far levels are
  copied into the shared windows of 256 vertices with the hazed ones (fewer
  draws).
- **The story** (875 frames, 35 s, the craft at 46 m/s on a Catmull-Rom path by
  arc length): low over the desert among the cacti, its shadow raising dust
  (0-6 s); over the rim and down into the canyon (6-11 s); under the natural
  bridge, watched from the river beyond it (11-15 s); between the hoodoos
  (15-18 s); under the trestle as the train crosses, watched from the bank
  (18-22 s); past the ranch (22-26 s); a climb out over the north rim and a turn
  along it, the camera close behind and out over the canyon, looking ahead and
  down past the craft: the sunlit wall, the river far below, the mesas (27-35
  s). Frame 505 (the trestle) is the fixed frame.
- **Budget** (a Pentium II 266 with a G200: DOS-GL about 120,000 triangles a
  second): about 3,030 triangles and 40 draws a frame over the story (the
  desert about 3,000, the canyon 2,950, the climb 2,750), at most about 4,850
  and 57 draws (crossing the rim and diving, frames 160-260 average 3,800: the
  canyon and the plateau to the horizon in view at once). The T line's
  `tris_frame` is the average, its note `draws`, `draws_max`, `tris_max` and
  `passes` (always 1). `GCANY_LOG=1` logs each frame's (`GC-FRAME`: the sky,
  the land near and far, the ring, the plateau, the canyon and the mesas, the
  cut-outs, the soft things, the models).

Its review frames: `--story-shots 75,170,330,400,505,610,760,874`.

## The registry

GLBENCH's tests are rows of `src/core/tests.json` with `"prog": "glbench"`
(groups too) and a `tier` (and a `floor` where a fallback runs it lower);
`weight` scores the game tests (group `game`). `tools/registry.py gen OUT
--prog glbench` writes GLBENCH's header (`build/gen/glbench/registry.h`, with
`DB_TIER` and `DB_FLOOR` rows); the
default header (BENCHG, BENCHGL, DBMENU) holds the other rows only, as
before. `registry.py list SEL --prog glbench` lists a selection. A test's code
is a `test_impl` (`src/core/reg.h`, shared with BENCHG and BENCHGL) in
`src/glbench/t_*.c`.
