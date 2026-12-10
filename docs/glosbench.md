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
frame). Its frames in `out/glbench-test/a/` are the tests' OSMesa references. `tests/unit/test_glb.c` checks the
256-vertex spans, the DXT1 encoder and the procedural images (the normal map
among them).

`make glbench-loopa CARD=g400` runs every test in 86Box with 5 frames each
(`GLBENCH_ARGS`): which run and which skip, not speed (86Box's is no card's).
GTOWN's whole story with its review frames takes about 6 minutes there and
reports only at its end, past run.py's idle limit:
`GLBENCH_ARGS="--tests GTOWN --frames 875 -fixed -test --story-shots
75,240,330,450,560,650,760,874" LOOPA_FLAGS="--idle 1800 --timeout 3600"`.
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

### GFORS, Forest (DX9)

A forest valley on an early misty morning, the DX9 tier's game test: cool
greens and blue-grey mist low in the valley, a low sun's beams through the
trunks and the canopy's gaps, sunlit bark and dappled light on the path, deep
shade under the trees, a clear stream over a pebbly bed. `tools/gen/forestgen.c` lays
the valley out (the land, the stream, the path, the clearing, where everything
stands, the far land, the camera's keys), `fgmodel.c` makes the models,
`fgpaint.c` paints the textures, `fgutil.c` has the small maths;
`src/glbench/gfors.h` is the plan and the pack's layout both sides share,
`t_forest.c` draws it and `gfprog.c` holds its programs. `GFORS.PAK` (about
29 MB) is made in about 13 s.

- **The valley**: 400 x 320 m in detail (10 x 8 chunks of 40 m, at 2.5, 5 and
  10 m; a block of 2 x 2 chunks at the plainest), the far land round it to
  2.6 km (ridges with finer spurs, the valley going on west, a forest roof over
  it, 1,150 far trees as cards: three spruce shapes, a broadleaf, varied in
  height and tint; its roof's texture at two scales under a colour of its own:
  darker spruce and lighter broadleaf tracts and groves, clearings, grey rock
  bands where it is steep). A stream meanders down the floor over three falls
  (five to eight sheets of water curving over the lip, streaks scrolling down
  them, their alpha falling off at their sides; faceted mossy stones bedded on
  each side of the lip and standing in the pool with foam streaming past them;
  fans of lacy foam churning out across the plunge pool; spray rising from it);
  milky mist banks fill the valley floor out to the west, lit gold where the sun
  reaches them; a path runs along its north bank under
  the trees, over a plank footbridge, up through a stile in a dry-stone wall to
  a meadow clearing (grass swards, daisies, buttercups, bluebells, campion) and
  a ruined chapel at its west edge, and on up the slope. The clearing lies in a
  gap in the forest towards the sun.
- **The chapel**: rubble walls (irregular stones in rough courses in a lime
  mortar, each stone its own grey, blue-grey, brown, buff or dark, lichen
  crusts, a normal map) built as columns of stone with their tops broken along
  a profile: the gables still showing the fallen roof's line, the north wall
  fallen in its middle; rain streaks darkening down from the walls' tops and
  the sills, damp green at their feet; a pointed east window with its mullion
  and the stumps of its Y tracery, a round-headed west door, small pointed and
  square windows; fallen blocks and three roof timbers inside, three
  gravestones south of it; ivy climbing from the ground up the north wall and
  the gables (branching stems, ragged outlines), grass and nettles along the
  walls' feet, grass on their tops. The stone is calm: larger stones, one
  weathered grey-buff in shades, a mortar near its tone, lichen in broad
  patches; the ivy dark blue-green with a glint on each leaf.
- **Trees and plants**: about 1,440 spruces, 320 beeches and 115 birches
  (birches by the water, spruce on the upper and north slopes), 2,550 ferns of
  two kinds and 4,700 patches of grass and 45 of meadow (4 m square: 15 clumps of
  sward cards each, three crossing, rows of blades in two greens and a dry
  straw, with tufts and, in the meadow, flowers between). A tree's near model
  (within 20 m) has a trunk with a root flare and real branches: the spruce
  whorls of drooping branches, each with sprays in a shallow V, an upright
  card through it (no strips edge-on) and a skirt of sprays under it (about
  1,250 triangles); the beech limbs branching three
  times to twigs with leaf clusters (720); the birch a slender white trunk
  with dark drooping twigs (900). A plainer model to 64 m (200-290 triangles), then two
  crossed cards (each chunk's trees in one static batch, their corners grown in
  the vertex program from nothing at 58 m: no popping, no draw a tree). A camera
  corridor and the bridge, wall, chapel and stream keep the way clear.
- **Rocks**: boulders and outcrops are spheres swelled by noise and cut by five
  to twelve random planes (each point pulled in along its own direction onto
  the nearest, so no facet folds), every facet flat-shaded (sharp edges, flat
  faces), moss on what faces up, their bases sunk; stream stones rounded,
  darker and glinting where wet; seven big outcrops by the walk. (Until round
  four every rock was inside out, its triangles wound clockwise: shells where
  water or ground cut them.)
- **Textures** (painted by code, CC0): grass, leaf litter (leaves, needles,
  twigs, roots, small stones, moss patches), moss, and pebbles in sand for the
  stream's bed and screes (512 x 512) with a ground normal map; rock; a bark atlas (spruce's plates, beech's
  grey, birch's white with lenticels, planks) with its normal map; the chapel's
  rubble walling and the wall's dry stone with theirs; a 1024 x 1024 foliage
  atlas (spruce sprays, beech and birch leaf clusters, a fern frond, a grass
  tuft, a rough tuft with nettles, two flower tufts, two swards, climbing ivy,
  five far trees), its cut-outs' mipmaps keeping their coverage; the water's
  ripples (noise drawn out along the flow); falling water's streaks; lacy
  foam; a billow of mist; the sky and the sunlit banks as the water sees them (a paraboloid
  map, mostly sky); the far forest's roof; a mote. A 1024 x 1024 macro texture
  over the detailed land holds the canopy's deep shade, the path's earth, the
  wet banks and the stream's green-brown bed, open to the sky, its deeper
  channel darker in pools.
- **The light**: the sun 18 degrees up, east by south, up the valley; the story
  walks west, so most of it is lit from behind or the side; warm sun, a cool sky
  hemisphere, a green bounce from the ground. The sun itself a small fierce
  disc with a tight bloom.
- **Drawing**, a frame (all through ARB programs, `gfprog.c`):
  1. the sun's shadow map: a 1024 x 1024 depth texture (a framebuffer object)
     drawn from the sun, an orthographic box round a point ahead of the eye
     (76 m across, wider as the camera rises), polygon offset; the casters:
     rocks, logs, the chapel, bridge, wall and stile, the trees (the plain
     model within 18 m, cards further), cut-outs alpha-tested;
  2. the god rays, when the sun is near the view: the sun's disc and a tight
     halo and what hides them (the far land, the chapel, trees: cards; only
     what lies within 29 degrees of the sun and rises to its glow) black, into
     a 256 x 256 target; blurred towards the sun twice (eight samples, the
     second pass's steps an eighth of the first's);
  3. the frame in two depth ranges, so that a 16-bit depth buffer holds both:
     the sky, the far land and its far trees (30 m to 3.4 km), then the depth
     cleared and the valley (0.35 to 440 m): the ground, the rocks, stone and
     wood, the trees' bark, their leaves, their cards, ferns, ivy, grass and
     meadow, the stream (premultiplied over its bed), the falls' sheets, foam,
     the mist banks (premultiplied, faded where seen edge-on and close to), spray
     at the falls, the light shafts, motes, crows;
  4. the god rays added over it.
- **The light shafts**: 14 slices facing the view from 1.2 to 42 m, each
  fragment the sunlight the mist scatters there (the mist's density, thinner
  with height twice as fast as the mist's own, by the slice's thickness, a
  phase brighter towards the sun, less what the mist between hides) where the
  shadow map lets the sun reach (four samples, 1.6 texels apart): beams between
  the trunks and through the canopy's gaps, the trees' shadows dark streaks
  through them, from every side the sun stands on, not only into it.
- **Instancing**: a model's vertices are copied eight times into its buffers,
  each copy's slot in its second texture set; an instanced draw sets 16 local
  parameters (eight instances' place and size, turn, phase and tint) and draws
  as many copies as it has instances; the vertex program picks its instance's
  two parameters by weights of 1 for its own slot and 0 for the others (no ARL:
  DOS-GL's NV cards run programs with ARL on the CPU). The wind sways them in
  the vertex program (two slow waves and a flutter, sines by parabolas, by each
  vertex's sway weight and the time); grass patches lie on the ground by their
  corners' heights (bilinear) and shrink to nothing at 21 m, ferns at 28 m.
- **Fragment programs**: the ground (four detail textures by the vertex
  weights, the macro texture, a bump map laid flat, the sun, the shadow, the
  sky); bark, rock, stone and wood (a normal map in a tangent frame the vertex
  program makes, moss on what faces up, wet stones darker with the sun's
  glint); leaves (wrapped light, the sun shining through them towards it); the
  stream (two ripple maps at two scales scrolling downstream; Fresnel between
  the reflected sky and banks and the bed seen through a cool, clear body,
  thicker where deeper, the reflection weaker within about 30 m of the eye so
  the bed shows near the bank; faded out at its shores; the sun's glint; white
  water below the falls); the
  falls' sheets (streaks, the sky, the sun through them); the far land (two
  scales of the roof under its colour, rock bands) and cards; the sky (the
  mist's colour at the horizon, the sun's bloom and disc). Every surface's
  light has a small fill under it (env 18): nothing goes black, ferns and
  rocks in shade included; leaves and fronds take part of their light through
  them even in shadow. The shadow is compared in the programs: four samples round the
  point, each compared softly, averaged and faded out at the map's edge. The
  mist is the vertex programs': a layer whose density halves every 6.5 m over a
  plane along the valley floor, integrated exactly along each ray, and a haze;
  its colour cool blue-grey, warmer towards the sun.
- **The cheaper variants**: the ground, solid, leaf and water programs each
  have one (one shadow sample, fewer textures, no bump or glint). A program is
  loaded full; if `GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB` says it is past the
  card's limits, its cheaper one instead (`GB-WARN` if that is past them too).
  `GFORS_LITE=1` takes every cheaper one (or a mask, `GFORS_LITE=0x5`). The T
  line's `lite` is the mask used (1 ground, 2 solid, 4 leaf, 8 water). By
  DOS-GL's own compilers (`make gfors-progcheck`, `tools/gen/gfprogcheck.c`)
  every full program fits the R300 family (the X700 and the X1650 Pro: at most
  57 of its 64 ALU instructions (the water's; the solid surfaces' 49), ten
  texture instructions, two indirections, eight inputs), the NV30 (the FX 5200) and the NV40 (the 6200, the 7600 GT);
  the vertex programs are at most 123 instructions on the NV30 (of 256) and
  119 on the R300 (of 256).
- **Samples**: where the screen has samples (`-samples 4`, the high preset),
  the foliage's cut-outs are alpha to coverage, else the alpha test. Where
  samples were asked for and the screen has none but the GL has
  `GL_EXT_framebuffer_multisample` and `_blit` (Mesa's llvmpipe on the host),
  the frame is drawn into a multisampled framebuffer and resolved onto the
  screen. The T line's `samples` is what the frame got.
- **The story** (1000 frames, 40 s, walking west with the sun behind): low by
  the stream in the mist below the east fall, looking downstream (0-2.5 s);
  turning to the sunlit north bank, up the south bank through the trees
  (2.5-10 s); the clearing: a look east into the sun through the birches at its
  edge, the flowers backlit, then across the meadow (10-12.5 s); the chapel's
  sunlit east gable and north wall (12.5-17.5 s); over the stile, down through
  the trees to the footbridge and over it (17.5-27.5 s); the second fall close
  from the north bank, side-lit, its pool filling the frame (27.5-30 s); west
  along the north
  bank, a look south across the stream with the beams between the trunks
  (30-35 s); up over the canopy, the misty valley going on west to the ridges
  (35-40 s). Catmull-Rom keys every 2.5 s, in the pack. Frame 875 (the beams
  across the stream) is the fixed frame.
- **Budget** (the host's count over the whole story at 640x480): 45,900
  triangles and 136 draws a frame on average, at most 65,800 triangles and 196
  draws (frames 856-858, the beams across the stream: seven frames are over
  65,000); of the average (round three's split, near as it is), the shadow map 11,500 triangles and 30
  draws, the god rays 700 and 4, the far land 5,800 and 25, the ground 6,100
  and 19, rocks and stone 6,200 and 10, the trees' models 10,400 and 13, their
  cards 1,900 and 20, ferns, grass and ivy 3,100 and 4, the stream, its falls
  and mist banks 1,800 and 6, spray, shafts, motes and crows 1,400 and 4. `GFORS_LOG=1` logs each frame's
  work by what (`GF-FRAME`). The T line's `tris_frame` is the average, its note
  `draws`, `draws_max`, `tris_max`, `lite` and `samples`.
- The host test also runs it held to DX7 (skipped with `why=needs_dx9:...`),
  with `GFORS_LITE=1` (`lite=15`, another frame, the same twice) and with
  `-samples 4` (`samples=4`, the same frame twice).

Its review frames: `--story-shots 50,175,250,375,500,750,875,999`; the high
preset's at its own 1024x768 (`--preset high`). In Loop A it runs on DOS-GL's
software renderer only (86Box has no DX9 card), about 5.6 minutes a frame
there: `GLBENCH_LOOPA=gfors-soft GLBENCH_ARGS="--tests GFORS --modes 320x240
--frames 1 -fixed -test" LOOPA_FLAGS='--pre "SET DGL_DEVICE=mem" --pre "SET
GFORS_LOG=1" --idle 3500 --mem 128 --timeout 9000'` (`GFORS_LOG` writes a line
a frame, inside run.py's idle limit); `glbench-loopa` puts `GFORS.PAK` beside
the program.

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
