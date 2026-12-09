# GLBENCH: DOS-GL's feature tiers

`GLBENCH.EXE` is the frame of GLOS Bench, the 3DMark-like benchmark for DOS-GL
(RetroGPU's OpenGL 1.x with extensions on retro cards): one program on the
dgk kit (`~/dgk`) that runs a list of tests in sequence, each written for the
**feature tier** a card reaches, from single-texture cards to DX9-class ones.
This first step (G1) holds the runner, the tier detection, the first pieces of
the tiered renderer and three tests that prove the pipeline end to end; the
game tests per tier and the GLOS front end come later.

It shares DOSBench's core (`src/core/`): the timer (`timer.c`), the frame-time
statistics (`stats.c`), the records (`results.c`), the score (`score.c`) and
the registry (`tests.json` through `tools/registry.py`), so its records are
DOSBench's and `tools/report.py` reads them as it reads BENCHGL's
(docs/methodology.md). `BENCHG.EXE` and `BENCHGL.EXE` are unchanged.

## Running

    GLBENCH [--tests ID,...|all] [--preset default|high] [--modes WxH,...] [--secs S] [--frames N]
            [--out DIR] [--session ID] [--tier base|dx6|dx7|dx9] [--shots] [--vsync] [--list]
            [-mode WxH] [-colour 16|32] [-samples 2|4] [-stencil 8] [-novsync] [-fixed] [-test] [-noexit]
            [-shot F:NAME]

| Option | Meaning |
|---|---|
| `--tests` | as BENCHGL's: IDs, prefixes of up to 3 characters (`GB0`), groups (`smoke`, `feature`) or `all` (default) |
| `--preset` | `default`: 640x480, 16-bit colour, no multisampling, no anisotropy; `high`: 1024x768, 32-bit colour, 4 samples a pixel, 16x anisotropic filtering where the card offers it |
| `--modes`, `-mode` | the screen sizes, run one after the other (the screen is reopened for each); default the preset's |
| `-colour`, `-samples`, `-stencil` | dgk's, overriding the preset; the H line says what the screen got |
| `--secs` | seconds per timed test (default the registry's: 3 for feature tests) |
| `--frames N` | exactly N timed frames for timed tests, at most N for fixed-count ones (quick runs, the host test); the H line says `quick=1` |
| `--out` | where `RESULTS.TXT` and the saved frames go: default `C:\OUT` (`HX_OUT` if set), `out` off DOS |
| `--shots` | save each test's fixed frame as `<out>\B<ID>.PPM` (first mode only: 8.3 names) |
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
- **S** only when a scored test ran: none are scored yet.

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
- A test names the least tier it needs in the registry; on a card below it
  the test is skipped (above). The tests also check the features they use,
  and take lower paths where a feature is optional (the smoke test's second
  texture unit, vertex buffers).
- **Forcing**: `GLBENCH_TIER=dx6` (or `--tier dx6`) holds a card to a lower
  tier: every feature above it is struck off (`dx6`: programs, framebuffer
  objects, depth textures, dot3, cube maps, hardware transform; `base`: the
  second texture unit too), so the tests take the paths a card of that tier
  would and skip the rest. A tier above the card's is ignored.
- **GL_DGL_rating** (planned in DOS-GL): where the extension is listed and
  DOS-GL's `<GL/glext.h>` defines `GL_DGL_FEATURE_LEVEL`, `glGetIntegerv` of
  it gives the tier instead (the level in tenths: 91 and up dx9, 70 and up dx7,
  60 and up dx6, else base) and the H line says `rated=1`; the extensions still decide which
  features a test may use. Until then the code compiles to the extension rules.

Each card's own GL_EXTENSIONS decide; the H line's `tier` and `caps` record
what a run found (Mesa's llvmpipe on the host: `dx9`).

## The renderer (`src/glbench/r.c`)

The first pieces of the tiered renderer, which the tests draw through:

- **State cache**: texture binds and environment per unit (4 followed),
  blend (off, alpha, add, multiply), depth test and writes, culling, the
  client arrays; only changes reach GL. `r_clear` turns depth writes on
  before clearing depth (a clear honours `glDepthMask`).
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
  whole mesh is one draw. The torus (1225 vertices) becomes 6 spans.
- **Textures**: RGBA8 uploads with every mipmap level box-filtered on the CPU
  (`texutil.c`'s), bilinear (`GL_LINEAR_MIPMAP_NEAREST`) or point sampled;
  DXT1 (`GL_COMPRESSED_RGB_S3TC_DXT1_EXT`, compressed here by `rimg.c`) where
  asked and `GL_EXT_texture_compression_s3tc` is listed; anisotropic
  filtering on mipmapped textures at the preset's level, clamped to the
  card's.
- **Programs**: ARB vertex and fragment programs from text; a failure names
  the position and `GL_PROGRAM_ERROR_STRING_ARB`'s message (a `GB-PROG` line).
- **Render targets**: a colour texture (RGBA8) and a depth renderbuffer (24
  bits, else 16), after Fifth Wheel's `rt.c`; incomplete ones are refused and
  logged (`GB-RT`).
- **Camera**: perspective, look-at (`vmath.c`) and DOSBench's pixel view (the
  synthetic tests' pixel layout through the full perspective transform).

Extension functions are reached by name (`dgk_gl_proc`) only where the
extension is listed, so GLBENCH links against any DOS-GL and runs on Mesa.

## Building

GLBENCH needs RetroGPU's DOS-GL builds (`gl/build/lib/libGL.a`,
`gl/build/sdl/dos/lib/libSDL3.a`, as they are: nothing is built in RetroGPU's
tree) and dgk's checkout (`DGK`, default `~/dgk`, in `config.mk`).

    make glbench          build/dos/GLBENCH.EXE (DJGPP, dgk on SDL3, DOS-GL's libGL.a)
    make glbench-host     build/host/glbench: dgk's headless platform on OSMesa, in RetroGPU's dev container
    make glbench-test     the host test (also the last step of make tests-host)
    make glbench-loopa CARD=g400   one Loop A run: out/loopa-glbench-g400/

The host test (`tools/glbench_test.py`, in the dev container) runs every
GLBENCH test headless with `-fixed` and 6 frames: twice (well-formed H and T
records, every test ok, the same frame CRCs and saved frames both times),
held to DX6 (the DX9 test skipped with `why=needs_dx9:...`, the others drawn
as before), held to the base tier (the smoke test on one texture unit) and in
two modes in one run. `tests/unit/test_glb.c` checks the 256-vertex spans,
the DXT1 encoder and the procedural images.

## The registry

GLBENCH's tests are rows of `src/core/tests.json` with `"prog": "glbench"`
(groups too) and a `tier`. `tools/registry.py gen OUT --prog glbench` writes
GLBENCH's header (`build/gen/glbench/registry.h`, with `DB_TIER` rows); the
default header (BENCHG, BENCHGL, DBMENU) holds the other rows only, as
before. `registry.py list SEL --prog glbench` lists a selection. A test's code
is a `test_impl` (`src/core/reg.h`, shared with BENCHG and BENCHGL) in
`src/glbench/t_*.c`.
