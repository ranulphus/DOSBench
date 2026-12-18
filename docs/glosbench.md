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
Town" (below). G4 added the DX7 tier's: GHARB, "Harbour" (below). The DX9
game test and the GLOS front end come later.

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
- **S** when a scored test was selected: the game tests' GLOS Bench score
  (below, "The score"), from `score.c` under GLBENCH's own rule; then the
  run's `tier`, and `forced=1 tier_card=..` when a lower tier was forced.
  `tools/report.py` recomputes each program's from its own T lines
  (`registry.score(..., prog)`).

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
- **GLBENCH_NOEXT=name,...** (the host test's): extensions taken as
  unlisted, so a test's skip is seen on a GL that has them
  (`GLBENCH_NOEXT=GL_ARB_point_sprite,GL_NV_point_sprite`: GF5SPR skipped
  with `why=needs_GL_ARB_point_sprite`). Features struck so are struck from
  the H line's `caps` too.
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

## The score

The GLOS Bench score (`scorever` 3, the registry's `glbench_score`) is 10 x
the weighted sum of the four game tests' average frame rates, as
3DMark2001's was:

- A game test above the card's tier (skipped `why=needs_<tier>:...`) counts
  **0** and the run is still complete: every card gets a number, a DX6 card
  from Canyon and Toy Town, a DX9 card from all four. The S line lists them
  in `zero=` and counts the tests that ran in `scenes=` (`scenes=2/4
  zero=GHARB,GFORS` on a G400).
- Any other skip or failure (a pack not installed: `why=no_GHARB.PAK`; a
  render target the card refused) leaves the score **incomplete**, named in
  `missing=`, with no number: a card that should run a test and doesn't is
  something to look at, not a 0.
- A forced lower tier (`--tier`, `GLBENCH_TIER`) scores the same way, its S
  line saying `forced=1`: a check of the lower tiers' paths, not a card's
  score.
- `--frames` runs are `status=quick`; Esc gives `aborted` and no score.
- **The weights** (the owner, 2026-12-11): Canyon 1, Toy Town 1.6, Harbour
  3, Forest 20; the score 10 x their weighted sum. The registry keeps them
  whole (5, 8, 15, 100, with the scale 2), as score.c's weights are
  integers.
  - Toy Town's 1.6 is its cost against Canyon on the G400, the DX6 card it
    is made for (31.1 against 49.7 fps), so a DX6 card's two scenes count
    alike.
  - Harbour's 3 and Forest's 20 are their costs against Canyon on the two
    DX9 cards (the X1650 Pro and the 7600 GT, geometric means: Canyon 454,
    Harbour 137, Forest 23 fps), so each scene gives a DX9 card about a
    quarter of its score.
  - With them: X1650 Pro about 22,900, 7600 GT about 18,500, G400 about
    995 (2026-12-11 builds, `scorever` 1). `scorever` changes with any later change.
  - `scorever` 2 (2026-12-13, the owner's word): Canyon's content fixed (the flight's loop before the arch, a
    truss span where the craft crosses the trestle, the track level and meeting the banks; +1.7% triangles on
    average), so Canyon's rates and every score changed. Scores from `scorever` 1 aren't comparable; the
    7600 GT's reference is re-measured under 2.
  - `scorever` 3 (2026-12-13 evening, the owner's word; every change to a scored scene gets a new version):
    Canyon's far plateau drawn with its ground and plants (the plateau by the rims at one level of detail,
    no longer missing or changing shape as the canyon's level changes), its models closed and facing out
    (the engine, the cars and the buildings had faces wound inward, culled), and no slivers of ground left
    standing out of the walls by the benches (+5.2% triangles on average against 2). Scores from 2 aren't
    comparable.
- `tests/fixtures/score_sum.txt` (score.c's `score_sum` and
  `tools/registry.py selftest`) and `tests/fixtures/results_glbench.txt`
  (`tools/report.py selftest`: zeros must be tier skips) check the rule.
  DOSBench's own score (BENCHG, BENCHGL) stays its geometric mean.

## The renderer (`src/glbench/r.c`)

The first pieces of the tiered renderer, which the tests draw through:

- **State cache**: texture binds and environment per unit (4 followed),
  blend (off, alpha, add, multiply), depth test and writes, culling, the
  client arrays; only changes reach GL. `r_clear` turns depth writes on
  before clearing depth (a clear honours `glDepthMask`). `r_unit` selects a
  unit for state a test sets itself (the combiners). Before each test
  `r_reset` puts back what tests set by hand: fog, lighting and the light
  model's ambient, texture-coordinate generation, cube maps, texture
  matrices, programs, polygon offset, the alpha test, lights 1 to 7, the
  colour mask, point size and sprites, a white current colour; and clears
  any GL error left.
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
  (`r_mesh_immediate`, unit 0's coordinates only), or a range of its
  vertices as points (`r_mesh_draw_points`: GF5SPR's sprites). `r_mesh_draw_map` puts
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
                          and build/data/GHARB.PAK
    make glbench-host     build/host/glbench: dgk's headless platform on OSMesa, in RetroGPU's dev container
    make glbench-test     the host test (also the last step of make tests-host)
    make glbench-loopa CARD=g400   one Loop A run, every test: out/loopa-glbench-g400/

GTOWN's content is `build/data/GTOWN.PAK`, made by `build/tools/towngen`
(`tools/gen/`, host C, about 30 s: the baking) and put beside GLBENCH.EXE
(`C:\TEST` in Loop A: the target passes `--file`); off DOS GLBENCH finds it in
`DGK_DATA_DIR` (the host test sets `build/data`). Without it GTOWN fails with
`why=no_GTOWN.PAK`.

GHARB's is `build/data/GHARB.PAK` (13.5 MB), made by `build/tools/harbgen`
(`tools/gen/harbgen.c` and `hb*.c`, host C, about 80 s: the baking, the
cube, hemisphere and sphere maps), beside GLBENCH.EXE the same way (`--file` in Loop A);
without it GHARB fails with `why=no_GHARB.PAK`.

GCANY's is `build/data/GCANY.PAK` (3.6 MB), made the same way by
`build/tools/canyongen` (`tools/gen/canyongen.c` and its `cg*.c`, about 15 s)
and put beside it too (the Loop A target passes both); without it GCANY fails
with `why=no_GCANY.PAK`. `canyongen OUT.PAK MAP.PPM` also draws a map of the
land, the river, the flight and the plants, and its log the flight's clearance
over the land a second at a time and the craft's least clearance from what
stands in the canyon (the arch, the hoodoos, the trestle's deck and lattices,
the buildings).

The host test (`tools/glbench_test.py`, in the dev container) runs every
GLBENCH test headless with `-fixed` and 6 frames (`GLBENCH_FAKE_TNL=1`):
twice (well-formed H and T records, every test ok with its registry metric,
the same frame CRCs, saved frames and occlusion counts both times,
`us_change` on the state-change tests), held to DX6 and to the base tier
(every test above the tier skipped with `why=needs_<tier>:...` and
`forced=`, the rest drawn exactly as before, the smoke test on one unit at
the base tier), in two modes in one run, without the fake transform (GF2H16
and GF2HLT skipped with `why=needs_GL_DGL_hw_tnl`) and with `-samples 4`
(OSMesa has none: GF5MSA skipped), and with the point sprites hidden
(`GLBENCH_NOEXT`: GF5SPR skipped). The first run also checks the notes of the
tests added after G3 (lights and triangles, the Z-only frames the clear's
colour alone, the bandwidth estimate, the programs' instruction counts, the
sprites' points). GTOWN's record is checked in the first run
(group `game`, `tier=dx6`, one pass, its draws and triangles a frame within the
budget, a frame neither dark nor blank, the S line its score) and its base-tier
fallback both ways (`--tier base`, and `GLBENCH_TIER=base` drawing the same
frame). GHARB's likewise in the first two runs (group `game`, `tier=dx7`, the
cube map's reflections, one pass on Mesa's eight units, its draws and
triangles within the DX7 budget, a lit frame, the S line), skipped below DX7
(`why=needs_dx7:...`, `forced=`), then on its own held to DX7
(`GLBENCH_TIER=dx7`: the same frame as at Mesa's dx9), by its sphere map
(`GLBENCH_NOCUBE=1`, twice: its own frame, the same both times), on two units
(`GHARB_UNITS=2`: `passes=2`), with the S3TC blocks decoded
(`GLBENCH_NOS3TC=1`), and its boats' clearances (`GHARB_CLEAR=1`: no hull
overlaps another or a wall in any frame; a boat under way keeps 5 m from any
hull and 3 m from any wall, any two hulls 2 m apart, a moored one 0.3 m off
its wall).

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
--frames 875 -fixed -test --story-shots 75,188,330,400,505,610,760,874"`, with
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

Added after G3, after 3DMark's own feature tests: the high polygon count
(GF2HL1 and GF2HL8, 3DMark2001's: four 10,000-triangle tori in vertex
buffers lit by GL from one light and from eight, directional, point and
spot, on every card: the card's lighting engine where it has
`GL_DGL_hw_tnl`, DOS-GL's CPU lighting elsewhere, the note's `tnl` saying
which), the Z-only fill (GF1ZON back to front, every layer written: the
shadow pass's rate, which NV3x and NV4x double; GF1ZFB front to back, what
early Z rejects), a blended fill for bandwidth (GF1BWD), the fragment
programs by length (GF5FPS, GF5FPM, GF5FPL: 4, 16 and 48 ALU instructions
with GF5FP's two fetches, within the R300's native limits, `native` from
GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB) and point sprites (GF5SPR, Kpoints/s).

**MSAA**: a test can't change its own screen, so GF5MSA measures at the
samples the screen has and says so (`samples=`). Run it once per setting:

    GLBENCH --tests GF5MSA -colour 32              (no samples)
    GLBENCH --tests GF5MSA -colour 32 -samples 4

32-bit colour because the X1650 Pro draws samples only there (the 7600 GT at
16 too). A run that asks for samples and gets none skips it
(`why=needs_samples:asked_4_got_0`); the cost is the first rate over the
second.

**Bandwidth**: GF1BWD likewise measures the screen it is given (blended,
textured, depth-tested layers: colour and depth read, colour written), its
note says which (`colour_bits`, `depth_bits`, `bytes_px`), and its `mbyte_s`
estimates the bytes moved from them (2 x colour + depth a pixel: 6 at 16-bit
colour with Z16, 12 at 32-bit with Z24; textures not counted). The session
runs it twice: the default run (16-bit) gives the 16-bit figure, and

    GLBENCH --tests GF1BWD -colour 32

the 32-bit one.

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
  slicing). The farmland's detail texture is as big as its pages (128x128).
  (Chosen 2026-12-10 after a 256x256 detail over 128x128 pages drew wrongly
  in Loop A's G400: that was 86Box's WARP model, before RetroGPU's local
  patch 0141 of 12-11, which kept map 0's size for map 1 after a fog slice
  that drew no row. Not DOS-GL, and not the real G400: RetroGPU's conformance
  t87 draws different-sized maps right on bench A's G400 by both the WARP and
  the CPU setup, 2026-12-18. The size stays, so the scene and its scores
  don't change.) The sky (a dusk gradient: gold and orange low towards the sun,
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

### GHARB, Harbour (DX7)

A working harbour on a bright morning: the sun 35 degrees up in the
east-south-east, a clear sky with a few fair-weather cumulus, crisp light and
shadows, a deep blue-green sea, haze only far out. `tools/gen/harbgen.c` lays
it out and writes the pack, `hbmesh.c` builds it (boxes, prisms, truss members,
hulls lofted from stations), `hbpaint.c` paints its textures, `hbdxt.c`
compresses them (a range-fit DXT1 and DXT5 encoder), `hbbake.c` lights it and
bakes the reflections, `hbmodel.c` builds the boats and machines; and
`src/glbench/gharb.h` is the plan and the pack's layout both sides share.

- **The harbour**: a basin walled in dressed stone (ashlar, bump mapped:
  courses of their own heights, rounded arrises, chisel-drafted margins round
  rock-faced or point-tooled faces, recessed joints; wet and weedy up to the
  tide's line in the lightmaps): the town's quay along its north side with
  bollards, ladders, tyres hung as fenders, a pontoon for the sailing boats,
  the fish market (striped awnings, fish boxes), the ferry's terminal and the
  harbour stores (painted signs, fascias, high windows, framed roller doors,
  skylights in the roof sheets, ventilators along the ridges), a clock tower;
  the container terminal down its east side; the breakwater round its
  south-west (a walk, a parapet, a revetment) with the lighthouse on its
  head (a stone base, a white tower, a red-capped lantern).
- **The terminal**: three ship-to-shore cranes, lattice and truss (portal
  legs and beams, a boom of two Warren trusses with its cross members, the
  apex's A-frames and their stays, the machinery house; each face of the
  steel its own light, darker where the members meet); 12 blocks of
  container stacks one to four high in eight liveries (corrugated sides in
  the texture and the normal map, bump mapped, lightmapped), a cargo office;
  a container ship alongside with its cargo.
- **The town**: eight rows of houses up the hill behind the quay, each row's
  reach its own (a ragged edge): whitewashed (now and then cream, ochre, pink
  or yellow) with blue or green shutters, or stone with wooden ones, one to
  four storeys, now and then set back behind a front garden; hipped roofs of
  terracotta barrel tiles, gabled either way, lean-tos, or flat behind
  parapets; streets of setts, four lanes zigzagging up from street to street
  and stone stairs up from the quay, garden walls of rubble (bump mapped),
  cypresses, olives and umbrella pines (a flat, wide crown on a tall, bare,
  forking trunk); a church with a bell tower, a villa in its walled garden, a
  domed chapel at the top.
- **The hills**: ridged hills all round, their broad colour from the land
  itself in a macro texture over a fine-grained detail (no patches to repeat
  from high up): golden grass, scrub, pine woods on the upper slopes and in
  the valleys, rock on the steep slopes and the crests, terraces of olives
  round the town, the road up the hill in its bends (the town's ground takes
  the same in its lightmaps); over them a castle on the knoll above the town,
  the terraces' dry-stone walls along the contours with their olives, and
  the woods' pines (crossed cut-outs).
- **The boats** (`hbmodel.c`; hulls lofted from stations with sheer, flare
  and more flare forward, bulwarks, rows at the paint's lines; names as
  cut-out decals following the hull): three kinds of fishing boat in their
  own liveries (a stern trawler: wheelhouse forward, its windows and door,
  the mast, an orange gantry over the stern, the net drum, trawl doors; a
  purse seiner: wheelhouse aft, a tall mast, its derrick and power block,
  outriggers raised, the net heaped on the afterdeck; a lamp boat: a small
  cabin, booms spread wide, a rack of lamps); the ferry (STELLA MARIS: two
  decks of windows, raked fronts, rails round the promenade and upper decks,
  the bridge with its wings, a round raked funnel in the line's colours,
  lifeboats on davits, portholes along the car deck, the stern door); the
  container ship (MERIDIAN STAR: a sheer rising forward, bow flare, a
  bulbous bow, plating, a white sheer line, its name on the bows and across
  the stern, draught marks at the stem and the stern, ribbed hatch covers
  under the stacks, lashing bridges, a stepped white superstructure aft with
  the bridge's wings, the funnel behind, the freefall lifeboat); the tug;
  sloops with cambered sails (under sail) or furled (moored). Each has a
  far model (100 to 250 triangles) from a distance of its own.
- **Life**: the ferry crossing from the sea to its berth; the tug waiting
  just inside the mouth, then escorting the ferry in, 22 m off its port
  side (some 9 m of water between the hulls); six fishing boats moored along the quay and three sloops at the
  pontoon, bobbing (a pure function of the frame); two sloops under sail off
  the breakwater, heeled; the cranes' trolleys out over the ship and back;
  two straddle carriers along the yard's lanes; two buoys at the mouth;
  four flocks of six gulls (sprites of three wing beats, about 1.7 m across)
  over the fishing boats, round the lighthouse, after the ferry and over the
  fish market.
- **Textures** (512x512 at most, mipmapped, trilinear, the preset's
  anisotropy): the base textures DXT1 (or DXT5 where they have alpha: the
  props atlas's cut-outs, names and gulls, the clouds, the foam) in the pack, sent as they
  are where `GL_EXT_texture_compression_s3tc` is listed, else decoded at load
  to 565 (`GL_RGB5`) or 4444 (`GL_RGBA4`); the normal maps (ashlar, rubble,
  corrugation, the water's), the lightmaps and the water's reflection as RGB
  (S3TC's blocks would spoil a normal map's dot products and a lightmap's
  gradients).
- **Light**, baked by the ray tracer over every shadow caster (trees'
  crowns let some through): the sky by what a surface sees of it, a bounce
  from the sea and the ground below the horizon, the sun by six jittered
  rays; into 7 lightmap pages (four 512x512, three 512x256) for the ground,
  walls, roofs and containers, into vertex colours for the props, the
  cranes (with a near occlusion: darker where the members meet) and the far
  land. Into the bumped surfaces' vertex colours goes
  the sun's way in each vertex's tangent space, its part across the surface
  scaled by how much of the sun the vertex sees, its part out of it a half.
- **Drawing**, by material, then cell (15 cells: the town's two halves, the
  quay's two, the terminal's two, the breakwater, each crane, the far land's
  three, the shore's foam, the sky), frustum-culled; the static world in vertex buffers (on
  the card where it transforms, `GL_DGL_hw_tnl`):
  - bumped (ashlar, rubble, containers): unit 0 the normal map `DOT3_RGB`
    with the primary colour, unit 1 `MODULATE` the base texture at
    `RGB_SCALE` 2 (a flat texel comes out as the base), then the cell's
    lightmap: on a third unit where there is one, else a second pass
    `GL_DST_COLOR, GL_ZERO` with depth writes off and the fog white
    (`passes=2`);
  - lightmapped: the base texture over the vertex colour (a tint) on unit 0,
    the page on unit 1;
  - vertex-lit: the props atlas (cut-outs alpha-tested); the far land, its
    fine detail on unit 0 and its broad colour (the macro texture, stored at
    a half) on unit 1 `MODULATE` at `RGB_SCALE` 2;
  - the boats, ship, trolleys, straddle carriers and buoys: their own
    matrices over their meshes in vertex buffers (the near model, or past
    its distance the far one), lit by GL's lights (the sun `GL_LIGHT0`
    directional, the sky's fill `GL_LIGHT1`, colour material, a specular
    glint), the atlas's alpha cutting out the rails and the names, the paint
    glossy: unit 1 the reflection by `GL_INTERPOLATE` with the colour's
    alpha (the gloss: a hull's about 28%), where the card draws that
    exactly: DOS-GL's `GL_DGL_texture_env_exact` is asked once at the
    test's start with the boats' state set, and a card answering 0 draws
    the paint without the reflection (the T line's `boats=plain`), the
    simpler look it draws exactly, rather than its own approximation of the
    mix (the G400's combiner would multiply the reflection in). Every DX7
    card DOS-GL draws answers 1 (the R100 and RV200 Radeons, the Quadro2,
    the R300 and NV30 families, the software renderer), and so does a GL
    without the extension (Mesa): no card's Harbour changed, `scorever`
    stays 3;
  - the water: a grid laid over the screen each frame (28 columns across the
    view, 21 rows up to the horizon, each vertex where its ray meets the sea,
    at most 3 km out), its normals waving with long swells and a light chop
    (each fading where the vertices are too far apart to follow it). Pass 1:
    unit 0 the ripples' normal map (two drifting layers in the pack's
    texture, about 7 m and 4 m a tile) `DOT3_RGB` with the colour, a vector
    whose height is one less the vertex's Fresnel term (Schlick's, 2.5%
    straight down) and whose other parts are the way to the eye in the map's
    plane: the sea's share per pixel, the facets turned to the eye showing
    more sea and those turned away more sky; unit 1 `GL_INTERPOLATE` between
    the sea's deep blue-green (the unit's constant) and the reflection by
    that share. Pass 2, added (`GL_ONE, GL_ONE`): the second layer `DOT3_RGB`
    with a half-way vector (the sun's where its glitter can reach the eye,
    else, where the eye is low, a bright sky's ahead: small sharp glints;
    shortened near and far), less a threshold texture that is 1 but at sparse
    seeds (`GL_SUBTRACT`), times 4: a glint where a seed's facet turns to the
    light. Then the bands, over it with a polygon offset and no depth writes:
    the water darker where the walls' and the hulls' reflections lie (each
    wall's and hull's footprint swept toward the eye as far as the mirror
    puts its top, the factor from the Fresnel term: multiplied in, `GL_DST_COLOR,
    GL_ZERO`, built each frame from the pack's walls and the boats'
    waterlines), and the foam (alpha blended, drifting a little): along the
    walls, the breakwater's revetment and the rocky coast (static), round the
    hulls (wider forward when they move: their bow waves), and the moving
    boats' wakes (the churned trail and the bow wave's arms at Kelvin's
    angle, along where they were);
  - the reflection: the sky (its gradient, the clouds, the sun's glow; the
    sun's disc is the sparkle's), crisp, over a thin band of the far
    skyline (the hills and the upper town, traced past 190 m from the
    basin's middle, hazed); nothing near (a reflection baked at one point
    can't put the boats and quays where the eye sees them: the bands darken
    the water there instead). As a cube map of six 256x256 faces by
    `GL_REFLECTION_MAP` with the texture matrix taking eye space to the
    world's; without cube maps (the Quadro2, or `GLBENCH_NOCUBE=1`) the
    water's is a 512x512 hemisphere map of the same (the world's directions
    as a paraboloid's), its coordinates computed per vertex from the
    reflected ray (`refl=sphere`), and the boats' paint a 256x256 sphere map
    for a camera looking north and a little down (`GL_SPHERE_MAP`), the haze
    toward its rim;
  - the sky round the eye: a dome of colours, the sun's glow, the cumulus
    (alpha blended); linear fog in the horizon's colour from 380 m to
    3,200 m.
  - Near and far models by the cell's distance (160 m): the cranes' truss
    web and the trees' full crowns near only.
- **The story** (950 frames, 38 s): in low from the sea past the
  lighthouse, the ferry ahead (0-6 s); after the ferry through the mouth,
  from its port quarter (6-12 s); a swoop across the basin, then low along the
  town's quay past the fishing boats (13-20 s); across the basin into the
  sun's glitter, over the ship's bow, up the first crane's legs and boom
  (20-27 s); over the container yard (27-33 s); back out over the
  harbour, the town above it (33-38 s). Catmull-Rom keys every 2 s, the
  ferry chase blended in. Frame 420 is the fixed frame. GHARB_UNITS=2 (the
  bumped surfaces' lightmap a second pass) adds about 2,800 triangles and 25
  draws a frame.
- **Budget** (a Radeon 7000 or Quadro2 class card on a Pentium III): about
  19,300 triangles and 152 draws a frame over the story (on cards without
  `GL_DGL_hw_tnl` a mesh is drawn in its 256-vertex spans, as here on
  OSMesa), at most about 25,600 and 212 (the ferry chase, 6-10 s: the town,
  the terminal, the ferry and the tug in one view); the T line's
  `tris_frame` the average, its note `passes`, `refl`, `draws`, `draws_max`,
  `tris_max`. `GHARB_LOG=1` logs each frame's (`HB-FRAME`, by material).
- **Tiers**: the registry's `tier` and `floor` are `dx7`: below DX7 it
  skips (`why=needs_dx7:...`) and counts 0 in the score, as
  3DMark2001's DX7 tests did. Its setup also needs `GL_ARB_texture_env_dot3`
  and `GL_ARB_texture_env_combine` (every DX7 card has them). At DX7 and up:
  cube maps where listed, else the sphere map; a third unit where offered,
  else the lightmap pass; S3TC where listed, else decoded. The DX9 tier
  draws it the same way. Without `GL_DGL_hw_tnl` (the Radeon 7000) the same
  picture, DOS-GL's CPU transforming. Test switches (never on a card's
  records): `GLBENCH_NOCUBE=1`, `GHARB_UNITS=2`, `GLBENCH_NOS3TC=1`,
  `GHARB_CLEAR=1` (at setup, over every frame of the story, each hull's plan
  at its widest, a rectangle, where the story puts it against every other
  hull's and every wall the water meets: the least clearances logged,
  `HB-CLEAR`, and how many overlap; `=2` each close call too), and
  `GHARB_CAM=ex,ey,ez,ax,ay,az` (the camera put there: for looking at things
  while building them).

Its review frames: `--story-shots 100,250,420,500,600,650,800,949`.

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
  along the benches (its ties and rails on a level bed the canyon's mesh keeps,
  a bank of fill where the bench falls away at the trestle's ends), over
  the gorge on a timber trestle (a lattice of bents and braces, a deck; over the
  river's channel, where the craft flies under it, a 32 m span with no bents, a
  Howe truss under the deck) where a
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
  blur), 382 triangles near, 99 far; banked into its turns.
- **The meshes**: the land outside the canyon is a right-triangle network
  (after Martini's) over a 2 m heightfield, its error the height's and the
  baked light's (so shadows' edges get vertices), in 128 m chunks at two levels
  of detail; the far level keeps the near one's vertices on the chunks' borders,
  so the two meet without cracks or skirts. The canyon, whose sheer walls such a
  network spends thousands of slivers on, is its own strip of cross-sections
  along its line (every 24 m near; a segment of 96 m far is its two end columns,
  which both levels share), each a knot where the profile's pieces meet and
  more where its height or light bends (and either side of the railway's bed
  where the simplified profile would leave it), and stitched by the pieces' rank across
  the canyon (within a piece, by the shorter diagonal); a segment's level goes by its distance to the canyon itself, not
  to the plateau either side. The plateau past the rims (to the canyon's first
  knot each side, its washes to 3 m) is the near level's at both levels, so
  from the desert it neither goes missing nor changes shape as the canyon's
  level does; where the far level's rim (a chord of the near level's) falls
  short of it, a skirt of rock under its edge fills the gap. The mesas are rays out from their middles the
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
  arc length, its stations along the river in order and its bank eased from
  one turn into the next): low over the desert among the cacti, its shadow
  raising dust (0-7 s); over the rim and down into the canyon (7-11 s); under the natural
  bridge, watched from the river beyond it (11-15 s); between the hoodoos
  (15-18 s); under the trestle as the train crosses, watched from the bank
  (18-22 s); past the ranch (22-26 s); a climb out over the north rim and a turn
  along it, the camera close behind and out over the canyon, looking ahead and
  down past the craft: the sunlit wall, the river far below, the mesas (27-35
  s). Frame 505 (the trestle) is the fixed frame.
- **Budget** (a Pentium II 266 with a G200: DOS-GL about 120,000 triangles a
  second): about 3,250 triangles and 41 draws a frame over the story (the
  desert about 3,220, the canyon 3,200, the climb 3,020), at most about 4,990
  and 60 draws (crossing the rim and diving, frames 160-260 average 3,930: the
  canyon and the plateau to the horizon in view at once). The T line's
  `tris_frame` is the average, its note `draws`, `draws_max`, `tris_max` and
  `passes` (always 1). `GCANY_LOG=1` logs each frame's (`GC-FRAME`: the sky,
  the land near and far, the ring, the plateau, the canyon and the mesas, the
  cut-outs, the soft things, the models).

Its review frames: `--story-shots 75,188,330,400,505,610,760,874`.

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
  `GFORS_LITE=1` takes every cheaper one (or a mask, `GFORS_LITE=0x5`). `GFORS_SKIP=mask` (a test switch, never in a scored run: the picture is
  wrong) leaves passes out to measure what each costs a card: 1 the shadow map, 2 the god rays, 4 the light
  shafts, 8 the mist banks (the T line's note says `skip=`). The T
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
