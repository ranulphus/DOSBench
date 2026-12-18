# Building and running

## Building

DOSBench builds against sibling checkouts of MGA-Glide (the Glide loader,
the test shim and the shared HAL, the Loop A and bench harnesses) and DOS-GL
(`libGL.a`), each on its main as it is, with no pins (`config.mk` has the
paths; override them in `config.local.mk`).

```
make                      # build/dos/BENCHG.EXE, BENCHGL.EXE, DBMENU.EXE
make tests-host           # host unit tests
make data                 # fetch the sources, convert build/data/*.DBS (tools/assets.py)
make scene-stats          # replay every level, model and scene test on the host
```

`make scene-stats` (`tools/scene_stats.py`) draws every frame of each scene
test through a stub backend (`tests/host/rb_stub.c`) three times, forward,
reversed and shuffled, and fails unless the frames match. It prints what a
scene asks of a card per frame (triangles, draw calls, texture binds, pixels
filled in screens, of which blended), the numbers scene budgets are set
from: 86Box's speed says nothing about a real card's. `--save FILE` and
`--against FILE` keep and compare the frames' hashes across a change that
must not alter any frame.

`make` first builds what it needs in RetroGPU's checkout (`RETROGPU`,
default `~/RetroGPU`): the generated Glide table, the HAL library,
`GLIDE2X.OVL` and the DOS helpers at its root, DOS-GL's `libGL.a` in its
`gl/`. The toolchains are RetroGPU's (`make setup-ow setup-djgpp` there).

## The programs

```
BENCHGL [options]                   OpenGL on DOS-GL (DJGPP; needs CWSDPMI.EXE)
BENCHG  [options] --glide=PATH      Glide via an OVL (DOS/4GW; needs DOS4GW.EXE)

  --tests LIST        IDs, prefixes, groups or all (default)
  --tests-from FILE   the same, read from a file (names separated by commas or lines)
  --args FILE         more arguments from a file (DOS command lines are short)
  --modes WxH,...|all screen modes (default 640x480); all = 320x200, 320x240, 400x300, 512x384,
                      640x480, 640x512, 800x600, 1024x768, 1280x1024, 1600x1200, where a mode
                      the card cannot show is skipped (HX-STAT skip), not failed. Sizes the
                      BIOS lacks are drawn at their size and scaled (or, with DGL_ZOOM=1 /
                      MGAGLIDE zoom=1, zoomed) into a larger BIOS mode; the H line records
                      display=WxH fit=native|zoom|integer|fill|aspect. Glide has no 640x512:
                      run it with SET MGAGLIDE=res=640x512 and --modes 640x480
  --secs S            seconds per timed test (default: 3 per feature phase, 5 per model)
  --captions S        hold each title card or caption S seconds (default 1; 0: none)
  --session ID        written on the H lines (the menu: one id per run of the menu's selection)
  --submit arrays|lists|immediate   OpenGL static geometry path (default arrays)
  --vsync             sync swaps to the retrace
  --shots             save one frame per test as <out>\<tag><ID>.PPM, in one mode:
                      640x480 when it is among --modes (every card and the Voodoo
                      have it, so the image checks compare like with like), else the first
  --shot-frames F,..  also save these frames (camera paths: along the path), same mode
  --frames N          camera paths: only N frames, from --start F (default 0): a stretch of
                      each path for quick comparisons of builds (not a score: the scenes'
                      fixed frame counts are what the scores and results compare)
  --data DIR          scene files (default C:\DOSBENCH\DATA)
  --out DIR           results and frames (default C:\OUT)
  --tag C             image-name prefix (default G or L)
  --quick             a few frames per test (Loop A)
  --list              list the tests
```

Results go to `<out>\RESULTS.TXT` (docs/methodology.md) and COM1. The last
card of each mode shows the DOSBench score, or why there is none.

## The menu

Install into one directory (for example `C:\DOSBENCH`): `BENCHG.EXE`,
`BENCHGL.EXE`, `DBMENU.EXE`, `dos/DOSBENCH.BAT`, `GLIDE2X.OVL` (MGA-Glide's,
or 3dfx's on a Voodoo), `CWSDPMI.EXE`, `DOS4GW.EXE` (or have them on PATH)
and `build/data/*` as `DATA\`. Then `DOSBENCH`:

- choose the APIs, modes, vsync, the OpenGL submission path, seconds per
  test, frame saving and the tests: a preset (Space on the Tests row: Full,
  the scenes, models and feature tests; Scenes only, the scored part, a good
  demonstration; Features only), or test by test under their groups and
  suites (Space toggles a test, or everything under a heading; A all, N
  none; any change makes the selection Custom). Full is the default; the
  choice is kept in `DBMENU.CFG`;
- R runs them: the menu writes `TESTS.LST` and `RUNSEL.BAT` and exits, the
  batch file runs each program on its own (all with one `--session` id),
  then shows the results screen for that run and returns to the menu;
- V shows the results screen for everything in `OUT\RESULTS.TXT`: the
  latest figures per test, mode and program.

The results screen starts with the score card (the DOSBench score per mode
and program, or `incomplete` with the missing scenes), then every test in
run order under its group or suite: the test's figure (Mpix/s, Ktris/s,
Mtex/s) or, for frame-rate tests, `average/1% low` fps. After a run it is
also written to `OUT\SUMMARY.TXT`. `DBMENU --results [--session ID]` shows
it without the menu; `DBMENU --dump FILE [--session ID]` writes it as text
without touching the screen (Loop A).

## A machine to try it by hand

```
python3 tools/run.py winvm --card g450      # dist/dosbench-g450-vm.zip
python3 tools/run.py winvm --card g450 --games   # dist/dosbench-g450-games-vm.zip
```

A ready-to-boot 86Box machine (Loop A's: Pentium II 350, the emulated card
plus a Voodoo Graphics, Sound Blaster 16, FreeDOS) with DOSBench and its
menu in `C:\DOSBENCH`, DOS-GL's demos in `C:\DOSGL` and ClassiCube in
`C:\CC`; its `README.txt` lists them. It needs RetroGPU's patched 86Box:
on Linux the one `make 86box` builds, on Windows the one RetroGPU's
Windows kit builds (`tools/86box/mkwinkit.sh`, then `build-windows.sh` in
MSYS2). The zip holds the converted scenes, including the Stanford scans:
keep it to yourself.

`--games` also installs GTA and Screamer Rally from the platform's local game
fixtures into `C:\GAMES`, with launchers: `GTA` and `SR` run them on
MGA-Glide on the Matrox card, `GTA 3DFX` and `SR 3DFX` on 3dfx's runtime on
the Voodoo. That zip holds retail games: it is only for their owner's
machine.

## Loop A (86Box): correctness

```
python3 tools/run.py loopa --card g450                 # all tests, --quick
python3 tools/run.py loopa --card g450,g400,g200       # OpenGL frames compared across cards too
python3 tools/run.py loopa --card g450 --tests level
python3 tools/run.py compare out/loopa/g450 out/loopa/g200
```

One VM per card (the emulated Matrox card and an emulated Voodoo Graphics)
runs, in one job: BENCHGL (tag L), BENCHG on MGA-Glide's OVL (tag G) and, on
the first card, BENCHG on 3dfx's OVL on the Voodoo (tag V; `REF_OVL`,
default the GTA fixture in `~/.cache/mga-glide/fixtures/ovl/`). Then the
frame checks, with RetroGPU's `tools/imgcmp.py` (tolerances in
`tools/checks.json`):

| Check | Gates |
|---|---|
| Glide on MGA-Glide against Glide on the Voodoo, same test | yes |
| OpenGL on each card against the first card | yes |
| Glide on each card against the first card | yes |
| OpenGL against Glide | no (advisory: the APIs rasterise differently) |

`checks.json`'s `cards` section relaxes single tests on one card, for what
that card cannot draw the same way: on the G100, S1BLND (stipple blending)
is compared through a 4x4 box filter and L1LQ2P and G1ARNA (passes that
multiply by the destination) are advisory. A game scene saves one frame, its
GHDR capture frame, chosen by its generator away from thick smoke and fire:
blended particles are where a Voodoo's dithered 16-bit blending and a
Matrox card's rightly differ. `--shot-frames F,...` saves more frames of
camera-path tests for a review (they are compared too).

After the programs, the job checks the records: per program and mode, one T
line for every selected test (Glide's say skip for the OpenGL-only ones), an
S line when a scored scene was selected, with a score when every scene ran.
It then runs `DBMENU --dump` for the job's session and checks that the
results screen shows the same scores and figures that `tools/report.py`
reads from `RESULTS.TXT`. Either failing fails the run.

Output: `out/loopa/<card>/` (`serial.log`, `files/RESULTS.TXT`,
`files/SUMMARY.TXT`, `*.png`, `diff/`, `programs.json`, `checks.json`).

The game tests (`docs/tests.md`, group `game`) need DOS-GL's Quake and
Half-Life builds (`make quake`, `make halflife` in DOS-GL) and the game
fixtures (DOS-Ports' `tools/quake/fixtures.py`; Quake 2's demos are id's own,
in its `pak0.pak`; `tools/halflife/fixtures.py` and
`DEMO=hlbench1 MAP=c0a0` / `DEMO=hlbench2 MAP=c1a2 tools/halflife/run.sh
record` for the Half-Life demos). Half-Life runs on a 128 MB PC. The
PrBoom-plus tests (`PBD*`) need DOS-Ports' doom build (`make doom`) and the
owner's IWADs (`tools/doom/fixtures.py`); the IWADs' own demos play, so
nothing is recorded.

```
python3 tools/run.py games --card g450                  # every game test
python3 tools/run.py games --card g450,g400,g200 --tests Q1D1,Q2D1
python3 tools/run.py games --card g450,g400,g200 --tests HLD1,HLD2
python3 tools/run.py games --card g450,g400,g200 --tests PBD1,PBD1S,PBD2,PBD2S
```

The game jobs' `RESULTS.TXT` go into the report with `tools/report.py ingest
out/games/<card>/<game> --source loopa --pc games-<card>`.

One job per card and game (the game's data on D:), running its timedemos in
turn; then each frame against the first card, and the 8-bit and
multitexture variants against their plain runs. Output:
`out/games/<card>/<game>/`; `tools/report.py ingest` takes these
directories like Loop A's.

## The bench (Loop B): numbers

Bench PCs are provisioned as in RetroGPU's `docs/bench.md`. Once per PC,
copy the scenes over, then queue jobs:

```
python3 tools/run.py bench --pc bench-g450 --install-data
python3 tools/run.py bench --pc bench-g450                       # all tests, 640x480
python3 tools/run.py bench --pc bench-g450 --modes 640x480,800x600 --submit lists
python3 tools/report.py ingest ~/RetroGPU/out/bench/bench-g450/<job> --pc bench-g450
```

A job runs BENCHGL then BENCHG (on the job's `GLIDE2X.OVL`) and uploads
`C:\OUT`. The virtual bench PC is the dry run:

```
cd ~/RetroGPU && MGA_DOCKER_NETWORK=host tools/dev python3 tools/bench/vpc.py start g450 &
python3 tools/run.py bench --pc vbench-g450 --install-data
python3 tools/run.py bench --pc vbench-g450 --tests basic,S1 --secs 1
cd ~/RetroGPU && python3 tools/bench/vpc.py stop g450
```

## Profiling sessions: many cards, one PC at a time

A session runs a matrix of jobs on one bench PC, one job at a time,
through RetroGPU's `tools/bench/run.py` (Duke Nukem 3D through DOS-GL's
`tools/duke3d/bench.sh`), and stores each job's figures as records keyed by
card. It is how the cards are profiled: which games are CPU-bound or
GPU-bound on which card, and the figures the ratings come from.

```
python3 tools/run.py provision --pc p4cuda --check      # the PC's game data: what is there, what is missing
python3 tools/run.py provision --pc p4cuda              # ... and DOSBench's scenes copied over when missing
python3 tools/run.py session p4cuda-7600gt.json --dry-run
python3 tools/run.py session p4cuda-7600gt.json
python3 tools/run.py session p4cuda-7600gt.json --from 7 --session 20261210-091500   # go on after a stop
python3 tools/run.py session p4cuda-7600gt.json --only glquake,duke
python3 tools/run.py session fleet/cards/savage4.json --step 1-7     # only the jobs of the matrix's steps 1-7
python3 tools/run.py provision --pc tualatin --matrix fleet/cards/savage4.json --check   # only that matrix's games
```

The fleet session (every PCI/AGP card in the Tualatin in turn) has a matrix
per card, `fleet/cards/<card>.json`, and a script per visit,
`fleet/visit.sh` (docs/fleet.md).

The matrix, one per PC and card:

```
{"pc": "p4cuda", "card": "GeForce 7600 GT", "note": "first pass",
 "env": {"DGL_TNL": "1"},
 "jobs": [{"test": "cpurate"},
          {"test": "benchgl", "modes": ["640x480", "1024x768"], "bpp": [16, 32]},
          {"test": "glquake", "res": ["640x480", "800x600", "1024x768"]},
          {"test": "quake2", "res": ["640x480", "1024x768"]},
          {"test": "fw1", "res": ["640x480", "1024x768"]},
          {"test": "fw1h", "res": ["640x480", "1024x768"], "bpp": [16, 32]},
          {"test": "fw3h", "res": "640x480"},
          {"test": "prboom", "res": ["640x480", "1024x768"]},
          {"test": "duke", "res": ["640x480", "1024x768"], "demos": [1]}]}
```

- `pc`: a PC in RetroGPU's `tools/bench/bench.toml` or `bench.local.toml`.
  The game tests need its `games` folder; its `drive` and `base` place
  `TEST` and `OUT`, and the commands follow them.
- `card` (optional): the card's name for every record. Without it, the
  batch's first BENCHGL H line names it (so put a `benchgl` job early);
  without one, any program's H line, else `bench.toml`'s `card`.
- `note` (optional): kept on every record.
- `env`: the DOS environment of every job, over the defaults `DGL_STATS=1`
  (a DGL-STAT line a second) and `DGL_VSYNC=0`. A job's own `env` goes over
  both.
- `data` (optional): BENCHGL's scenes on the PC. The default is
  `C:\DOSBENCH\DATA` where `TEST` and `OUT` are C:'s own, else
  `<TEST>\DBDATA`; give it where `C:\DOSBENCH` isn't ours (the P3).
- `game_dirs` (optional): a game's folder where it isn't in the PC's games
  folder, by the folder's name (`{"QUAKE": "C:\\TEST\\QUAKE"}`: the Tualatin's
  Quake). The PC's own can be in RetroGPU's `bench.local.toml` as a table,
  `[pc.tualatin.game_dirs]`; the matrix's go first.
- `spec`, `class` (optional): the card's entry in `tools/specs.json`, and
  the conformance class RetroGPU's runners must find for the PC (its
  `bench.local.toml` card): a conformance job is refused (SETUP, the session
  stops) when the PC says another.
- `jobs`, each a `test` and its settings:

| test | runs | settings (defaults) |
|---|---|---|
| `cpurate` | `CPURATE.EXE > C:\OUT\CPURATE.TXT`: the CPU measure | none |
| `benchgl` | `BENCHGL.EXE`, every mode in one run | `modes` (640x480), `bpp`, `tests` (all), `secs` (5), `submit` |
| `glquake` | GLQuake `+timedemo demo1` from `<games>\QUAKE` (`-tdresult`, `-dosbench Q1D1`) | `res`, `bpp` |
| `quake2` | Quake 2 demo1 from `<games>\QUAKE2` after DOSLFN, GAMEX86.DXE copied into BASEQ2 (`td_dbtest Q2D1`) | `res`: a size of its `gl_mode` table, `bpp` |
| `fw1`, `fw1h` | Fifth Wheel's FW1 (FW1H: `-detail high -zoom 2`) from `TEST` | `res`, `bpp` (`-colour`) |
| `fw3`, `fw3h` | Fifth Wheel's FW3, the mission's highlights (`-job 6:0:0 -autojob -highlights`; FW3H: `-detail high`) from `TEST`: three records each (`FW3-couple`, `FW3-town`, `FW3-dock`), the job ok when all three come | `res`, `bpp` (`-colour`) |
| `prboom` | PrBoom-plus `-timedemo demo1` on DOOM2.WAD from `<games>\DOOM2` (`-dosbench PBD1`) | `res`, `bpp` |
| `duke` | `bench.sh PC DEMO` with `VIDMODE=gl` (records DK1, DK2, DK3) | `res`, `bpp` (`BPP`), `demos` ([1]), `label` |
| `prboom` with `vidmode` 8 | the same demo on the software renderer (`-vidmode 8`, record `PBD1S`): the CPU-only control | `res` |
| `glbench` | GLOS Bench, `GLBENCH.EXE @GLB.RSP` from `TEST` with its content (GTOWN, GHARB, GCANY and, where built, GFORS) beside it, `-test` (its HX lines): records as BENCHGL's | `preset` (default; or a list: default, high), `tests` (all), `secs`, `res` (the preset's otherwise) |
| `halflife` | Half-Life `+timedemo DEMO` from `<games>\HL` (`XASH3D_BASEDIR` there), after DOSLFN, EXTRAS.PK3 and the demo copied into `VALVE` (`td_dbtest HLD1`, HLD2) | `res`, `bpp`, `demos` (hlbench1) |
| `echb` | Echoes of the Void's official benchmark: its three scenes (`-bench space|fly|walk`, `-fixed -rows 12`) at a preset, one job (records `ECHB-SPACE-L` ...) | `presets` (low, medium, high; ultra), `scenes`, `res`, `bpp` |
| `replay` | RetroGPU's GLPLAY with a Glide trace (GTA's, Screamer Rally's) through `GLIDE2X.OVL`: the frames named checked against the emulated Voodoo's (RetroGPU's `out/replay/regress-GAME-CARD/ref`, 40 levels and 5%), record `RPL-GTA`; with `speed`, no frames, `--novsync`, the whole trace timed (`RPL-GTA-T`, fps) | `games` (gta, sr), `frames`, `speed`, `ovl` (`prof`: the MGL-PROF runtime), `refs` |
| `glide-game` | a retail Glide game from the PC's games folder (run.py `--game`, the job's OVL swapped in and put back): for someone watching | `game` (sr), `exit_after` (frames) |
| `glide-conform` | RetroGPU's `glide/tools/conform/run.py check --bench PC`: one record (`GLIDE-CONFORM`: tests, passed, failed, worst fraction), its summary kept | `tests`, `opts` (MGA_OPTS) |
| `gl-conform` | RetroGPU's `gl/tools/conform/run.py --bench PC` (its references made in the dev container first); at 32 bits `--pre "SET CT_BPP=32"`, and t33 and t45 must have run: one record (`GL-CONFORM`, `GL-CONFORM-32`) | `bpp` (16; a list), `tests`, `env` (each a `--pre SET`), `sysvm`, `in_machine` (each test in a GLOS machine: the runner's `--in-machine`) |
| `probe` | a RetroGPU (or GLOS) DOS program through run.py `--exe`: its HX-TEST verdicts, the clock readers' lines (DPROBE-CLK ... in MHz: `core_mhz`, `mem_mhz`, `pixel_mhz`, the rest under `clk`), VBELIST's counts (`vbe`), its own lines; `keep` files archived (ROMDUMP's `VIDEOROM.BIN`: below) | `exe` (or `exes`), `args`, `sysvm`, `direct`, `mtrr` (`lfb`: between `glos mtrr lfb on` and `off`), `keep`, `label` |
| `glos` | one of GLOS's read-only commands over SSH (`glos ver`, `glos pci`, `glos mtrr`, `glos temp`, ...): its output kept beside the job's log, record `GLOS-PCI` ... (`glos ver`'s: `kernel`) | `cmd` (or `cmds`) |

`res` (or `modes`) and `bpp` take one value or a list, and each game runs
once per resolution and colour depth (16 by default); BENCHGL runs once per
colour depth with all its modes. `bpp` 32 sets `DGL_COLOR_BITS=32`, or the
game's own switch where it has one (Fifth Wheel's `-colour`, Duke's `BPP`).
Fifth Wheel's jobs also set `SDL_AUDIO_DRIVER=dummy` and `DGK_SERIAL=1`
(dgk's log on serial too: its FW-BENCH and FW-STAT lines in the job's log;
the timings measured the same with it), unless `env` says otherwise.
Any job also takes `extra` (more arguments for the program), `env`,
`timeout` and `idle` (seconds: run.py's own), `step` (a number: `--step`
runs only some steps' jobs), `label` (a name for a variant: in the job's
name and record), `optional` (skipped, not refused, when a file it needs
isn't built) and `bins` (a file's other build: `{"QDOSDGL.EXE":
"$FLEET_PROF/QDOSDGL.EXE"}`, a PROF=1 build). Probes, glos commands and the
conformance runs get the job's `env` alone (not the defaults or the
matrix's); a live Glide game's idle limit is its time-out (it logs nothing a
frame). Commands too long for DOS's
126 characters go in response files (`@FILE`) sent with the job. The
programs come from DOSBench's `build/dos`, DOS-GL's `gl/build` (`quake/`,
`doom/`, `duke3d/` or `DUKE_BUILD`), Fifth Wheel's `build/` and, for
CPURATE, `--cpurate`, `$CPURATE` or DOS-GL's `gl/build/exe`. `--dry-run`
prints the numbered jobs with each command and response file and runs
nothing.

A session stops at the first job whose status is CRASH, NOT-PICKED-UP (or
NO-JOB), HANG or TIMEOUT, or whose log says `DGL-FAULT`, `why=fault` or
`GLOS-NDOS fault`, at a job refused before it ran (SETUP), at a conformance
run one of whose tests did, and at a glos command nothing answered; it says
how to go on (`--from N --session ID`). A game's
commands end with `SERSAY HX-DONE 0`, so a game is judged by its result
having arrived; BENCHGL by its own HX-DONE.

Each job's figures become records: BENCHGL's and the games' own T lines,
and as records of their own GLQuake's `TD.TXT` (where `-dosbench` wrote
none; else its fps goes on that record as `td_fps`), Duke's `DUKE-TIMED`
(DK1-DK3) and CPURATE's line (test `CPURATE`, `rating`). Each gets `pc`,
`card` (the program's own H-line card, where it differs, as `card_h`),
`mode`, `bpp`, `wc` (`on` or `none`, from DGL-WC; `?` without the line),
`drain_ms` and `stat_fps` (the means of the run's DGL-STAT lines, its first
two seconds left out; for BENCHGL each mode's own), `env`, `build` (the
binary's sha256, 12 digits; the program's own build id stays as
`prog_build`), `session` and `job` (the job's directory under RetroGPU's
`out/bench`, which is not copied); `placement`, where GLOS ran the program
(`system`: its system VM, from GLOS-SESSION or GLOS-DPMI lines; `machine`:
an NDOS machine, from GLOS-NDOS start or port lines; `direct`; `?` when the
log says neither), `kernel` (`glos ver` just before the job), `rgpu` and
`glosbench` (the two checkouts' commits, `-dirty` when they differ), and the
matrix's `spec` and `class` and the job's `step` and `label`. Glide's
`MGL-WC` line counts as DOS-GL's DGL-WC. A probe's `keep` file is copied to
`$FLEET_ROMS` (default `~/bench-archive/fleet-roms`) as
`<card>-<sha256's first 8>.bin` with a `.json` beside it (the card, PC,
session, sha256, size and the BIOS's own words), named in the record
(`rom_sha256`, `rom_file`, `rom_strings`). Files run.py copies into a job's
directory that are big and the session's own (GLBENCH's content, a replay's
trace) are deleted from it after the job (the root disk is shared). They are appended to
`results/<pc>.jsonl` (`--results DIR` elsewhere), with `report.py ingest`'s
duplicate check. An emulated PC's (`vbench-*`) go to
`results/loopa-<pc>.jsonl`, never beside real cards'. Each job's log and
the session's `session.json` (the matrix, each job's status and directory)
are in `out/sessions/<pc>-<session>/`.

`provision` lists, with a DIR job, the files the game tests read from the
PC's games folder (or the folder `game_dirs` names): `QUAKE\ID1\PAK0.PAK`,
`QUAKE2\BASEQ2\PAK0.PAK`, `DOOM2\DOOM2.WAD`, `DUKE3D\DUKE3D.GRP`,
`HL\VALVE\PAK0.PAK`, and for the live Glide games `GTA\GTADOS\COMPFX.EXE`
and `SR\STRT3FX.EXE`; with `--matrix`, only the games that matrix runs. They are commercial data: no job
copies them; what is missing is printed for the owner to put there. Without
`--check` it also copies DOSBench's scenes (free) to where BENCHGL reads
them.

## Reports

```
python3 tools/report.py table                       # text tables of results/*.jsonl
python3 tools/report.py html                        # out/report.html
python3 tools/report.py table --include-loopa       # with Loop A records (emulator timings)
python3 tools/report.py cards [--pc p4cuda]         # tests and modes against cards
python3 tools/report.py bound [--pc p4cuda]         # CPU- or GPU-bound, per card and game
python3 tools/report.py specs                       # measured fill against the cards' published peaks
python3 tools/report.py clocks [--pc tualatin]      # the clock readers' figures against the cards' specs
```

A column is a PC, the card in it, the API (and 32-bit colour where a
session ran it) and the runtime. `cards` shows one row per test and mode
and one column per card (`card @ pc` when several PCs are shown): each
test's figure, fps for the games and CPURATE's rating. `bound` gives, per
card and game, the fps at each resolution, fps(highest)/fps(lowest), the
share of the time the CPU waited for the card at the highest resolution,
and CPU, GPU or MIXED (docs/methodology.md). `specs` compares each card's
best S1TEXP (textured fill) with its peak in `tools/specs.json` (published
clocks and units, a source for each, `uncertain` where not sure) and flags
cards more than 25% below the median ratio. `clocks` shows each card's
newest clock-reader figures (a session's probes: the engine's, the memory's
and the pixel clock) beside its entry's `core_mhz` and `mem_mhz_eff`, and
flags a clock below 97% of it (the memory's against twice its clock where
the entry's `mem_ddr` says DDR; where the entry doesn't say, only when it is
below both, marked "SDR or DDR?").

`results/<pc>.jsonl` holds the bench records (committed); Loop A records
(`results/loopa-*.jsonl`) are not committed, and are marked `(emulator)`
when included. Both start with the score card: the latest DOSBench score per
mode and target, or `incomplete` and the missing scenes. The page then
compares every target (PC, API, runtime or library) per test: tables, bars,
runs over time, and the derived state-change cost. The real games' timedemos
come last, under "Real games (not in the score)".
