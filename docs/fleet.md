# The fleet session: every PCI/AGP card in the Tualatin

The plan (2026-12-14, the owner): every PCI and AGP card visits bench E, the
Tualatin (Pentium III-S 1133, i815, native GLOS), in turn; each visit gives
the card's figures beside the others' (GLOS Bench and the games) and checks
everything on the card while it is in (its ROM and clocks, its health, its
write-combining, both conformance suites, the replays, its owed items).
This note is F0, the host-side preparation: what is ready and what a visit
runs. Results go to `results/tualatin.jsonl`; the cards' pages to
RetroGPU's `docs/fleet-2026-12.md`.

## What is ready (F0, 2026-12-17)

- **The session runner's kinds** (`tools/session.py`, docs/running.md):
  `glbench` (GLOS Bench, `--preset default|high`), `echb` (Echoes' official
  benchmark, three scenes a preset), `halflife`, `prboom` with `vidmode` 8
  (the CPU-only control), `replay` (GTA's and Screamer Rally's Glide traces:
  their frames against the emulated Voodoo's, or their speed), `glide-game`
  (a live game, watched), `glide-conform` and `gl-conform` (RetroGPU's own
  runners, one record each), `probe` (RetroGPU's and GLOS's DOS probes: the
  clock lines decoded, the ROM archived, write-combining with and without
  `glos mtrr lfb`), `glos` (`glos ver`, `glos pci` and the other read-only
  commands). `--step` runs a matrix's steps; `game_dirs` places a game
  outside the games folder (the Tualatin's Quake in `C:\TEST\QUAKE`);
  `provision --matrix` checks only that matrix's games.
- **Every record** carries the card, the PC, the kernel (`glos ver` before
  the job), the write-combining state (DGL-WC or MGL-WC), the build (the
  binary's hash) and RetroGPU's and GLOSBench's commits, and `placement`:
  where GLOS ran the program (system VM, machine or direct, from its
  GLOS-SESSION, GLOS-DPMI and GLOS-NDOS lines).
- **`tools/specs.json`**: the Permedia 2, the SiS 6326, the Trio3D and the
  TNT2 M64 added (`mem_ddr: false` on these four); `report.py clocks` sets
  each card's read clocks against its entry.
- **One matrix per card**, `fleet/cards/<card>.json`, made by
  `fleet/cards.py` from one table (the plan's order, each card's class,
  family, bus, colour depths, hazards and owed items); `make tests-host`
  checks the files match it. `fleet/cards.py --list` gives the order.
- **One script per visit**, `fleet/visit.sh CARD`: the checks, then steps
  1-7 unattended, step 8 with the owner, step 9; it stops where the session
  stops (the first CRASH, NO-JOB or HANG, a fault, a refused job).
- **RetroGPU** (branch `fleetf0`): clock readers for the four families that
  had none or only raw PLLs (VPROBE-CLK, SPROBE-CLK, RPROBE-CLK, DPROBE-CLK:
  RetroGPU's docs/fleet-2026-12.md), and `make fleet-exes`, every DOS program
  a visit sends.

## What a visit runs

`fleet/visit.sh CARD` (`--dry-run` lists every job's command and runs
nothing; `--session ID --from-step N` goes on after a stop). First it checks
that RetroGPU's `bench.local.toml` names the card's conformance class for
the Tualatin, that everything the matrix sends is built, that no other
run.py job is on the PC and that GLOS answers; it prints the card's hazards,
its owed items and the owner's watch list. Then, every probe in GLOS's
system VM (run.py `--sysvm`):

| Step | Jobs |
|---|---|
| 1 identity | `glos ver`, `glos pci`, ROMDUMP (the ROM kept in `~/bench-archive/fleet-roms/` by its hash, with the BIOS's own words), VBELIST (GLOS's: how many modes at each depth; optional until GLOS's build has it) |
| 2 clocks | the family's probe and clock reader: PM2PROBE, SPROBE, NPROBE, DPROBE, RPROBE, SISPROBE, VPROBE `--list-only`, CLKINFO (the Matrox cards) |
| 3 health | the family's 2D and first-triangle probes (PM2TWOD/PM2TRI0, STWOD/STRI0, NTWOD/DCEL0 or NTRI0, DTWOD/DTRI0, RTWOD/RTRI0, SISTWOD/SISTRI0, VTWOD/VTRI, TWODTEST/WARPTRI), RGDEV |
| 4 WC | the family's check (PM2FILL, SPERF `only=vram`, DWC, SISWC, VWC) as GLOS leaves the range, then with `glos mtrr lfb on` (put back after); none on the NVIDIA, Rage and Matrox cards: DOS-GL's DGL-WC line says |
| 5 correctness | DOS-GL's conformance at 16 bits and, where the card has it, 32, each test in a GLOS machine (`in_machine`: the runner's `--in-machine`); Glide's; the GTA and Screamer Rally replays' frames |
| 6 batch | GLBENCH default (and high where 32-bit; twice the limit on the slow cards); GLQuake demo1 at 320x240, 640x480, 1024x768; Quake 2 demo1; FW1, FW1H; Duke demo 1 (Polymost); ECHB Low, Medium, High; PrBoom-plus GL; Half-Life hlbench1; the replays' speed; a GLQuake pass on a PROF=1 build when `FLEET_PROF` names one. The first card (and the drift repeat) also CPURATE and PrBoom-plus's software renderer. DGL_STATS=1, vsync off |
| 7 owed | the card's own jobs from the plan's table (the 7500 LE without T&L and without WC, the G450's and G400's AGP 1x and 2x, the G550's Glide t07/t08/t12, the TNT's t11/t35 with DGL_TNT2_GUARD=1, the Permedia 2's replays on the MGL-PROF runtime, ...); the rest are notes in its matrix |
| 8 watched | the family's flip and cursor tests, Screamer Rally live (3,000 frames), GLQuake with vsync on; GLOS's desktop by eye |
| 9 settle | the clock reader and the 2D probe again: the card as it was found |

About 2-3 hours a card unattended. At the end, `report.py clocks` and
`cards` for the Tualatin. The drift repeat: the Permedia 2's visit again
after the last card (a new session).

## Builds before the first visit

- RetroGPU (after `fleetf0`'s merge): `make fleet-exes`, `make -C gl lib
  conform-dos cpurate`, `make runtime-prof` (the MGL-PROF OVL, optional),
  and DOS-GL's conformance references (`make -C gl conform-bench`'s
  `--refs` step, in the dev container).
- GLOSBench: `make glbench` (GLBENCH.EXE and its content).
- DOS-Ports: `make quake halflife doom`, Duke's `tools/duke3d/build.sh
  --host`; Fifth Wheel's and Echoes' DOS builds; GLOS's
  `build/dj/VBELIST.EXE` (optional).
- RetroGPU's `bench.local.toml`: `[pc.tualatin] card` = the visiting card's
  class (the matrix's `class`) at each swap.

## Needs a card in hand (not done in F0)

- Each new reader checked once on a card in place before a session relies
  on it: VPROBE-CLK on the 486's ViRGE/DX now (bench C), SPROBE-CLK at the
  Savage4's visit, RPROBE-CLK and DPROBE-CLK at the Rage 128's and the
  Radeons' (reads only: the PLL index is put back, the S3 keys too).
- The Tualatin's game data (the owner's, bench PCs only): Quake 2, PrBoom's
  WAD, Half-Life, the GTA fixture beside Quake, Duke and SR, read back after
  upload; `provision --pc tualatin --matrix fleet/cards/<card>.json --check`
  lists what is there.
- Every kind's first real run (the selftest covers their commands and
  parsers, not a PC).
