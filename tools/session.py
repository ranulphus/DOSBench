#!/usr/bin/env python3
"""DOSBench profiling sessions: a matrix of jobs for one bench PC, run one at a time.

  run.py session MATRIX.json [--dry-run] [--only TEST,...] [--step N[-M],...] [--from N] [--session ID]
                             [--results DIR] [--cpurate EXE] [--verbose]
  run.py provision --pc PC [--matrix MATRIX.json] [--check] [--dry-run]
  session.py selftest        (make tests-host)

A session expands its matrix (docs/running.md) into jobs, numbered as --dry-run lists them, and runs each
through RetroGPU's tools/bench/run.py (Duke Nukem 3D through DOS-Ports' tools/duke3d/bench.sh), one at a time. It
stops at the first job that crashed, hung, timed out or was never picked up, or whose log shows a fault (a fault
can leave a PC unfit for the next job: bench A went down after a run of them, 2026-12-09). Each job's output
becomes DOSBench records: BENCHGL's and the games' own T lines, and GLQuake's TD.TXT, Duke's DUKE-TIMED and
CPURATE's line as records of their own; each gets the card, mode, colour depth, write-combining (DGL-WC), the
CPU's wait for the card and DOS-GL's frame rate (DGL-STAT), the environment, the binary's hash and the session.
They go to results/<pc>.jsonl, an emulated PC's (vbench-*) to results/loopa-<pc>.jsonl, never beside real cards'.
The jobs' directories stay where run.py put them, named in each record (`job`) and in
out/sessions/<pc>-<session>/session.json with each job's log.

The fleet session's kinds (docs/fleet.md: every PCI/AGP card in the Tualatin in turn) go beyond the timed programs:
GLBENCH (GLOS Bench), Echoes' ECHB, Half-Life, the Glide replays (their frames against the emulated Voodoo's, or
their speed) and a live Glide game through run.py; Glide's and DOS-GL's conformance through RetroGPU's own runners
(one record each, the summary kept); RetroGPU's probes (the clock readers' lines decoded, the ROM archived, the
write-combining check with and without `glos mtrr lfb`); and GLOS's read-only commands over SSH (glos ver, glos
pci). Every record also says where GLOS ran the program (placement: system, machine or direct, from GLOS-SESSION,
GLOS-DPMI and GLOS-NDOS lines), the kernel (glos ver before each job), the PC's write-combining, and the RetroGPU
and GLOSBench commits.

provision checks a PC's games folder for the commercial data the game tests need (a job never copies it: the
owner puts it there) and, without --check, installs DOSBench's scenes where a session's BENCHGL reads them. A game
can live outside the games folder: the matrix's or the PC's `game_dirs` (QUAKE = 'C:\\TEST\\QUAKE' on the Tualatin).
"""
import glob
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import time
import tomllib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import report  # noqa: E402

KINDS = ("cpurate", "benchgl", "glbench", "glquake", "quake2", "halflife", "fw1", "fw1h", "fw3", "fw3h", "prboom",
         "duke", "echb", "replay", "glide-game", "glide-conform", "gl-conform", "probe", "glos")
TIDS = {"glquake": "Q1D1", "quake2": "Q2D1", "fw1": "FW1", "fw1h": "FW1H", "fw3": "FW3", "fw3h": "FW3H",
        "prboom": "PBD1", "halflife": "HLD1"}
MAIN = {"cpurate": "CPURATE.EXE", "benchgl": "BENCHGL.EXE", "glquake": "QDOSDGL.EXE", "quake2": "Q2DGL.EXE",
        "fw1": "FWHEEL.EXE", "fw1h": "FWHEEL.EXE", "fw3": "FWHEEL.EXE", "fw3h": "FWHEEL.EXE", "prboom": "PRBOOMP.EXE",
        "duke": "DUKEDGL.EXE", "glbench": "GLBENCH.EXE", "halflife": "HLDGL.EXE", "echb": "ECHOES.EXE",
        "replay": "GLIDE2X.OVL", "glide-game": "GLIDE2X.OVL", "glide-conform": "GLIDE2X.OVL", "gl-conform": "LIBGL.A"}
# GLBENCH's presets (src/glbench/main.c): the mode and colour depth each asks for
GLB_PRESETS = {"default": ("640x480", 16), "high": ("1024x768", 32)}
# GLBENCH's content beside it (docs/glosbench.md); GFORS.PAK only where the build made it (Forest, the DX9 tier)
PAKS = ("GTOWN.PAK", "GHARB.PAK", "GCANY.PAK", "GFORS.PAK")
# Files a job sends when the build has them, and goes on without
OPTIONAL = ("WORLDHI.PAK", "BUDGET.CFG", "GFORS.PAK")
# Echoes' official benchmark (Echoes' docs/design.md, ECHB): its presets' letters and its three scenes
ECHB_PRESETS = {"low": "L", "medium": "M", "high": "H", "ultra": "U"}
ECHB_SCENES = ("space", "fly", "walk")
# The Glide replays (RetroGPU's tools/regress.sh): the trace in the fixture cache and the frames checked against the
# emulated Voodoo's (out/replay/regress-GAME-CARD/ref), at the replays' tolerances (40 levels, 5%)
REPLAYS = {"gta": ("gta-voodoo-300.bin", "60,150,240,295"), "sr": ("sr-389.bin", "60,150,200,240")}
REPLAY_TOL = (40, 0.05)
# GLOS's commands a session may send (glos ver, glos pci...): read-only ones, with no arguments
GLOS_READ = ("ver", "pci", "mtrr", "temp", "stat", "mem", "devices", "pnp", "usb", "net")
# Fifth Wheel's FW3 and FW3H write three T lines each, the mission's highlights (games.json): FW3-couple, FW3-town and
# FW3-dock; the job is judged ok when all three have come
PIECES = {"fw3": ("couple", "town", "dock"), "fw3h": ("couple", "town", "dock")}
DEFAULT_ENV = {"DGL_STATS": "1", "DGL_VSYNC": "0"}      # a DGL-STAT line a second; vsync off, as every measurement
TIMEOUT = {"cpurate": 300, "benchgl": 3600, "glbench": 3600, "echb": 3600, "halflife": 1800, "replay": 1500,
           "probe": 600, "glide-game": 900}             # seconds; the games 1200, Duke bench.sh's own
IDLE = {"halflife": 900, "echb": 600, "glbench": 600, "replay": 600}   # (else 300: loading that says nothing)
STOP = ("CRASH", "NO-JOB", "NOT-PICKED-UP", "HANG", "TIMEOUT", "SETUP")
FAULT = re.compile(r"DGL-FAULT|why=fault|GLOS-NDOS fault")
# Quake 2's gl_mode numbers (DOS-GL's q2dos, null/vid_null.c vid_modes)
Q2_MODES = {"320x240": 0, "400x300": 1, "512x384": 2, "640x480": 3, "800x600": 4, "960x720": 5, "1024x768": 6,
            "1152x864": 7, "1280x960": 8, "1600x1200": 9, "2048x1536": 10}
# The commercial data the game tests read from the PC's games folder: (folder, file, test)
GAME_DATA = (("QUAKE", "ID1\\PAK0.PAK", "glquake"), ("QUAKE2", "BASEQ2\\PAK0.PAK", "quake2"),
             ("DOOM2", "DOOM2.WAD", "prboom"), ("DUKE3D", "DUKE3D.GRP", "duke"), ("HL", "VALVE\\PAK0.PAK", "halflife"),
             ("GTA", "GTADOS\\COMPFX.EXE", "glide-game"), ("SR", "STRT3FX.EXE", "glide-game"))

_vars = None


def V():
    """RETROGPU, DOSGL and FIFTHWHEEL as tools/run.py has them (config.mk, config.local.mk, the environment)."""
    global _vars
    if _vars is None:
        import run
        _vars = run.VARS
    return _vars


def cache_dir():
    return os.environ.get("MGA_CACHE") or os.path.expanduser("~/.cache/mga-glide")


def binaries(cpurate=None):
    """Where each file a job sends comes from: DOSBench's BENCHGL and GLBENCH (its content beside it), DOS-Ports'
    builds (DUKE_BUILD for Duke), Fifth Wheel's and Echoes' builds, CPURATE (--cpurate, $CPURATE, else DOS-GL's
    build), RetroGPU's Glide runtime (and its MGL-PROF build), its replay player and conformance program and DOS-GL's
    libGL.a (the conformance's build id), the replays' traces and Half-Life's demos from the fixture cache. A probe's
    program is its job's own (probe_path); a job's `bins` puts another build in one's place."""
    gl, ports, rg = V()["DOSGL"], V()["DOSPORTS"], V()["RETROGPU"]
    fw = V().get("FIFTHWHEEL") or os.path.expanduser("~/FifthWheel")
    ech = V().get("ECHOES") or os.path.expanduser("~/Frontier")
    duke = os.environ.get("DUKE_BUILD", os.path.join(ports, "build", "duke3d"))
    cache = cache_dir()
    b = {"BENCHGL.EXE": os.path.join(ROOT, "build", "dos", "BENCHGL.EXE"),
         "CPURATE.EXE": cpurate or os.environ.get("CPURATE") or os.path.join(gl, "build", "exe", "CPURATE.EXE"),
         "QDOSDGL.EXE": os.path.join(ports, "build", "quake", "QDOSDGL.EXE"),
         "Q2DGL.EXE": os.path.join(ports, "build", "quake", "Q2DGL.EXE"),
         "GAMEX86.DXE": os.path.join(ports, "build", "quake", "GAMEX86.DXE"),
         "DOSLFN.COM": os.path.join(ports, "build", "quake", "DOSLFN.COM"),
         "PRBOOMP.EXE": os.path.join(ports, "build", "doom", "PRBOOMP.EXE"),
         "PRBOOM.WAD": os.path.join(ports, "build", "doom", "PRBOOM.WAD"),
         "FWHEEL.EXE": os.path.join(fw, "build", "dos", "FWHEEL.EXE"),
         "WORLD.PAK": os.path.join(fw, "build", "data", "WORLD.PAK"),
         "WORLDHI.PAK": os.path.join(fw, "build", "data", "WORLDHI.PAK"),
         "BUDGET.CFG": os.path.join(fw, "build", "data", "budget.cfg"),
         "DUKEDGL.EXE": os.path.join(duke, "DUKEDGL.EXE"),
         "GLBENCH.EXE": os.path.join(ROOT, "build", "dos", "GLBENCH.EXE"),
         "HLDGL.EXE": os.path.join(ports, "build", "halflife", "HLDGL.EXE"),
         "EXTRAS.PK3": os.path.join(ports, "build", "halflife", "EXTRAS.PK3"),
         "HLBENCH1.DEM": os.path.join(cache, "fixtures", "games", "hldemos", "HLBENCH1.DEM"),
         "HLBENCH2.DEM": os.path.join(cache, "fixtures", "games", "hldemos", "HLBENCH2.DEM"),
         "ECHOES.EXE": os.path.join(ech, "build", "dos", "ECHOES.EXE"),
         "GLPLAY.EXE": os.path.join(rg, "build", "ow", "dos", "GLPLAY.EXE"),
         "CONFORM.EXE": os.path.join(rg, "build", "ow", "dos", "CONFORM.EXE"),
         "GLIDE2X.OVL": os.path.join(rg, "build", "ow", "GLIDE2X.OVL"),
         "GLIDE2X.PRF": os.path.join(rg, "build", "ow-prof", "GLIDE2X.OVL"),    # (make runtime-prof: MGL-PROF lines)
         "LIBGL.A": os.path.join(gl, "build", "lib", "libGL.a")}
    b.update({p: os.path.join(ROOT, "build", "data", p) for p in PAKS})
    b.update({g.upper() + ".TRC": os.path.join(cache, "traces", t) for g, (t, _) in REPLAYS.items()})
    return b


def path_of(p, bins, f):
    """Where file f of a plan comes from: the job's own `bins` first, else the session's."""
    return (p.get("bins") or {}).get(f) or bins.get(f, f)


def probe_path(exe):
    """A probe's DOS program: a path as given ($VARS and ~ expanded); a bare name from RetroGPU's build/djgpp, then
    build/ow/dos, then GLOS's build/dj (VBELIST: $GLOS, else ~/GLOS); where none has it, RetroGPU's build/djgpp's
    (the session then says it is missing)."""
    e = os.path.expanduser(os.path.expandvars(str(exe)))
    if "/" in e:
        return e
    rg = V()["RETROGPU"]
    glos = os.environ.get("GLOS") or V().get("GLOS") or os.path.expanduser("~/GLOS")
    for d in (os.path.join(rg, "build", "djgpp"), os.path.join(rg, "build", "ow", "dos"),
              os.path.join(glos, "build", "dj")):
        if os.path.exists(os.path.join(d, e)):
            return os.path.join(d, e)
    return os.path.join(rg, "build", "djgpp", e)


def bench_pcs():
    """The bench PCs: RetroGPU's tools/bench/bench.toml with bench.local.toml over it, as its run.py reads them."""
    d = os.path.join(V()["RETROGPU"], "tools", "bench")
    pcs = tomllib.load(open(os.path.join(d, "bench.toml"), "rb"))["pc"]
    local = os.path.join(d, "bench.local.toml")
    if os.path.exists(local):
        for name, vals in tomllib.load(open(local, "rb")).get("pc", {}).items():
            pcs.setdefault(name, {}).update(vals)
    return pcs


def dos_dir(pc, name):
    """TEST or OUT as the PC's DOS names it (C:\\OUT; D:\\OUT; C:\\BENCH\\OUT: bench.toml's drive and base). run.py
    moves C:\\TEST and C:\\OUT in RUN.BAT's lines itself, but not inside a response file."""
    d = str(pc.get("drive", "C")).upper().rstrip(":")
    b = str(pc.get("base", "")).strip("\\/").upper()
    return "%s:\\%s%s" % (d, b + "\\" if b else "", name)


def fwd(path):
    """A DOS path with forward slashes: what the games' -dosbench and td_dbdir take, and safe in response files."""
    return path.replace("\\", "/")


def data_dir(m, pc):
    """Where BENCHGL reads its scenes: the matrix's `data`; else C:\\DOSBENCH\\DATA (run.py bench --install-data's)
    on a PC whose TEST and OUT are C:'s own, else DBDATA in its TEST folder (where C:\\DOSBENCH isn't ours)."""
    plain = str(pc.get("drive", "C")).upper().rstrip(":") == "C" and not str(pc.get("base", "")).strip("\\/")
    return m.get("data") or ("C:\\DOSBENCH\\DATA" if plain else dos_dir(pc, "TEST") + "\\DBDATA")


def game_path(pc, sub, m=None):
    """A game's folder on the PC: the matrix's `game_dirs`, then the PC's (bench.local.toml's [pc.NAME.game_dirs]),
    by folder name (QUAKE = 'C:\\TEST\\QUAKE': the Tualatin's Quake, outside its games folder); else <games>\\SUB."""
    for dirs in ((m or {}).get("game_dirs") or {}, pc.get("game_dirs") or {}):
        for k, v in dirs.items():
            if k.upper() == sub.upper():
                return str(v).rstrip("\\")
    g = str(pc.get("games") or "").rstrip("\\")
    if not g:
        raise SystemExit("session: this PC has no games folder (bench.toml: games); the game tests need one")
    return "%s\\%s" % (g, sub)


def game_dir(pc, sub, m=None):
    """(drive line, CD line) for a game's folder: D:\\TEST\\GAMES -> D:, CD \\TEST\\GAMES\\QUAKE."""
    g = game_path(pc, sub, m)
    return g[:2], "CD %s" % g[2:]


def listed(v, default):
    return list(default) if v is None else list(v) if isinstance(v, (list, tuple)) else [v]


def expand(m):
    """The matrix's jobs in order, numbered from 1: each its matrix entry with test, mode (BENCHGL's: its modes
    joined, one run for all), bpp and demo (Duke, Half-Life) set; one job per resolution, colour depth and demo;
    GLBENCH one per preset (its mode and depth the preset's unless the entry gives them), ECHB one per preset (its
    three scenes in the one job), a replay one per game, DOS-GL's conformance one per colour depth, a probe one per
    program, glos one per command."""
    jobs = []
    for spec in m["jobs"]:
        kind = spec.get("test")
        if kind not in KINDS:
            raise SystemExit("session: test %r: one of %s" % (kind, ", ".join(KINDS)))
        modes = listed(spec.get("res", spec.get("modes")), ["640x480"])
        bad = [x for x in modes if not re.fullmatch(r"\d+x\d+", str(x)) or (kind == "quake2" and x not in Q2_MODES)]
        if bad:
            raise SystemExit("session: %s: no mode %s" % (kind, ", ".join(map(str, bad))))
        bpps = [int(b) for b in listed(spec.get("bpp"), [16])]
        none = {"mode": None, "bpp": None, "demo": None}
        if kind in ("cpurate", "glide-conform"):
            combos = [none]
        elif kind == "benchgl":
            combos = [{"mode": ",".join(modes), "bpp": b, "demo": None} for b in bpps]
        elif kind == "glbench":
            combos = []
            for pre in listed(spec.get("preset", spec.get("presets")), ["default"]):
                if pre not in GLB_PRESETS:
                    raise SystemExit("session: glbench: no preset %r (%s)" % (pre, ", ".join(GLB_PRESETS)))
                mo, b = GLB_PRESETS[pre]
                combos.append({"mode": ",".join(modes) if spec.get("res", spec.get("modes")) else mo,
                               "bpp": int(spec["bpp"]) if "bpp" in spec else b, "demo": None, "preset": pre})
        elif kind == "echb":
            combos = []
            for pre in listed(spec.get("presets", spec.get("preset")), ["low", "medium", "high"]):
                if pre not in ECHB_PRESETS:
                    raise SystemExit("session: echb: no preset %r (%s)" % (pre, ", ".join(ECHB_PRESETS)))
                combos.append({"mode": modes[0], "bpp": 32 if pre == "ultra" else bpps[0], "demo": None, "preset": pre})
            bad = [x for x in listed(spec.get("scenes"), ECHB_SCENES) if x not in ECHB_SCENES]
            if bad:
                raise SystemExit("session: echb: no scene %s (%s)" % (", ".join(bad), ", ".join(ECHB_SCENES)))
        elif kind == "replay":
            combos = []
            for g in listed(spec.get("games", spec.get("game")), sorted(REPLAYS, reverse=True)):
                if g not in REPLAYS:
                    raise SystemExit("session: replay: no game %r (%s)" % (g, ", ".join(REPLAYS)))
                combos.append(dict(none, game=g))
        elif kind == "glide-game":
            combos = [dict(none, game=spec.get("game", "sr"))]
        elif kind == "gl-conform":
            combos = [dict(none, bpp=b) for b in bpps]
        elif kind == "probe":
            exes = listed(spec.get("exes", spec.get("exe")), [])
            if not exes:
                raise SystemExit("session: probe: no exe")
            combos = [dict(none, exe=e) for e in exes]
        elif kind == "glos":
            cmds = listed(spec.get("cmds", spec.get("cmd")), [])
            bad = [c for c in cmds if not re.fullmatch(r"glos (%s)" % "|".join(GLOS_READ), str(c).strip())]
            if not cmds or bad:
                raise SystemExit("session: glos: only %s (got %s)" % (", ".join("glos " + c for c in GLOS_READ),
                                                                       ", ".join(map(str, bad)) or "none"))
            combos = [dict(none, cmd=str(c).strip()) for c in cmds]
        elif kind == "halflife":
            combos = [{"mode": mo, "bpp": b, "demo": str(d).lower()} for mo in modes for b in bpps
                      for d in listed(spec.get("demos", spec.get("demo")), ["hlbench1"])]
        else:
            demos = [int(d) for d in listed(spec.get("demos", spec.get("demo")), [1])] if kind == "duke" else [None]
            combos = [{"mode": mo, "bpp": b, "demo": d} for mo in modes for b in bpps for d in demos]
        for c in combos:
            jobs.append(dict(spec, n=len(jobs) + 1, test=kind, **c))
    return jobs


def steps_of(text):
    """--step's steps: "1-7", "8", "3,5-6"; None: every job."""
    if text is None or str(text).strip() == "":
        return None
    out = set()
    for part in str(text).split(","):
        a, _, b = part.strip().partition("-")
        out.update(range(int(a), int(b or a) + 1))
    return out


def chosen(jobs, only=None, start=1, steps=None):
    """The jobs --only (test kinds), --from (a job number) and --step (the matrix's `step` of each job: the fleet
    visit's steps 1 to 9) leave."""
    kinds = {k.strip().lower() for k in only.split(",")} if only else None
    st = steps_of(steps)
    return [j for j in jobs if (kinds is None or j["test"] in kinds) and j["n"] >= start
            and (st is None or int(j.get("step", 0)) in st)]


def tid_of(job):
    """The record a game's job writes: Half-Life's by its demo (hlbench2: HLD2), PrBoom-plus's software renderer
    (vidmode 8: PBD1S, the CPU-only control) apart from its GL one."""
    kind = job["test"]
    if kind == "halflife":
        return "HLD%s" % (re.sub(r"\D", "", str(job.get("demo") or "")) or "1")
    if kind == "prboom" and str(job.get("vidmode", "gl")) == "8":
        return "PBD1S"
    return TIDS.get(kind)


def class_of(pc):
    """The conformance class RetroGPU's runners will take for the PC (bench.local.toml's card, an old name renamed:
    tools/families.py)."""
    card = str(pc.get("card") or "")
    old = {"virge": "s3", "sis6326": "sis", "pm2": "3dlabs", "tnt2": "riva", "r128": "rage"}
    return old.get(card, card)


def plan(job, m, pc, pcname, session, stage):
    """What runs a job: run.py's arguments (Duke: bench.sh's command and environment; the conformance: RetroGPU's
    runner's; glos: the command), the files it sends by name, its response files (written under stage), its DOS
    environment, the records it must leave (want) and the file whose hash is its build (main). Commands name
    C:\\TEST and C:\\OUT, which run.py moves to the PC's own; response files name the PC's own already."""
    kind, mode, bpp, n = job["test"], job["mode"], job["bpp"], job["n"]
    plain = kind in ("probe", "glos", "glide-conform", "gl-conform")   # (no DOS-GL defaults: the job's env alone)
    env = {} if plain else dict(DEFAULT_ENV)
    if not plain:
        env.update({k: str(v) for k, v in m.get("env", {}).items()})
    env.update({k: str(v) for k, v in job.get("env", {}).items()})
    if kind in ("benchgl", "glquake", "quake2", "prboom", "halflife"):
        env["DGL_COLOR_BITS"] = str(bpp)            # (Fifth Wheel takes -colour, Duke bench.sh's BPP)
    out, extra = fwd(dos_dir(pc, "OUT")), job.get("extra", "")
    w, h = mode.split("x") if mode and kind not in ("benchgl", "glbench") else (None, None)
    stem = os.path.splitext(os.path.basename(str(job.get("exe", ""))))[0].upper() if kind == "probe" else None
    tag = (job.get("preset"), job.get("game"), stem, (job.get("cmd") or "").replace("glos ", "") or None,
           job.get("label"))
    name = "ses-" + "-".join(str(x) for x in (kind, kind not in ("benchgl", "glbench") and mode, bpp, job["demo"])
                             + tag if x)
    name = re.sub(r"[^A-Za-z0-9_.-]", "-", name)
    tid = tid_of(job)
    files, cmds, rsp, runargs, need, want, prune, bins = [], [], {}, [], None, [], [], {}
    main, runner, extra_p = MAIN.get(kind), "runpy", {}
    if kind == "duke":
        denv = {"VIDMODE": "gl", "WIDTH": w, "HEIGHT": h, "BPP": str(bpp),
                "DOSENV": " ".join("%s=%s" % kv for kv in sorted(env.items()))}
        denv.update({k: job[k.lower()] for k in ("LABEL", "EXTRA") if job.get(k.lower())})
        tag = "gl%d" % bpp + ("-" + job["label"] if job.get("label") else "")
        return {"kind": kind, "name": "duke3d-demo%d-%s" % (job["demo"], tag), "env": env, "denv": denv,
                "cmd": [os.path.join(V()["DOSPORTS"], "tools", "duke3d", "bench.sh"), pcname, str(job["demo"])],
                "files": ["DUKEDGL.EXE"], "rsp": {}, "runner": "duke", "main": "DUKEDGL.EXE",
                "want": ["DK%d" % job["demo"]], "need": ["DUKEDGL.EXE"], "prune": [], "bins": {},
                "optional": bool(job.get("optional"))}
    if kind == "cpurate":
        files, cmds = ["CPURATE.EXE"], ["C:\\TEST\\CPURATE.EXE > C:\\OUT\\CPURATE.TXT", "SERSAY HX-DONE 0"]
        want = ["CPURATE"]
    elif kind == "benchgl":
        tests = job.get("tests", "all")
        rsp["BGL.ARG"] = "--tests %s --data %s --secs %s --modes %s --session %s%s%s" % (
            ",".join(tests) if isinstance(tests, list) else tests, data_dir(m, pc), job.get("secs", 5), mode, session,
            " --submit " + job["submit"] if job.get("submit") else "", " " + extra if extra else "")
        files, cmds = ["BENCHGL.EXE"], ["BENCHGL.EXE --args C:\\TEST\\BGL.ARG"]   # (its own HX-START, HX-DONE)
    elif kind == "glbench":
        # (-test: its HX-START, HX-TEST a test and HX-DONE on COM1; its content read from the current directory, TEST)
        tests = job.get("tests", "all")
        rsp["GLB.RSP"] = "--tests %s --preset %s --session %s%s%s -test%s" % (
            ",".join(tests) if isinstance(tests, list) else tests, job["preset"], session,
            " --modes " + mode if job.get("res", job.get("modes")) else "",
            " --secs %s" % job["secs"] if job.get("secs") else "", " " + extra if extra else "")
        files, cmds, prune = ["GLBENCH.EXE"] + list(PAKS), ["C:\\TEST\\GLBENCH.EXE @C:\\TEST\\GLB.RSP"], list(PAKS)
    elif kind == "glquake":
        rsp["Q1D1.RSP"] = ("-width %s -height %s -nosound -nocdaudio -nolan +timedemo demo1 -tdquit -tdresult %s/TD.TXT "
                           "-dosbench %s Q1D1%s" % (w, h, out, out, " " + extra if extra else ""))
        files, cmds = ["QDOSDGL.EXE"], list(game_dir(pc, "QUAKE", m))
    elif kind == "quake2":
        # (GAMEX86.DXE goes into BASEQ2, matching the EXE sent; DOS command lines stop at 126 characters: @RSP)
        rsp["Q2D1.RSP"] = ("+set gl_mode %d +set s_initsound 0 +set timedemo 1 +set fixedtime 14 +set td_quit 1 "
                           "+set td_dbdir %s +set td_dbtest Q2D1 %s+demomap demo1.dm2" % (Q2_MODES[mode], out,
                                                                                         extra + " " if extra else ""))
        files = ["Q2DGL.EXE", "GAMEX86.DXE", "DOSLFN.COM"]
        cmds = list(game_dir(pc, "QUAKE2", m)) + ["C:\\TEST\\DOSLFN.COM > NUL",
                                                   "COPY C:\\TEST\\GAMEX86.DXE BASEQ2\\GAMEX86.DXE > NUL"]
    elif kind == "halflife":
        # (Xash3D's: the game's folder by XASH3D_BASEDIR, as SDL's base path would be TEST; its extra data and the
        # demo copied into VALVE as the quake2 job copies GAMEX86.DXE; long names through DOSLFN; td_dbtest's records)
        dem = str(job["demo"]).upper() + ".DEM"
        rsp[tid + ".RSP"] = ("-game valve -nosound -width %s -height %s +host_framerate 0.02 +gl_vsync 0 +set td_seed 1 "
                             "+set td_quit 1 +set td_dbdir %s +set td_dbtest %s +timedemo %s%s" % (
                                 w, h, out, tid, str(job["demo"]).lower(), " " + extra if extra else ""))
        env.setdefault("XASH3D_BASEDIR", game_path(pc, "HL", m))
        files = ["HLDGL.EXE", "EXTRAS.PK3", "DOSLFN.COM", dem]
        cmds = list(game_dir(pc, "HL", m)) + ["C:\\TEST\\DOSLFN.COM > NUL",
                                               "COPY C:\\TEST\\EXTRAS.PK3 VALVE\\EXTRAS.PK3 > NUL",
                                               "COPY C:\\TEST\\%s VALVE\\%s > NUL" % (dem, dem)]
    elif kind == "prboom":
        vm = "8" if tid == "PBD1S" else "gl"
        rsp[tid + ".RSP"] = ("-iwad DOOM2.WAD -vidmode %s -width %s -height %s -nosound -timedemo demo1 -dosbench %s %s%s"
                             % (vm, w, h, out, tid, " " + extra if extra else ""))
        env.setdefault("LFN", "n")                 # (8.3 names, as DOSBench's Loop A runs; PRBOOM.WAD beside the EXE)
        files, cmds = ["PRBOOMP.EXE", "PRBOOM.WAD"], list(game_dir(pc, "DOOM2", m))
    elif kind == "echb":
        # (Echoes' official benchmark: its three scenes at the preset, one job; its records through HX_OUT)
        letter = ECHB_PRESETS[job["preset"]]
        for sc in listed(job.get("scenes"), ECHB_SCENES):
            t, fn = "ECHB-%s-%s" % (sc.upper(), letter), "ECHB%s%s.RSP" % (sc[0].upper(), letter)
            rsp[fn] = "-nosound -novsync -fixed -rows 12 -bench %s -preset %s -mode %s -colour %d -dbtest %s%s" % (
                sc, job["preset"], mode, bpp, t, " " + extra if extra else "")
            cmds.append("C:\\TEST\\ECHOES.EXE @C:\\TEST\\%s" % fn)
            want.append(t)
        cmds = ["SERSAY HX-START ECHB-%s" % letter] + cmds + ["SERSAY HX-DONE 0"]
        env.setdefault("SDL_AUDIO_DRIVER", "dummy")
        env.setdefault("DGK_SERIAL", "1")
        files = ["ECHOES.EXE"]
    elif kind == "replay":
        # (GLPLAY with the trace through the OVL: the frames named are saved and checked; with `speed`, none saved,
        # every swap without the retrace (--novsync), the whole trace timed: HX-STAT glplay-time)
        game, ovl = job["game"], "GLIDE2X.PRF" if job.get("ovl") == "prof" else "GLIDE2X.OVL"
        frames = "" if job.get("speed") else ",".join(str(f) for f in listed(job.get("frames"), [])) or \
            REPLAYS[game][1]
        runargs = ["--exe", "@GLPLAY.EXE", "--replay", "@%s.TRC" % game.upper(), "--frames", frames, "--ovl", "@" + ovl]
        if job.get("speed"):
            runargs.append("--args=--novsync")
        need, main, prune = ["GLPLAY.EXE", game.upper() + ".TRC", ovl], ovl, ["TRACE.BIN"]
        want = ["RPL-%s%s" % (game.upper(), "-T" if job.get("speed") else "")]
        extra_p = {"frames": [f for f in frames.split(",") if f]}
    elif kind == "glide-game":
        ovl = "GLIDE2X.PRF" if job.get("ovl") == "prof" else "GLIDE2X.OVL"
        runargs = ["--game", job["game"], "--ovl", "@" + ovl]
        if job.get("exit_after"):
            runargs += ["--set", "MGAGLIDE=exit_after=%d" % int(job["exit_after"])]
        need, main, want = [ovl], ovl, ["GAME-%s" % job["game"].upper()]
    elif kind == "probe":
        key = os.path.basename(probe_path(job["exe"])).upper()
        bins[key] = probe_path(job["exe"])
        runargs = ["--exe", "@" + key]
        if job.get("args"):
            runargs.append("--args=%s" % job["args"])
        runargs += ["--sysvm"] if job.get("sysvm") else []
        runargs += ["--direct"] if job.get("direct") else []
        need, main = [key], key
        want = ["PROBE-%s%s" % (stem, "-" + job["label"].upper() if job.get("label") else "")]
        extra_p = {"mtrr": job.get("mtrr"), "keep": listed(job.get("keep"), []), "stem": stem}
    elif kind in ("glide-conform", "gl-conform"):
        rg, tests = V()["RETROGPU"], [str(t) for t in listed(job.get("tests"), [])]
        cls, want_cls = class_of(pc), job.get("class", m.get("class"))
        if kind == "glide-conform":
            tool = [sys.executable, os.path.join(rg, "glide", "tools", "conform", "run.py"), "check", "--bench",
                    pcname] + tests
            summary = os.path.join(rg, "out", "conform", "summary-%s.json" % pcname)
            need = ["CONFORM.EXE", "GLIDE2X.OVL"]
            tenv = {"MGA_OPTS": str(job["opts"])} if job.get("opts") else {}
        else:
            pre = ["SET %s=%s" % kv for kv in sorted(env.items())] + (["SET CT_BPP=32"] if bpp == 32 else [])
            tool = [sys.executable, os.path.join(rg, "gl", "tools", "conform", "run.py"), "--bench", pcname]
            tool += ["--sysvm"] if job.get("sysvm") else []
            tool += ["--in-machine"] if job.get("in_machine") else []   # (each test in a GLOS machine: COMMAND /C)
            for line in pre:
                tool += ["--pre", line]
            tool += tests
            summary, need, tenv = os.path.join(rg, "gl", "out", "conform", "summary-%s.json" % pcname), ["LIBGL.A"], {}
            if not glob.glob(os.path.join(rg, "gl", "out", "conform", "ref", "t*", "*.png")):
                extra_p["setup_error"] = ("no DOS-GL conformance references in %s/gl/out/conform/ref (make them in the "
                                          "dev container first: make -C gl conform-bench's --refs step)" % rg)
        if want_cls and cls != want_cls:
            extra_p["setup_error"] = ("the PC's conformance class is %r (RetroGPU's bench.local.toml: [pc.%s] card), "
                                      "the matrix's %r: set the card first" % (cls, pcname, want_cls))
        runner, want = "tool", ["GLIDE-CONFORM" if kind == "glide-conform" else "GL-CONFORM%s" % (
            "-32" if bpp == 32 else "")]
        extra_p.update({"tool": tool, "summary": summary, "tool_env": tenv, "class": cls})
    elif kind == "glos":
        runner = "glos"
        want = ["GLOS-%s" % job["cmd"].split()[1].upper()]
        extra_p = {"glos": job["cmd"]}
    else:                                           # Fifth Wheel's: everything in TEST, results through HX_OUT
        if kind in PIECES:                          # (the mission's highlights, as games.json's FW3 and FW3H)
            what = "-job 6:0:0 -autojob -highlights"
        else:
            what = "-autopilot -frames 3000"
        rsp[tid + ".RSP"] = "-nosound -novsync -fixed %s -mode %s -colour %d%s -dbtest %s%s" % (
            what, mode, bpp, {"fw1h": " -detail high -zoom 2", "fw3h": " -detail high"}.get(kind, ""), tid,
            " " + extra if extra else "")
        env.setdefault("SDL_AUDIO_DRIVER", "dummy")
        env.setdefault("DGK_SERIAL", "1")          # (dgk's log on serial too: FW-BENCH and FW-STAT in the job's log;
                                                   # the timings measured the same with it)
        files = ["FWHEEL.EXE", "WORLD.PAK", "WORLDHI.PAK", "BUDGET.CFG"]
        want = ["%s-%s" % (tid, piece) for piece in PIECES[kind]] if kind in PIECES else []
    if kind in TIDS:
        exe = MAIN[kind]
        cmds += ["SERSAY HX-START %s" % tid, "C:\\TEST\\%s @C:\\TEST\\%s.RSP" % (exe, tid), "SERSAY HX-DONE 0"]
        want = want or [tid]
    for k, v in (job.get("bins") or {}).items():    # (another build of a file: a PROF=1 build's, say)
        bins[k.upper()] = os.path.expanduser(os.path.expandvars(str(v)))
    sdir = os.path.join(stage, "%02d-%s" % (n, name))
    os.makedirs(sdir, exist_ok=True)
    for fn, text in rsp.items():
        with open(os.path.join(sdir, fn), "w", newline="\r\n") as f:
            f.write(text + "\n")
    timeout = job.get("timeout", TIMEOUT.get(kind, 1200))
    # (a live Glide game logs nothing a frame: its time-out is its idle limit too, as run.py's own default for --game)
    args = ["--pc", pcname, "--name", name, "--timeout", str(timeout),
            "--idle", str(job.get("idle", timeout if kind == "glide-game" else IDLE.get(kind, 300)))]
    for k, v in sorted(env.items()):
        args += ["--set", "%s=%s" % (k, v)]
    p = {"kind": kind, "name": name, "env": env, "files": files, "rsp": rsp, "stage": sdir, "args": args,
         "cmds": cmds, "runargs": runargs, "runner": runner, "tid": tid, "main": main, "want": want,
         "need": need if need is not None else [f for f in files if f not in OPTIONAL], "prune": prune, "bins": bins,
         "optional": bool(job.get("optional"))}
    p.update(extra_p)
    return p


def runpy_args(p, bins):
    """run.py's whole argument list for a plan: its own (a replay's, a probe's, a game's: "@NAME" a file's path),
    the files by path, then the commands."""
    args = list(p["args"])
    for x in p.get("runargs", []):
        args.append(path_of(p, bins, x[1:]) if x.startswith("@") else x)
    for f in p["files"]:
        if f in OPTIONAL and not os.path.exists(path_of(p, bins, f)):
            continue                                # (optional: HIGH's textured world, the presets' numbers, GFORS)
        args += ["--file", "%s=%s" % (path_of(p, bins, f), f)]
    for f in p["rsp"]:
        args += ["--file", "%s=%s" % (os.path.join(p["stage"], f), f)]
    for c in p["cmds"]:
        args += ["--cmd", c]
    return args


def show(jobs, plans, bins, total):
    """--dry-run's lines: each job and the command that would run it, with its response file."""
    runpy = os.path.join(V()["RETROGPU"], "tools", "bench", "run.py")
    out = []
    for j, p in zip(jobs, plans):
        out.append("[%2d/%d] %-8s %-17s %-4s %s" % (j["n"], total, j["test"], j["mode"] or "-", j["bpp"] or "-", p["name"]))
        runner = p.get("runner", "duke" if p["kind"] == "duke" else "runpy")
        if p.get("setup_error"):
            out.append("  (refused: %s)" % p["setup_error"])
        elif runner == "duke":
            out.append("  " + " ".join("%s=%s" % (k, shlex.quote(v)) for k, v in sorted(p["denv"].items())) + " " +
                       shlex.join(p["cmd"]))
        elif runner == "tool":
            out.append("  " + " ".join("%s=%s" % kv for kv in sorted(p["tool_env"].items())) +
                       (" " if p["tool_env"] else "") + shlex.join(p["tool"]))
        elif runner == "glos":
            out.append("  ssh glos@%s %s" % ("PC", shlex.quote(p["glos"])))
        else:
            if p.get("mtrr"):
                out.append("  glos mtrr; glos mtrr %s on; (the job); glos mtrr %s off" % (p["mtrr"], p["mtrr"]))
            out.append("  " + shlex.join(["python3", runpy] + runpy_args(p, bins)))
        for fn, text in p["rsp"].items():
            out.append("    %s: %s" % (fn, text))
    return out


# ---- what a job left -----------------------------------------------------
def read(path):
    return open(path, "rb").read().decode("latin-1").replace("\r", "") if path and os.path.exists(path) else ""


def kv(text):
    return dict(p.split("=", 1) for p in text.split() if "=" in p)


def number(v):
    try:
        return float(v)
    except ValueError:
        return v


def parse_cpurate(text):
    """CPURATE.EXE's line, `CPURATE 49 front=28179260 pixel=292160422 mem=15363707 ms=361 ref=provisional`, as a
    record (test CPURATE, its rating under `rating`), or None."""
    m = re.search(r"^CPURATE\s+(\d+(?:\.\d+)?)(.*)$", text, re.M)
    if not m:
        return None
    rec = {"test": "CPURATE", "group": "cpu", "api": "cpu", "prog": "CPURATE", "status": "ok", "rating": float(m.group(1))}
    rec.update({k: number(v) for k, v in kv(m.group(2)).items()})
    return rec


def parse_td(text, tid):
    """GLQuake's -tdresult file, "demo frames seconds fps" a line (the last one counts), as a record, or None."""
    rows = [l.split() for l in text.splitlines() if len(l.split()) == 4]
    if not rows:
        return None
    demo, frames, secs, fps = rows[-1]
    return {"test": tid, "group": "game", "api": "opengl", "prog": "QDOSDGL", "status": "ok", "demo": demo,
            "frames": float(frames), "secs": float(secs), "fps": float(fps)}


def parse_duke(text, tid):
    """Duke's `DUKE-TIMED frames=N tics=N ms=N fps=F` (DUKEDGL -dktimedemo) as a record, or None."""
    m = re.search(r"DUKE-TIMED (.*)", text)
    if not m:
        return None
    rec = {"test": tid, "group": "game", "api": "opengl", "prog": "DUKEDGL", "status": "ok"}
    rec.update({k: number(v) for k, v in kv(m.group(1)).items()})
    if isinstance(rec.get("ms"), float):
        rec["secs"] = rec["ms"] / 1000.0
    return rec if isinstance(rec.get("fps"), float) else None


def parse_wc(text):
    """DOS-GL's write-combining line, `DGL-WC on <base> <KB> KB (...)` or `DGL-WC none: <why>` (Glide's runtime's
    the same as MGL-WC): (on|none, the rest), the first of the job's; (None, "") without one (an older DOS-GL, the
    line at debug level only, or a program that is neither)."""
    m = re.search(r"(?:DGL|MGL)-WC (on|none):? ?(.*)", text)
    return (m.group(1), m.group(2).strip()) if m else (None, "")


def parse_stats(text, by_mode):
    """DOS-GL's DGL-STAT lines (DGL_STATS=1: one a second) as dicts, by mode. by_mode: BENCHGL writes each mode's H
    line as the mode starts, so the lines after one are its mode's (those before any under None); a game writes
    its H line at the end, so all of its job's lines go under None."""
    segs, mode = {}, None
    for line in text.splitlines():
        if by_mode and "HX-STAT bench H " in line:
            mode = kv(line).get("mode")
        i = line.find("DGL-STAT ")
        if i >= 0:
            segs.setdefault(mode, []).append({k: number(v) for k, v in kv(line[i + 9:]).items()})
    return segs


def stat_means(lines):
    """Mean frame rate and drain_ms (milliseconds a second the CPU waited for the card) of a run's DGL-STAT lines,
    its first two seconds left out (start-up and loading); {} with none left."""
    use = [d for d in lines[2:] if isinstance(d.get("fps"), float) and isinstance(d.get("drain_ms"), float)]
    if not use:
        return {}
    return {"stat_fps": round(sum(d["fps"] for d in use) / len(use), 2),
            "drain_ms": round(sum(d["drain_ms"] for d in use) / len(use), 1), "stat_n": len(use)}


def parse_placement(text, direct=False):
    """Where GLOS ran the job, from the log it followed: "direct" (run.py --direct, or a GLOS-SESSION begin with
    direct=1), "machine" (an NDOS machine: a GLOS-NDOS start, the batch's or a program's, or the machine's port
    lines), "system" (the system VM: GLOS-SESSION begin or memory, or its DPMI host's GLOS-DPMI start), "?" when the
    log says neither (an older kernel, a follow that began late, a PC without GLOS)."""
    if direct or re.search(r"GLOS-SESSION begin [^\n]*direct=1", text):
        return "direct"
    if re.search(r"GLOS-NDOS (start|port) ", text):
        return "machine"
    if re.search(r"GLOS-SESSION (begin|memory) |GLOS-DPMI start ", text):
        return "system"
    return "?"


# The clock readers' lines (RetroGPU's probes; docs/fleet.md): each line's key=value fields kept under "clk", and the
# figures named the same across families: the engine's clock (core), the memory's, the pixel clock, all MHz.
CLK_KV = (("DPROBE-CLK ", {"core_mhz": "sclk_mhz", "mem_mhz": "mclk_mhz", "pixel_mhz": "pclk_mhz"}),
          ("RPROBE-CLK ", {"mem_mhz": "xclk_mhz", "pixel_mhz": "pclk_mhz"}),
          ("VPROBE-CLK ", {"mem_mhz": "mclk_mhz", "pixel_mhz": "dclk_mhz"}),
          ("SPROBE-CLK ", {"mem_mhz": "mclk_mhz", "pixel_mhz": "dclk_mhz"}))


def parse_clocks(text):
    """The clock readers' lines as {"clk": their fields, "core_mhz", "mem_mhz", "pixel_mhz": where a line names
    one}: DPROBE-CLK, RPROBE-CLK, VPROBE-CLK and SPROBE-CLK (key=value in MHz), NPROBE-CLK (NVPLL, MPLL and VPLL in
    kHz), SISPROBE-CLK (MCLK and VCLK in kHz), PM2PROBE-MCLK (MClk measured, MHz), CLKINFO (the Matrox system PLL,
    syspll_mhz: its clocks' dividers raw); {} with none."""
    out, clk = {}, {}
    for line in text.splitlines():
        for pre, names in CLK_KV:
            i = line.find(pre)
            if i >= 0:
                f = {k: number(v) for k, v in kv(line[i + len(pre):]).items()}
                clk.update(f)
                out.update({u: f[k] for u, k in names.items() if isinstance(f.get(k), float)})
        m = re.search(r"NPROBE-CLK xtal=(\d+) kHz nvpll=(\w+) \((\d+) kHz\) mpll=(\w+) \((\d+) kHz\) vpll=(\w+) \((\d+) kHz\)",
                      line)
        if m:
            clk.update(xtal_khz=float(m.group(1)), nvpll=m.group(2), mpll=m.group(4), vpll=m.group(6))
            out.update(core_mhz=int(m.group(3)) / 1000.0, mem_mhz=int(m.group(5)) / 1000.0,
                       pixel_mhz=int(m.group(7)) / 1000.0)
        m = re.search(r"SISPROBE-CLK mclk (\d+) kHz .*?\) (\d+) kHz \(sr2a=", line)
        if m:
            out.update(mem_mhz=int(m.group(1)) / 1000.0, pixel_mhz=int(m.group(2)) / 1000.0)
        m = re.search(r"PM2PROBE-MCLK count \w+ then \w+ over \d+ us: (\d+\.\d+) MHz", line)
        if m:
            out["mem_mhz"] = float(m.group(1))
        m = re.search(r"HX-STAT clkinfo syspll (.*)", line)
        if m:
            f = {k: number(v) for k, v in kv(m.group(1)).items()}
            clk.update({"syspll_" + k: v for k, v in f.items()})
        m = re.search(r"HX-STAT clkinfo option3 (.*)", line)
        if m:
            clk.update({k: number(v) for k, v in kv(m.group(1)).items()})
    if clk:
        out["clk"] = clk
    return out


def parse_hx_tests(text):
    """The HX-TEST lines' verdicts: (passed, [failed names])."""
    ok, bad = 0, []
    for m in re.finditer(r"^HX-TEST (\S+) (PASS|FAIL)", text, re.M):
        if m.group(2) == "PASS":
            ok += 1
        else:
            bad.append(m.group(1))
    return ok, bad


def probe_record(job, p, jd, text, status):
    """A probe's record: its verdict (run.py's status, its HX-TEST counts), the clock readers' figures, VBELIST's
    counts (VBELIST bpp24= ...), and its own lines (PREFIX- and HX-TEST, its VBE mode list left out), for the card's
    page in docs/fleet-2026-12.md."""
    stem = p.get("stem") or "PROBE"
    passed, failed = parse_hx_tests(text)
    rec = {"test": p["want"][0], "group": "probe", "api": "probe", "prog": stem, "status":
           "ok" if status == "PASS" else "FAIL", "run_status": status, "hx_pass": passed, "hx_fail": failed}
    rec.update(parse_clocks(text))
    m = re.search(r"VBELIST (bpp24=.*)", text)
    if m:
        rec["vbe"] = {k: number(v) for k, v in kv(m.group(1)).items()}
    lines = [l for l in text.splitlines() if (l.startswith(stem + "-") or l.startswith("HX-TEST ") or
                                             l.startswith("VBELIST") or l.startswith("HX-STAT ")) and "-MODE " not in l]
    rec["lines"] = lines[:80]
    if p.get("mtrr"):
        rec["mtrr"] = p["mtrr"]
        rec["mtrr_said"] = (p.get("mtrr_said") or "").strip()[:200]
    return rec


def replay_record(job, p, jd, text, status):
    """A replay's record: its frames against the emulated Voodoo's (RetroGPU's out/replay/regress-GAME-CARD/ref,
    the first card there of g450, g400, g200; the job's `refs` another) at the replays' tolerances, each frame's
    fraction out; a speed run's GLPLAY time (HX-STAT glplay-time: frames, ms, fps)."""
    rec = {"test": p["want"][0], "group": "replay", "api": "glide", "prog": "GLPLAY", "game": job["game"],
           "run_status": status}
    m = re.search(r"glplay-time frames=(\d+) ms=(\d+) fps=([\d.]+)", text)
    if m:
        rec.update(frames=float(m.group(1)), ms=float(m.group(2)), secs=int(m.group(2)) / 1000.0,
                   fps=float(m.group(3)))
    ok = status == "PASS"
    frames = p.get("frames") or []
    if frames:
        rg = V()["RETROGPU"]
        sys.path[:0] = [os.path.join(rg, "tools"), os.path.join(rg, "tools", "loopa")]
        import imgcmp
        refs = job.get("refs") or next((d for d in (os.path.join(rg, "out", "replay", "regress-%s-%s" % (job["game"], c),
                                                                 "ref") for c in ("g450", "g400", "g200"))
                                        if os.path.isdir(d)), None)
        checks, worst = {}, 0.0
        for f in frames:
            fn = "glp_%s.png" % f
            ref, got = os.path.join(refs or "", fn), os.path.join(jd or "", fn)
            if not refs or not os.path.exists(ref):
                c = {"ok": False, "reason": "no reference"}
            elif not jd or not os.path.exists(got):
                c = {"ok": False, "reason": "missing"}
            else:
                try:
                    c = imgcmp.compare(ref, got, REPLAY_TOL[0], REPLAY_TOL[1], True, False,
                                       os.path.join(jd, fn[:-4] + ".diff.png"))
                except (AssertionError, IndexError, ValueError, OSError) as e:
                    c = {"ok": False, "reason": "unreadable: %s" % (e or type(e).__name__)}
            checks[fn] = {k: c[k] for k in ("ok", "frac", "worst", "reason") if k in c}
            worst = max(worst, c.get("frac") or 0.0)
            ok = ok and c["ok"]
        rec.update(frame_checks=checks, frames_ok=sum(1 for c in checks.values() if c["ok"]), frames_n=len(checks),
                   worst_frac=worst, refs=refs)
    else:
        ok = ok and "fps" in rec
    rec["status"] = "ok" if ok else "FAIL"
    return rec


def conform_record(job, p, summary):
    """A conformance run's record from its runner's summary: Glide's ({test: {run, ok, ...}}) or DOS-GL's ([{test,
    run, ok, ...}]); tests, passed, failed and skipped by name, the runs that didn't finish (their run.py status:
    a HANG or CRASH among them stops the session), the worst gating fraction, the class the runner judged by. At 32
    bits DOS-GL's t33 and t45 (a 32-bit stencil) must have run, not skipped: else the depth wasn't 32 (on the classes
    their manifest entry lists: elsewhere they skip at both depths)."""
    rows = [dict(v, test=t) for t, v in summary.items()] if isinstance(summary, dict) else list(summary or [])
    failed = [r["test"] for r in rows if not r.get("ok")]
    skipped = [r["test"] for r in rows if r.get("run") == "SKIPPED"]
    unfinished = {r["test"]: r.get("run") for r in rows if r.get("run") not in ("PASS", "FAIL", "SKIPPED")}
    worst = 0.0
    for r in rows:
        for f in (r.get("frames") or {}).values():
            if isinstance(f, dict) and f.get("gate", True) and isinstance(f.get("frac"), (int, float)):
                worst = max(worst, float(f["frac"]))
    rec = {"test": p["want"][0], "group": "conform", "api": "glide" if job["test"] == "glide-conform" else "opengl",
           "prog": "CONFORM", "tests": len(rows), "passed": len(rows) - len(failed), "failed": failed,
           "skipped": skipped, "unfinished": unfinished, "worst_frac": worst, "class": p.get("class")}
    if job["test"] == "gl-conform" and job.get("bpp") == 32:
        rec["ran_32"] = {t: next((r.get("run") for r in rows if r["test"] == t), None) for t in ("t33", "t45")}
        # (t33 and t45, the 8-bit stencil's, run only on the classes their manifest entry lists, "only": elsewhere
        # they skip at both depths, as on the Permedia 2, and prove nothing about the depth; fleet visit 1, 2026-12-18)
        try:
            man = json.load(open(os.path.join(V()["RETROGPU"], "gl", "tests", "conform", "manifest.json")))
        except (OSError, ValueError):
            man = {}
        need = [t for t in ("t33", "t45") if not man.get(t, {}).get("only") or p.get("class") in man[t]["only"]]
        if any(rec["ran_32"].get(t) == "SKIPPED" for t in need):
            failed.append("32-bit: t33/t45 skipped")
    rec["status"] = "ok" if rows and not failed else "FAIL"
    return rec


def run_id(jd):
    """A run id for records a program did not write itself: the job's start (its directory's -<time> suffix)."""
    m = re.search(r"-(\d+)$", os.path.basename(os.path.normpath(jd or "")))
    return "%08x" % ((int(m.group(1)) if m else int(time.time())) & 0xFFFFFFFF)


def job_records(job, jd, warn=None, p=None):
    """A finished job's records, before annotate(): RESULTS.TXT's (BENCHGL's, GLBENCH's, the games' -dosbench,
    td_dbtest and -dbtest), GLQuake's TD.TXT (a record of its own only where -dosbench wrote none: else its fps as
    td_fps on that one), Duke's DUKE-TIMED (DK<demo>), CPURATE.TXT, a replay's, a probe's, a live game's, a
    conformance run's and a glos command's own; and the log's signals {wc, wc_note, stats, fault, placement}."""
    p = p or {}
    sig = {"wc": None, "wc_note": "", "stats": {}, "fault": False, "placement": "?"}
    kind, recs = job["test"], []
    if kind == "glos":
        out = read(p.get("out_file"))
        word = p["glos"].split()[1]
        rec = {"test": p["want"][0], "group": "glos", "api": "glos", "prog": "GLOS", "status":
               "ok" if p.get("rc") == 0 else "FAIL", "cmd": p["glos"], "lines": out.splitlines()[:60],
               "file": p.get("out_file")}
        if word == "ver":
            rec["kernel"] = out.strip()
        if word == "pci":                           # (the display cards' lines: class 03xxxx)
            rec["display"] = [l.strip() for l in out.splitlines()
                              if re.search(r"class=03|class 03|\b03[0-9a-f]{4}\b", l)]
        rec["run"] = "%s-%02d" % (p.get("session", "S"), job["n"])
        return [rec], dict(sig, rc=p.get("rc"))
    if kind in ("glide-conform", "gl-conform"):
        path = os.path.join(jd, "summary.json") if jd else ""
        summary = json.load(open(path)) if path and os.path.exists(path) else None
        if summary is None:
            return [], dict(sig, inner_stop=["NO-JOB"])
        rec = conform_record(job, p, summary)
        rec.update(run="%s-%02d" % (p.get("session", "S"), job["n"]), mode="-")
        if job.get("bpp"):
            rec["bpp"] = job["bpp"]
        stop = [s for s in rec["unfinished"].values() if s in STOP or s in ("SETUP-ERROR",)]
        return [rec], dict(sig, inner_stop=stop)
    if not jd:
        return [], sig
    files = os.path.join(jd, "files")
    text = read(os.path.join(jd, "serial.log")) + "\n" + read(os.path.join(jd, "stdout.txt"))
    res = os.path.join(jd, "result.json")
    status = json.load(open(res)).get("status", "?") if os.path.exists(res) else "NO-JOB"
    if kind == "cpurate":
        r = parse_cpurate(read(os.path.join(files, "CPURATE.TXT")) or text)
        recs = [r] if r else []
    elif kind == "duke":
        r = parse_duke(text, "DK%d" % job["demo"])
        recs = [r] if r else []
    elif kind == "probe":
        recs = [probe_record(job, p, jd, text, status)]
    elif kind == "replay":
        recs = [replay_record(job, p, jd, text, status)]
    elif kind == "glide-game":
        recs = [{"test": p["want"][0], "group": "game-live", "api": "glide", "prog": job["game"].upper(),
                 "status": "ok" if status == "PASS" else "FAIL", "run_status": status}]
    elif os.path.exists(os.path.join(files, "RESULTS.TXT")):
        recs = report.read_results(os.path.join(files, "RESULTS.TXT"), warn or (lambda m: None))
    if kind == "glquake":
        td = parse_td(read(os.path.join(files, "TD.TXT")), "Q1D1")
        same = [r for r in recs if r.get("test") == "Q1D1"]
        for r in same:
            r["td_fps"] = td["fps"] if td else None
        if td and not same:
            recs.append(td)
    for r in recs:
        if "run" not in r:
            r.update(run=run_id(jd), mode=job["mode"] or "-")
    wc, note = parse_wc(text)
    direct = "--direct" in (p.get("runargs") or [])
    return recs, {"wc": wc, "wc_note": note, "stats": parse_stats(text, kind in ("benchgl", "glbench")),
                  "fault": bool(FAULT.search(text)), "placement": parse_placement(text, direct)}


def judge(job, jd, recs, sig, p=None):
    """(run.py's status, the verdict, stop?) Stop at CRASH, NO-JOB / NOT-PICKED-UP, HANG and TIMEOUT, at a fault in
    the log, at a job refused before it ran (SETUP: a matrix's class not the PC's), at a conformance run with one of
    those among its tests, and at a glos command that got no answer. A game is judged by its result arriving (its
    commands end with SERSAY HX-DONE 0, so CRASH means RUN.BAT never got there); CPURATE by its line; BENCHGL and
    GLBENCH by run.py's status (their own HX-DONE); ECHB by its scenes' records, a replay, a probe and a live game
    by their own record."""
    p = p or {}
    kind = job["test"]
    if p.get("setup_error"):
        return "SETUP", "refused", True
    if kind in ("glide-conform", "gl-conform"):
        bad = sig.get("inner_stop") or []
        ok = bool(recs) and recs[0].get("status") == "ok"
        status = bad[0] if bad else "PASS" if recs else "NO-JOB"
        return status, "ok" if ok else "FAIL" if recs else "no result", bool(bad)
    if kind == "glos":
        rc = sig.get("rc")
        return ("PASS" if rc == 0 else "NO-JOB" if rc in (255, -1, None) else "FAIL"), \
            ("ok" if rc == 0 else "FAIL"), rc in (255, -1, None)
    res = os.path.join(jd, "result.json") if jd else ""
    status = json.load(open(res)).get("status", "?") if os.path.exists(res) else "NO-JOB"
    if kind in ("benchgl", "glbench"):
        ok = status == "PASS" and bool(recs)
    elif kind in ("probe", "replay", "glide-game"):
        ok = status == "PASS" and bool(recs) and all(r.get("status") == "ok" for r in recs)
    elif kind in PIECES or kind == "echb":
        want = p.get("want") or ["%s-%s" % (TIDS[kind], piece) for piece in PIECES.get(kind, ())]
        ok = bool(want) and all(any(r.get("test") == t and r.get("status") == "ok" for r in recs) for t in want)
    else:
        want = "CPURATE" if kind == "cpurate" else "DK%d" % job["demo"] if kind == "duke" else tid_of(job)
        ok = any(r.get("test") == want and r.get("status") == "ok" for r in recs)
    stop = status in STOP or sig["fault"]
    return status, ("ok" if ok else "FAULT" if sig["fault"] else "no result" if not recs else "FAIL"), stop


def sha12(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:12] if path and os.path.exists(path) else None


def git_rev(path):
    """A checkout's commit, short, with -dirty when its tracked files differ; None where it isn't one."""
    try:
        rev = subprocess.run(["git", "-C", path, "describe", "--always", "--dirty", "--abbrev=7"], capture_output=True,
                             text=True, timeout=30).stdout.strip()
        return rev or None
    except (OSError, subprocess.TimeoutExpired):
        return None


def annotate(recs, job, p, jd, sig, ctx):
    """Each record's session fields: pc, bpp, wc, drain_ms and stat_fps (the run's DGL-STAT means), env, build (the
    binary's sha256, 12 digits: the program's own build id stays as prog_build), session, source, job (its
    directory under RetroGPU), when, and the matrix's note; placement (system, machine, direct or ?), kernel (glos
    ver before the job), the RetroGPU and GLOSBench commits, and the job's step, label, spec and class where the
    matrix gives them. The card comes at flush()."""
    when = time.strftime("%Y-%m-%d %H:%M")
    for r in recs:
        if "build" in r:
            r["prog_build"] = r.pop("build")
        lines = sig["stats"].get(r.get("mode") if job["test"] in ("benchgl", "glbench") else None, [])
        r.update(stat_means(lines))
        rel = None
        if jd:
            rel = os.path.relpath(jd, V()["RETROGPU"]) if not os.path.relpath(jd, V()["RETROGPU"]).startswith("..") \
                else jd
        r.update(pc=ctx["pc"], wc=sig["wc"] or r.get("wc") or "?", env=p["env"],
                 build=p.get("build_sha") or ctx["builds"].get(p.get("main") or MAIN.get(job["test"])),
                 session=ctx["session"],
                 source=ctx["source"], when=when, job=rel)
        if job["bpp"]:
            r["bpp"] = job["bpp"]
        if ctx.get("note"):
            r["note"] = ctx["note"]
        for k in ("placement",):
            if sig.get(k) and sig[k] != "?" or k not in r:
                r[k] = sig.get(k, "?")
        for k in ("kernel", "rgpu", "glosbench", "spec", "class"):
            if ctx.get(k) and k not in r:
                r[k] = ctx[k]
        for k in ("step", "label"):
            if job.get(k) is not None:
                r[k] = job[k]


def flush(pending, card, out):
    """Write held records with the session's card (a program's own H-line card, where it differs, as card_h)."""
    for r in pending:
        if r.get("card") and r["card"] != card:
            r["card_h"] = r["card"]
        r["card"] = card
    n = report.append_records(pending, out)
    del pending[:]
    return n


def glos_cmd(pc, command, timeout=60):
    """One of GLOS's commands over SSH (RetroGPU's tools/bench/glosssh.py: the PC's ssh address and key from
    bench.toml), its connection closed after: (exit code, what it said). 255: no answer."""
    if not pc or not pc.get("ssh"):
        return 255, "session: the PC has no ssh address (bench.toml: ssh)\n"
    sys.path.insert(0, os.path.join(V()["RETROGPU"], "tools", "bench"))
    import glosssh
    g = glosssh.Glos(pc["ssh"], pc.get("ssh_key") or os.environ.get("GLOS_KEY", "~/GLOS/tests/keys/client"))
    try:
        rc, out, err = g.ssh(command, timeout=timeout)
    finally:
        g.close()
    return rc, out + err


def rom_strings(data, n=8):
    """A video BIOS's own words: the printable runs of its first 64 KB that name it (BIOS, a version, a part number,
    a copyright), else its longest runs, the first n."""
    runs = [r.decode("ascii").strip() for r in re.findall(rb"[\x20-\x7e]{10,}", data[:0x10000])]
    named = [r for r in runs if re.search(r"(?i)bios|version|\bver\b|\bv\d|copyright|\(c\)|p/n|\brev", r)]
    return (named or sorted(runs, key=len, reverse=True))[:n]


def archive_rom(path, card, pcname, session, dest):
    """A ROMDUMP image kept: <dest>/<card>-<sha256's first 8>.bin (once per image) and its .json (the card, PC,
    session, sha256, size, the BIOS's own words); the .json's contents."""
    data = open(path, "rb").read()
    sha = hashlib.sha256(data).hexdigest()
    slug = re.sub(r"[^A-Za-z0-9]+", "-", str(card or "card")).strip("-").lower()
    os.makedirs(dest, exist_ok=True)
    base = os.path.join(dest, "%s-%s" % (slug, sha[:8]))
    if not os.path.exists(base + ".bin"):
        with open(base + ".bin", "wb") as f:
            f.write(data)
    info = {"card": card, "pc": pcname, "session": session, "sha256": sha, "size": len(data),
            "strings": rom_strings(data), "file": base + ".bin"}
    json.dump(info, open(base + ".json", "w"), indent=1)
    return info


def execute(job, p, bins, pcname, sdir, verbose, pc=None):
    """Run one job; (its directory or None, the runner's exit status, its log). The directory is the one run.py's
    last line names (bench.sh's run.py prints it too), else the newest of the job's name since it started. A
    conformance run's directory is the session's own (NN-NAME/, its runner's summary.json copied there); a glos
    command's output goes beside its log. A probe with mtrr = lfb runs between `glos mtrr lfb on` and `glos mtrr lfb
    off` (the latter only when the former turned it on: a range the BIOS set stays), `glos mtrr` listed first."""
    rg, t0 = V()["RETROGPU"], time.time()
    log = os.path.join(sdir, "%02d-%s.log" % (job["n"], p["name"]))
    runner = p.get("runner", "runpy")
    if p.get("setup_error"):
        with open(log, "w") as f:
            f.write("session: refused: %s\n" % p["setup_error"])
        return None, 2, log
    if runner == "glos":
        rc, said = glos_cmd(pc, p["glos"])
        p["rc"], p["out_file"] = rc, os.path.join(sdir, "%02d-%s.txt" % (job["n"], p["name"]))
        for path in (log, p["out_file"]):
            with open(path, "w") as f:
                f.write(said)
        if verbose:
            print("    " + said.replace("\n", "\n    "), flush=True)
        return None, rc, log
    if p.get("mtrr"):
        _, p["mtrr_before"] = glos_cmd(pc, "glos mtrr")
        _, p["mtrr_said"] = glos_cmd(pc, "glos mtrr %s on" % p["mtrr"])
    env = None
    if runner == "duke":
        cmd, env = p["cmd"], dict(os.environ, **p["denv"])
    elif runner == "tool":
        cmd, env = p["tool"], dict(os.environ, **p.get("tool_env", {}))
        if os.path.exists(p["summary"]):
            os.remove(p["summary"])             # (the runner's summary of an earlier run isn't this one's)
    else:
        cmd = [sys.executable, os.path.join(rg, "tools", "bench", "run.py")] + runpy_args(p, bins)
    try:
        with open(log, "w") as f:
            if p.get("mtrr"):
                f.write("session: glos mtrr: %s\nsession: glos mtrr %s on: %s\n" % (
                    p["mtrr_before"].strip(), p["mtrr"], p["mtrr_said"].strip()))
            proc = subprocess.Popen(cmd, cwd=rg, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                    errors="replace")
            for line in proc.stdout:
                f.write(line)
                if verbose:
                    print("    " + line, end="", flush=True)
            rc = proc.wait()
    finally:
        if p.get("mtrr") and "is on for" in (p.get("mtrr_said") or ""):
            _, p["mtrr_after"] = glos_cmd(pc, "glos mtrr %s off" % p["mtrr"])
            with open(log, "a") as f:
                f.write("session: glos mtrr %s off: %s\n" % (p["mtrr"], p["mtrr_after"].strip()))
    if runner == "tool":
        jd = os.path.join(sdir, "%02d-%s" % (job["n"], p["name"]))
        os.makedirs(jd, exist_ok=True)
        if os.path.exists(p["summary"]):
            with open(p["summary"]) as src, open(os.path.join(jd, "summary.json"), "w") as dst:
                dst.write(src.read())
        return jd, rc, log
    found = re.findall(r"^bench: \S+ \S+ \(\d+ files \w+\) -> (.+?)\s*$", read(log), re.M)
    jd = found[-1] if found else None
    if not jd:
        cands = [d for d in glob.glob(os.path.join(rg, "out", "bench", pcname, p["name"] + "-*"))
                 if os.path.getmtime(d) >= t0 - 2]
        jd = max(cands, key=os.path.getmtime) if cands else None
    for f in p.get("prune", []) if jd else []:      # (the big files run.py copied in: the root disk is shared)
        if os.path.isfile(os.path.join(jd, f)):
            os.remove(os.path.join(jd, f))
    return jd, rc, log


def figure(r):
    """A record's figure for the summary line: its metric, else a probe's clocks, a conformance run's count, a
    replay's frames, a glos command's first line."""
    key, unit = report.metric(r.get("test", ""))
    if isinstance(r.get(key), float):
        return "%s %s %s" % (r.get("test", "S"), report.fmt(r.get(key)), unit)
    if r.get("group") == "conform":
        return "%s %d/%d" % (r["test"], r.get("passed", 0), r.get("tests", 0))
    if r.get("group") == "replay" and "frames_n" in r:
        return "%s %d/%d frames" % (r["test"], r["frames_ok"], r["frames_n"])
    if r.get("group") == "probe":
        mhz = " ".join("%s %.3f" % (k[:-4], r[k]) for k in ("core_mhz", "mem_mhz", "pixel_mhz") if k in r)
        return "%s %s%s" % (r["test"], r.get("status"), " (" + mhz + " MHz)" if mhz else "")
    if r.get("group") == "glos":
        return "%s %s" % (r["test"], (r.get("lines") or [""])[0][:60])
    return "%s %s" % (r.get("test", "S"), r.get("status", "-"))


def line_of(recs, sig, limit=3):
    """A job's figures for its summary line: each record's test and figure, the first few."""
    figs = [figure(r) for r in recs[:limit]]
    if len(recs) > limit:
        figs.append("+%d more" % (len(recs) - limit))
    allm = stat_means([d for v in sig["stats"].values() for d in v])
    return "%s; wc=%s drain=%s stat_fps=%s at=%s" % (", ".join(figs) or "no records", sig["wc"] or "?",
                                                     "%.0f ms/s" % allm["drain_ms"] if allm else "-",
                                                     allm.get("stat_fps", "-"), sig.get("placement", "?"))


def cmd_session(a):
    m = json.load(open(a.matrix))
    pcname = m.get("pc") or sys.exit("session: the matrix names no pc")
    pc = bench_pcs().get(pcname)
    if pc is None:
        sys.exit("session: no PC %s in RetroGPU's tools/bench/bench.toml or bench.local.toml" % pcname)
    session = a.session or time.strftime("%Y%m%d-%H%M%S")
    bins = binaries(a.cpurate)
    jobs = expand(m)
    run = chosen(jobs, a.only, a.start, getattr(a, "step", None))
    source = m.get("source") or ("loopa" if pcname.startswith("vbench-") else "bench")   # (an emulated PC's: apart)
    out = report.results_file(pcname, source, a.results or report.RESULTS)
    stage = os.path.join(ROOT, "build", "session", pcname, session)
    plans = [plan(j, m, pc, pcname, session, stage) for j in run]
    print("session %s on %s (%s): %d of %d jobs; records to %s" % (session, pcname, m.get("card") or pc.get("card"),
                                                                   len(run), len(jobs), out))
    gone = {i for i, p in enumerate(plans) if any(not os.path.exists(path_of(p, bins, f)) for f in p["need"])}
    missing = sorted({path_of(p, bins, f) for i, p in enumerate(plans) if not p["optional"] for f in p["need"]
                      if not os.path.exists(path_of(p, bins, f))})
    skipping = [run[i]["n"] for i in sorted(gone) if plans[i]["optional"]]
    if a.dry_run:
        print("\n".join(show(run, plans, bins, len(jobs))))
        if missing:
            print("session: missing (a real run stops before its first job): %s" % ", ".join(missing))
        if skipping:
            print("session: optional jobs %s skipped: their builds are missing" % ", ".join(map(str, skipping)))
        return 0
    if missing:
        sys.exit("session: missing %s" % ", ".join(missing))
    sdir = os.path.join(ROOT, "out", "sessions", "%s-%s" % (pcname, session))
    os.makedirs(sdir, exist_ok=True)
    builds = {f: sha12(path_of(p, bins, f)) for p in plans for f in p["need"] + [p.get("main") or ""] if f}
    for p in plans:                                 # (each job's own: a job's `bins` puts another build under the same
        f = p.get("main") or MAIN.get(p["kind"])    # name, as the PROF GLQuake pass's QDOSDGL.EXE: by name alone
        if f:                                       # every GLQuake record took that one's, fleet visit 1, 2026-12-18)
            p["build_sha"] = sha12(path_of(p, bins, f))
    ctx = {"pc": pcname, "session": session, "source": source, "note": m.get("note"), "builds": builds,
           "rgpu": git_rev(V()["RETROGPU"]), "glosbench": git_rev(ROOT), "spec": m.get("spec"),
           "class": m.get("class")}
    manifest = {"session": session, "pc": pcname, "matrix": m, "matrix_file": os.path.abspath(a.matrix),
                "results": out, "rgpu": ctx["rgpu"], "glosbench": ctx["glosbench"], "jobs": []}
    card, pending, written, stopped = m.get("card"), [], 0, None
    roms = m.get("rom_dir") or os.environ.get("FLEET_ROMS") or os.path.expanduser("~/bench-archive/fleet-roms")
    for i, (j, p) in enumerate(zip(run, plans)):
        head = "[%2d/%d] %-8s %-17s %-4s " % (j["n"], len(jobs), j["test"], j["mode"] or "-", j["bpp"] or "-")
        if i in gone:                               # (an optional job whose build isn't there)
            print(head + "skipped: %s missing" % ", ".join(f for f in p["need"]
                                                           if not os.path.exists(path_of(p, bins, f))), flush=True)
            manifest["jobs"].append({"n": j["n"], "test": j["test"], "name": p["name"], "status": "SKIP"})
            continue
        print(head + ("" if not a.verbose else "\n"), end="", flush=True)
        p["session"] = session
        ctx["kernel"] = None
        if pc.get("ssh") and source == "bench":     # (the kernel the job ran on: glos ver before it)
            rc, said = glos_cmd(pc, "glos ver", timeout=30)
            ctx["kernel"] = said.strip() if rc == 0 else None
        jd, rc, log = execute(j, p, bins, pcname, sdir, a.verbose, pc)
        recs, sig = job_records(j, jd, warn=lambda msg: print("\n  " + msg, end=""), p=p)
        status, word, stop = judge(j, jd, recs, sig, p)
        if p.get("keep") and jd:
            for f in p["keep"]:
                src = os.path.join(jd, "files", f)
                if os.path.exists(src):
                    info = archive_rom(src, m.get("card") or card or pc.get("card"), pcname, session, roms)
                    for r in recs:
                        r.update(rom_sha256=info["sha256"], rom_size=info["size"], rom_file=info["file"],
                                 rom_strings=info["strings"])
        annotate(recs, j, p, jd, sig, ctx)
        if card is None and j["test"] in ("benchgl", "glbench"):
            card = next((r["card"] for r in recs if r.get("card")), None)    # (the batch's first H line)
        pending += recs
        if card:
            written += flush(pending, card, out)
        where = (os.path.relpath(jd, V()["RETROGPU"]) if not os.path.relpath(jd, V()["RETROGPU"]).startswith("..")
                 else jd) if jd else "no job directory" if p.get("runner") != "glos" else log
        print("%-9s %-9s %s -> %s" % (status, word, line_of(recs, sig), where), flush=True)
        manifest["jobs"].append({"n": j["n"], "test": j["test"], "mode": j["mode"], "bpp": j["bpp"], "demo": j["demo"],
                                 "step": j.get("step"), "name": p["name"], "status": status, "verdict": word,
                                 "runner_rc": rc, "records": len(recs), "dir": jd, "log": log,
                                 "placement": sig.get("placement"), "kernel": ctx.get("kernel")})
        json.dump(manifest, open(os.path.join(sdir, "session.json"), "w"), indent=1)
        if stop:
            stopped = j["n"]
            print("session: stopped at job %d (%s%s): see %s; --from %d --session %s goes on after a check" % (
                j["n"], status, ", a fault in its log" if sig["fault"] else "", jd or log, j["n"] + 1, session))
            break
    if pending:                                     # (no H line: any program's, else bench.toml's card)
        card = card or next((r["card"] for r in pending if r.get("card")), None) or pc.get("card", "?")
        written += flush(pending, card, out)
    print("session %s: %d new records (card %s) in %s; jobs in %s" % (session, written, card, out,
                                                                       os.path.join(sdir, "session.json")))
    return 1 if stopped else 0


# ---- provision ------------------------------------------------------------
def provision_checks(pc, m=None):
    """(what, DOS path) a session needs on the PC: each game's data in its folder (the games folder's, or one the
    matrix's or the PC's game_dirs names), DOSBench's scenes. With a matrix, only what its jobs use."""
    kinds = {j.get("test") for j in m["jobs"]} if m else None
    checks = []
    if pc.get("games") or pc.get("game_dirs") or (m or {}).get("game_dirs"):
        for sub, f, kind in GAME_DATA:
            if kinds is None or kind in kinds:
                try:
                    checks.append((kind, "%s\\%s" % (game_path(pc, sub, m), f)))
                except SystemExit:              # (no games folder, and this game not among game_dirs)
                    pass
    return checks + ([("benchgl", data_dir(m or {}, pc) + "\\CITY.DBS")] if kinds is None or "benchgl" in kinds else [])


def provision_cmds(checks):
    """A DIR job: each needed file listed (DIR.TXT) and said to be there or not (PROV.TXT)."""
    cmds = []
    for _, path in checks:
        cmds += ["IF EXIST %s ECHO have %s>> C:\\OUT\\PROV.TXT" % (path, path),
                 "IF NOT EXIST %s ECHO missing %s>> C:\\OUT\\PROV.TXT" % (path, path),
                 "DIR %s >> C:\\OUT\\DIR.TXT" % path]
    return cmds + ["SERSAY HX-DONE 0"]


def install_cmds(data):
    """DOSBench's scenes (sent to TEST) copied to data, its folders made one level at a time."""
    parts, cmds = data.split("\\"), []
    for i in range(2, len(parts) + 1):
        cmds.append("IF NOT EXIST %s\\NUL MD %s" % ("\\".join(parts[:i]), "\\".join(parts[:i])))
    return cmds + ["COPY C:\\TEST\\*.DBS %s > NUL" % data, "DIR %s > C:\\OUT\\DATA.TXT" % data, "SERSAY HX-DONE 0"]


def cmd_provision(a):
    pc = bench_pcs().get(a.pc) or sys.exit("provision: no PC %s in RetroGPU's bench.toml" % a.pc)
    rg = V()["RETROGPU"]
    m = json.load(open(a.matrix)) if getattr(a, "matrix", None) else None
    checks = provision_checks(pc, m)
    cmd = [sys.executable, os.path.join(rg, "tools", "bench", "run.py"), "--pc", a.pc, "--name", "dosbench-prov",
           "--timeout", "300", "--extender", "dos4gw"]
    for c in provision_cmds(checks):
        cmd += ["--cmd", c]
    if not pc.get("games") and not pc.get("game_dirs") and not (m or {}).get("game_dirs"):
        print("provision: %s has no games folder (bench.toml: games): only BENCHGL and CPURATE can run there" % a.pc)
    if a.dry_run:
        print(shlex.join(cmd))
        return 0
    t0 = time.time()
    subprocess.run(cmd, cwd=rg)
    jds = [d for d in glob.glob(os.path.join(rg, "out", "bench", a.pc, "dosbench-prov-*")) if os.path.getmtime(d) >= t0 - 2]
    said = read(os.path.join(max(jds, key=os.path.getmtime), "files", "PROV.TXT")) if jds else ""
    have = {l.split(" ", 1)[1].strip().upper() for l in said.splitlines() if l.startswith("have ")}
    if not said:
        sys.exit("provision: no PROV.TXT came back from %s" % a.pc)
    lacking = [(k, p) for k, p in checks if p.upper() not in have]
    for k, p in checks:
        print("  %-8s %-7s %s" % (k, "have" if (k, p) not in lacking else "MISSING", p))
    games = [(k, p) for k, p in lacking if k != "benchgl"]
    if games:
        print("provision: the owner's copies are needed (commercial data: no job copies it); put each file above, "
              "as the retail game installs it, at the path shown (its folder's other files with it)")
    if any(k == "benchgl" for k, _ in lacking) and not a.check:
        data, dbs = data_dir(m or {}, pc), sorted(glob.glob(os.path.join(ROOT, "build", "data", "*.DBS")))
        cmd = [sys.executable, os.path.join(rg, "tools", "bench", "run.py"), "--pc", a.pc, "--name", "dosbench-data",
               "--timeout", "1800", "--extender", "dos4gw"]
        for f in dbs:
            cmd += ["--file", "%s=%s" % (f, os.path.basename(f).upper())]
        for c in install_cmds(data):
            cmd += ["--cmd", c]
        print("provision: DOSBench's scenes to %s" % data, flush=True)
        return subprocess.run(cmd, cwd=rg).returncode
    return 0 if not lacking else 1


# ---- selftest ---------------------------------------------------------------
TESTDATA = os.path.join(HERE, "testdata", "session")


def selftest():
    """The matrix expansion and its dry-run commands (a PC whose TEST and OUT are under C:\\BENCH), each output
    parser and the stop rule on tools/testdata/session's job directories; failures."""
    bad = []

    def check(what, good, detail=""):
        if not good:
            bad.append(what + (": " + detail if detail else ""))
    m = json.load(open(os.path.join(TESTDATA, "matrix.json")))
    pc = {"card": "nv30", "base": "BENCH", "games": "C:\\GAMES", "sersay": "test"}
    jobs = expand(m)
    got = [(j["n"], j["test"], j["mode"], j["bpp"], j["demo"]) for j in jobs]
    want = [(1, "cpurate", None, None, None), (2, "benchgl", "640x480,1024x768", 16, None),
            (3, "benchgl", "640x480,1024x768", 32, None), (4, "glquake", "640x480", 16, None),
            (5, "glquake", "1024x768", 16, None), (6, "quake2", "320x240", 16, None), (7, "quake2", "1024x768", 16, None),
            (8, "fw1", "800x600", 16, None), (9, "fw1h", "800x600", 32, None), (10, "prboom", "640x480", 16, None),
            (11, "duke", "640x480", 16, 1), (12, "duke", "640x480", 16, 2)]
    check("expansion", got == want, "%s" % got)
    check("--only and --from", [j["n"] for j in chosen(jobs, "glquake,duke", 5)] == [5, 11, 12])
    with tempfile.TemporaryDirectory() as stage:
        plans = [plan(j, m, pc, "testpc", "S1", stage) for j in jobs]
        text = "\n".join(show(jobs, plans, binaries("/x/CPURATE.EXE"), len(jobs)))
    lines = text.splitlines()
    for frag in ("[ 1/12] cpurate", "--pc testpc --name ses-cpurate", "--cmd 'C:\\TEST\\CPURATE.EXE > C:\\OUT\\CPURATE.TXT'",
                 "/x/CPURATE.EXE=CPURATE.EXE", "BGL.ARG: --tests S1TEXP,S2M16 --data C:\\BENCH\\TEST\\DBDATA --secs 2 "
                 "--modes 640x480,1024x768 --session S1", "--set DGL_COLOR_BITS=32",
                 "Q1D1.RSP: -width 1024 -height 768 -nosound -nocdaudio -nolan +timedemo demo1 -tdquit "
                 "-tdresult C:/BENCH/OUT/TD.TXT -dosbench C:/BENCH/OUT Q1D1", "--cmd C: --cmd 'CD \\GAMES\\QUAKE'",
                 "--cmd 'C:\\TEST\\QDOSDGL.EXE @C:\\TEST\\Q1D1.RSP' --cmd 'SERSAY HX-DONE 0'",
                 "Q2D1.RSP: +set gl_mode 6 +set s_initsound 0", "+set td_dbdir C:/BENCH/OUT +set td_dbtest Q2D1 "
                 "+demomap demo1.dm2", "--cmd 'COPY C:\\TEST\\GAMEX86.DXE BASEQ2\\GAMEX86.DXE > NUL'",
                 "FW1.RSP: -nosound -novsync -fixed -autopilot -frames 3000 -mode 800x600 -colour 16 -dbtest FW1",
                 "FW1H.RSP: -nosound -novsync -fixed -autopilot -frames 3000 -mode 800x600 -colour 32 -detail high "
                 "-zoom 2 -dbtest FW1H", "--set SDL_AUDIO_DRIVER=dummy", "--set LFN=n",
                 "PBD1.RSP: -iwad DOOM2.WAD -vidmode gl -width 640 -height 480 -nosound -timedemo demo1 -dosbench "
                 "C:/BENCH/OUT PBD1", "BPP=16 DOSENV='DGL_STATS=1 DGL_VSYNC=0 MY_VAR=2' EXTRA=-dkfixed HEIGHT=480 "
                 "VIDMODE=gl WIDTH=640", "bench.sh testpc 2"):
        check("dry run has %r" % frag, frag in text)
    runs = [l for l in lines if "tools/bench/run.py" in l]
    check("every run.py job sets DGL_STATS=1 DGL_VSYNC=0 and MY_VAR=2", len(runs) == 10 and all(
        "--set DGL_STATS=1" in l and "--set DGL_VSYNC=0" in l and "--set MY_VAR=2" in l for l in runs))
    check("16-bit games say DGL_COLOR_BITS=16", "--set DGL_COLOR_BITS=16" in lines[lines.index(
        next(l for l in lines if l.startswith("[ 4/12]"))) + 1])
    fw_runs = [l for l in runs if "FWHEEL.EXE" in l]
    check("Fifth Wheel's jobs set DGK_SERIAL=1 (dgk's log on serial), the others don't",
          len(fw_runs) == 2 and all("--set DGK_SERIAL=1" in l for l in fw_runs) and
          not any("DGK_SERIAL" in l for l in runs if l not in fw_runs))
    # Fifth Wheel's FW3 and FW3H, the mission's highlights: their response files, environment and verdict
    fwm = {"jobs": [{"test": "fw3"}, {"test": "fw3h", "res": "800x600", "bpp": 32}]}
    fwj = expand(fwm)
    check("FW3 expansion", [(j["n"], j["test"], j["mode"], j["bpp"]) for j in fwj] ==
          [(1, "fw3", "640x480", 16), (2, "fw3h", "800x600", 32)], "%s" % fwj)
    with tempfile.TemporaryDirectory() as stage:
        fwp = [plan(j, fwm, pc, "testpc", "S1", stage) for j in fwj]
        fwt = "\n".join(show(fwj, fwp, binaries("/x/CPURATE.EXE"), len(fwj)))
    for frag in ("FW3.RSP: -nosound -novsync -fixed -job 6:0:0 -autojob -highlights -mode 640x480 -colour 16 "
                 "-dbtest FW3", "FW3H.RSP: -nosound -novsync -fixed -job 6:0:0 -autojob -highlights -mode 800x600 "
                 "-colour 32 -detail high -dbtest FW3H", "--cmd 'SERSAY HX-START FW3H'",
                 "--cmd 'C:\\TEST\\FWHEEL.EXE @C:\\TEST\\FW3H.RSP'", "=WORLDHI.PAK"):
        check("FW3 dry run has %r" % frag, frag in fwt)
    check("FW3 and FW3H set DGK_SERIAL=1 and SDL_AUDIO_DRIVER=dummy",
          all(q["env"].get("DGK_SERIAL") == "1" and q["env"].get("SDL_AUDIO_DRIVER") == "dummy" for q in fwp))
    three = [{"test": "FW3H-" + k, "status": "ok"} for k in ("couple", "town", "dock")]
    check("FW3H judged ok on its three pieces", judge(fwj[1], None, three, {"fault": False})[1] == "ok")
    check("FW3H not ok without its dock", judge(fwj[1], None, three[:2], {"fault": False})[1] == "FAIL")
    check("FW3H not ok on FW3's pieces", judge(fwj[1], None, [dict(r, test=r["test"].replace("FW3H", "FW3"))
                                                              for r in three], {"fault": False})[1] == "FAIL")
    try:
        expand({"jobs": [{"test": "quake2", "res": "1280x1024"}]})
        check("Quake 2 refuses a size it has no gl_mode for", False)
    except SystemExit:
        pass
    # parsers and the stop rule on the fixture job directories
    j = {"test": "benchgl", "mode": "640x480,1024x768", "bpp": 16, "demo": None}
    recs, sig = job_records(j, os.path.join(TESTDATA, "job-benchgl"))
    by = {(r["test"], r["mode"]): r for r in recs}
    check("BENCHGL records", sorted(by) == [("S1TEXP", "1024x768"), ("S1TEXP", "640x480"), ("S2M16", "1024x768"),
                                            ("S2M16", "640x480")], "%s" % sorted(by))
    m640 = stat_means(sig["stats"].get("640x480", []))
    check("DGL-STAT by mode, two seconds left out", m640 == {"stat_fps": 100.0, "drain_ms": 300.0, "stat_n": 2} and
          stat_means(sig["stats"].get("1024x768", []))["drain_ms"] == 500.0, "%s %s" % (m640, sig["stats"]))
    check("DGL-WC on", sig["wc"] == "on" and sig["wc_note"].startswith("e0000000"), "%s" % sig)
    check("BENCHGL judged ok", judge(j, os.path.join(TESTDATA, "job-benchgl"), recs, sig) == ("PASS", "ok", False))
    j = {"test": "glquake", "mode": "640x480", "bpp": 16, "demo": None}
    recs, sig = job_records(j, os.path.join(TESTDATA, "job-glquake"))
    check("GLQuake: TD.TXT on the -dosbench record", len(recs) == 1 and recs[0]["test"] == "Q1D1" and
          recs[0]["td_fps"] == 55.29 and recs[0]["fps"] == 55.3, "%s" % recs)
    check("a game's DGL-STAT lines all its own", stat_means(sig["stats"].get(None, [])) ==
          {"stat_fps": 55.0, "drain_ms": 20.0, "stat_n": 3}, "%s" % sig["stats"])
    check("DGL-WC none", sig["wc"] == "none" and sig["wc_note"] == "no MTRR (a 486)", "%s" % sig)
    recs, sig = job_records(j, os.path.join(TESTDATA, "job-tdonly-1796825597"))
    td = recs[0] if len(recs) == 1 else {}
    check("TD.TXT alone", (td.get("test"), td.get("demo"), td.get("frames"), td.get("secs"), td.get("fps"), td.get("run"),
                           td.get("mode")) == ("Q1D1", "demo1", 969.0, 17.526, 55.29, "%08x" % 1796825597, "640x480"),
          "%s" % recs)
    j = {"test": "duke", "mode": "640x480", "bpp": 16, "demo": 1}
    recs, sig = job_records(j, os.path.join(TESTDATA, "job-duke-1796900000"))
    check("DUKE-TIMED", len(recs) == 1 and recs[0]["test"] == "DK1" and recs[0]["fps"] == 116.41 and
          recs[0]["frames"] == 4471 and recs[0]["secs"] == 38.408 and recs[0]["run"] == "%08x" % 1796900000 and
          recs[0]["mode"] == "640x480", "%s" % recs)
    check("Duke judged ok", judge(j, os.path.join(TESTDATA, "job-duke-1796900000"), recs, sig)[1:] == ("ok", False))
    j = {"test": "cpurate", "mode": None, "bpp": None, "demo": None}
    recs, sig = job_records(j, os.path.join(TESTDATA, "job-cpurate"))
    check("CPURATE", len(recs) == 1 and recs[0]["rating"] == 49.0 and recs[0]["front"] == 28179260.0 and
          recs[0]["ref"] == "provisional" and recs[0]["mode"] == "-", "%s" % recs)
    j = {"test": "fw1", "mode": "800x600", "bpp": 16, "demo": None}
    recs, sig = job_records(j, os.path.join(TESTDATA, "job-crash"))
    check("a fault stops the batch", judge(j, os.path.join(TESTDATA, "job-crash"), recs, sig) == ("PASS", "FAULT", True))
    check("no job directory stops it", judge(j, None, [], {"fault": False}) == ("NO-JOB", "no result", True))
    # annotate and flush: the session's fields, the card over the program's own
    p = {"env": {"DGL_STATS": "1"}}
    recs, sig = job_records({"test": "glquake", "mode": "640x480", "bpp": 32, "demo": None},
                            os.path.join(TESTDATA, "job-glquake"))
    annotate(recs, {"test": "glquake", "bpp": 32}, p, os.path.join(V()["RETROGPU"], "out", "bench", "x", "y-1"), sig,
             {"pc": "testpc", "session": "S1", "source": "bench", "builds": {"QDOSDGL.EXE": "0123456789ab"}})
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "testpc.jsonl")
        n = flush(list(recs), "GeForce_7600_GT_rev161_256MB", out) + flush(list(recs), "GeForce_7600_GT_rev161_256MB", out)
        r = json.loads(open(out).readline())
    check("annotated record", n == 1 and r["card"] == "GeForce_7600_GT_rev161_256MB" and
          r["card_h"] == "MGA-G400/G450_rev5_16MB" and r["bpp"] == 32 and r["wc"] == "none" and r["drain_ms"] == 20.0
          and r["build"] == "0123456789ab" and r["prog_build"] == "1.09" and r["session"] == "S1" and
          r["job"] == os.path.join("out", "bench", "x", "y-1") and r["env"] == {"DGL_STATS": "1"}, "%s" % r)
    fleet = selftest_fleet(check)
    for b in bad:
        print("session selftest: %s" % b)
    print("session selftest: %d jobs expanded (%d of the fleet's kinds), parsers on %d job directories, %d failures" % (
        len(jobs) + fleet, fleet, len(glob.glob(os.path.join(TESTDATA, "job-*"))), len(bad)))
    return 1 if bad else 0


def selftest_fleet(check):
    """The fleet's kinds (docs/fleet.md): their expansion and dry-run commands, the step filter, game_dirs, the
    probes', replays', conformance runs' and glos commands' records, placement, the clock lines, a ROM kept, and the
    stop rule. Returns how many jobs were expanded."""
    pc = {"card": "radeon", "base": "BENCH", "games": "C:\\GAMES", "sersay": "test"}
    m = {"pc": "testpc", "card": "Radeon 7000 VE", "class": "radeon", "game_dirs": {"QUAKE": "C:\\TEST\\QUAKE"},
         "jobs": [{"test": "glos", "cmds": ["glos ver", "glos pci"], "step": 1},
                  {"test": "probe", "exe": "DPROBE.EXE", "sysvm": True, "keep": "VIDEOROM.BIN", "step": 1},
                  {"test": "probe", "exe": "DWC.EXE", "mtrr": "lfb", "label": "wc", "step": 4},
                  {"test": "gl-conform", "bpp": [16, 32], "tests": ["t01"], "step": 5},
                  {"test": "glide-conform", "tests": ["t01"], "step": 5},
                  {"test": "replay", "step": 5},
                  {"test": "replay", "game": "gta", "speed": True, "step": 6},
                  {"test": "glbench", "preset": ["default", "high"], "step": 6},
                  {"test": "echb", "presets": ["low", "high"], "step": 6},
                  {"test": "halflife", "step": 6},
                  {"test": "prboom", "vidmode": 8, "step": 6},
                  {"test": "glquake", "res": "320x240", "step": 6},
                  {"test": "glide-game", "game": "sr", "exit_after": 2000, "step": 8},
                  {"test": "glquake", "optional": True, "bins": {"QDOSDGL.EXE": "/nowhere/QDOSDGL.EXE"}, "step": 6}]}
    jobs = expand(m)
    got = [(j["n"], j["test"], j["mode"], j["bpp"], j.get("preset") or j.get("game") or j.get("exe") or j.get("cmd"))
           for j in jobs]
    want = [(1, "glos", None, None, "glos ver"), (2, "glos", None, None, "glos pci"), (3, "probe", None, None, "DPROBE.EXE"),
            (4, "probe", None, None, "DWC.EXE"), (5, "gl-conform", None, 16, None), (6, "gl-conform", None, 32, None),
            (7, "glide-conform", None, None, None), (8, "replay", None, None, "sr"), (9, "replay", None, None, "gta"),
            (10, "replay", None, None, "gta"), (11, "glbench", "640x480", 16, "default"),
            (12, "glbench", "1024x768", 32, "high"), (13, "echb", "640x480", 16, "low"), (14, "echb", "640x480", 16, "high"),
            (15, "halflife", "640x480", 16, None), (16, "prboom", "640x480", 16, None), (17, "glquake", "320x240", 16, None),
            (18, "glide-game", None, None, "sr"), (19, "glquake", "640x480", 16, None)]
    check("fleet expansion", got == want, "%s" % got)
    check("--step 1-4", [j["n"] for j in chosen(jobs, steps="1-4")] == [1, 2, 3, 4])
    check("--step 5,8 and --only", [j["n"] for j in chosen(jobs, "replay,glide-game", steps="5,8")] == [8, 9, 18])
    for bad in ({"test": "glos", "cmd": "glos reboot"}, {"test": "glos", "cmd": "glos mtrr lfb on"},
                {"test": "glbench", "preset": "ultra"}, {"test": "echb", "scenes": ["orbit"]}, {"test": "probe"},
                {"test": "replay", "game": "nfs"}):
        try:
            expand({"jobs": [bad]})
            check("refused: %s" % bad, False)
        except SystemExit:
            pass
    bins = binaries("/x/CPURATE.EXE")
    with tempfile.TemporaryDirectory() as stage:
        plans = [plan(j, m, pc, "testpc", "S1", stage) for j in jobs]
        text = "\n".join(show(jobs, plans, bins, len(jobs)))
    rg = V()["RETROGPU"]
    for frag in ("ssh glos@PC 'glos pci'", "--exe %s/build/djgpp/DPROBE.EXE --sysvm" % rg,
                 "glos mtrr; glos mtrr lfb on; (the job); glos mtrr lfb off", "--idle 300 --exe %s/build/djgpp/DWC.EXE" % rg,
                 "gl/tools/conform/run.py --bench testpc t01", "--bench testpc --pre 'SET CT_BPP=32' t01",
                 "glide/tools/conform/run.py check --bench testpc t01",
                 "--replay %s/traces/sr-389.bin --frames 60,150,200,240 --ovl %s/build/ow/GLIDE2X.OVL" % (cache_dir(), rg),
                 "--frames '' --ovl %s/build/ow/GLIDE2X.OVL --args=--novsync" % rg,
                 "GLB.RSP: --tests all --preset high --session S1 -test", "=GHARB.PAK --file",
                 "--cmd 'C:\\TEST\\GLBENCH.EXE @C:\\TEST\\GLB.RSP'",
                 "ECHBWH.RSP: -nosound -novsync -fixed -rows 12 -bench walk -preset high -mode 640x480 -colour 16 "
                 "-dbtest ECHB-WALK-H", "--cmd 'SERSAY HX-START ECHB-L' --cmd 'C:\\TEST\\ECHOES.EXE @C:\\TEST\\ECHBSL.RSP'",
                 "HLD1.RSP: -game valve -nosound -width 640 -height 480 +host_framerate 0.02 +gl_vsync 0 +set td_seed 1 "
                 "+set td_quit 1 +set td_dbdir C:/BENCH/OUT +set td_dbtest HLD1 +timedemo hlbench1",
                 "--set 'XASH3D_BASEDIR=C:\\GAMES\\HL'", "--cmd 'COPY C:\\TEST\\HLBENCH1.DEM VALVE\\HLBENCH1.DEM > NUL'",
                 "PBD1S.RSP: -iwad DOOM2.WAD -vidmode 8 -width 640 -height 480", "--cmd 'CD \\TEST\\QUAKE'",
                 "--game sr --ovl %s/build/ow/GLIDE2X.OVL --set MGAGLIDE=exit_after=2000" % rg,
                 "--file /nowhere/QDOSDGL.EXE=QDOSDGL.EXE"):
        check("fleet dry run has %r" % frag, frag in text)
    check("probes, glos and conformance get no DOS-GL defaults",
          all(not p["env"] for p in plans if p["kind"] in ("probe", "glos", "glide-conform", "gl-conform")))
    check("the games keep DGL_STATS=1 and DGL_VSYNC=0", all(p["env"].get("DGL_STATS") == "1" and
                                                           p["env"].get("DGL_VSYNC") == "0" for p in plans
                                                           if p["kind"] in ("glbench", "echb", "halflife", "glquake")))
    check("GLBENCH's content and the traces pruned after the job", plans[10]["prune"] == list(PAKS) and
          plans[7]["prune"] == ["TRACE.BIN"])
    check("a job's own build in bins", path_of(plans[18], bins, "QDOSDGL.EXE") == "/nowhere/QDOSDGL.EXE" and
          plans[18]["optional"])
    with tempfile.TemporaryDirectory() as stage:
        wrong = plan(jobs[6], dict(m, **{"class": "savage"}), pc, "testpc", "S1", stage)
        check("a conformance run for another class is refused", "class is 'radeon'" in wrong.get("setup_error", "") and
              judge(jobs[6], None, [], {"fault": False}, wrong) == ("SETUP", "refused", True))
    # a probe in the system VM: its clocks, its tests, the ROM kept
    jd = os.path.join(TESTDATA, "job-probe-dprobe-1797000000")
    recs, sig = job_records(jobs[2], jd, p=plans[2])
    r = recs[0] if recs else {}
    check("DPROBE's record", r.get("test") == "PROBE-DPROBE" and r.get("status") == "ok" and r.get("hx_pass") == 3 and
          r.get("core_mhz") == 166.5 and r.get("mem_mhz") == 166.5 and r.get("pixel_mhz") == 28.294 and
          r["clk"].get("bios_mclk_mhz") == 166.0 and r["clk"].get("ref_from") == "bios" and
          not any("-MODE " in l for l in r["lines"]), "%s" % r)
    check("DPROBE ran in the system VM", sig["placement"] == "system", sig["placement"])
    check("a probe judged ok", judge(jobs[2], jd, recs, sig, plans[2])[1:] == ("ok", False))
    with tempfile.TemporaryDirectory() as d:
        info = archive_rom(os.path.join(jd, "files", "VIDEOROM.BIN"), "Radeon 7000 VE", "testpc", "S1", d)
        again = archive_rom(os.path.join(jd, "files", "VIDEOROM.BIN"), "Radeon 7000 VE", "testpc", "S2", d)
        check("the ROM kept once, by its hash", info["sha256"] == again["sha256"] and info["size"] == 0x8000 and
              os.path.basename(info["file"]) == "radeon-7000-ve-%s.bin" % info["sha256"][:8] and
              len(glob.glob(os.path.join(d, "*.bin"))) == 1 and
              info["strings"] == ["CONNECT 3D RV100 SDR BIOS Version 1.00"], "%s" % info)
    vb = dict(jobs[2], exe="VBELIST.EXE")
    recs, sig = job_records(vb, os.path.join(TESTDATA, "job-probe-vbelist-1797000100"),
                            p=dict(plans[2], stem="VBELIST", want=["PROBE-VBELIST"]))
    check("VBELIST's counts, in a machine", recs[0].get("vbe") == {"bpp24": 0.0, "bpp32": 22.0, "bpp16": 34.0,
                                                                   "bpp15": 0.0, "bpp8": 17.0} and
          sig["placement"] == "machine", "%s %s" % (recs[0].get("vbe"), sig["placement"]))
    # the other readers' lines
    c = parse_clocks("NPROBE-CLK xtal=14318 kHz nvpll=0001c40c (175000 kHz) mpll=0001a60c (166000 kHz) vpll=00031e0d "
                     "(25175 kHz)\nPM2PROBE-MCLK count 00001000 then 000f5000 over 20000 us: 50.110 MHz\n")
    check("NPROBE-CLK and PM2PROBE-MCLK", c.get("core_mhz") == 175.0 and c.get("pixel_mhz") == 25.175 and
          c.get("mem_mhz") == 50.11 and c["clk"].get("nvpll") == "0001c40c", "%s" % c)
    c = parse_clocks("SISPROBE-CLK mclk 85909 kHz (sr28=5a sr29=41, SR13 D7=0 as X.Org); vclk registers bank 0 (SR38[1:0]: "
                     "0 internal, 1 25 MHz, 2 28 MHz) 25175 kHz (sr2a=1b sr2b=e1, SR13 D6=0); sr13=00 MISC[3:2]=3\n"
                     "HX-STAT clkinfo syspll m=01 n=0d p=01 stat=40 vco_mhz=189.0 out_mhz=94.5\n"
                     "VPROBE-CLK mclk_mhz=55.000 dclk_mhz=25.175 ref_mhz=14.318 layout=r3 clock_select=3\n")
    check("SISPROBE-CLK, CLKINFO and VPROBE-CLK", c.get("mem_mhz") == 55.0 and c.get("pixel_mhz") == 25.175 and
          c["clk"].get("syspll_out_mhz") == 94.5 and c["clk"].get("layout") == "r3", "%s" % c)
    check("placement: direct, machine, system, unknown",
          (parse_placement("GLOS-SESSION begin n=9 prog=X.EXE parent=1 mode=03 direct=1"),
           parse_placement("GLOS-NDOS port 3c4 ..."), parse_placement("GLOS-SESSION memory prog=X.EXE cap_kb=0 kind=2"),
           parse_placement("GLOS-DPMI start bits=32"), parse_placement("HX-DONE 0"), parse_placement("", True)) ==
          ("direct", "machine", "system", "system", "?", "direct"))
    # a replay's frames against references (written here), its time, Glide's WC line
    sys.path[:0] = [os.path.join(rg, "tools"), os.path.join(rg, "tools", "loopa")]
    import png as rpng
    with tempfile.TemporaryDirectory() as d:
        jd, refs = os.path.join(d, "job-replay-1797000200"), os.path.join(d, "ref")
        os.makedirs(refs)
        for f in os.listdir(os.path.join(TESTDATA, "job-replay-gta-1797000200")):
            os.makedirs(jd, exist_ok=True)
            with open(os.path.join(TESTDATA, "job-replay-gta-1797000200", f), "rb") as src, \
                    open(os.path.join(jd, f), "wb") as dst:
                dst.write(src.read())
        flat = bytes([40, 80, 120]) * (64 * 48)
        for f in ("60", "150", "240", "295"):
            rpng.write_png(os.path.join(refs, "glp_%s.png" % f), 64, 48, flat)
            if f != "295":
                rpng.write_png(os.path.join(jd, "glp_%s.png" % f), 64, 48, flat if f != "240" else bytes(64 * 48 * 3))
        rj = dict(jobs[8], game="gta", refs=refs)
        rp = dict(plans[8], want=["RPL-GTA"], frames=["60", "150", "240", "295"])
        recs, sig = job_records(rj, jd, p=rp)
        r = recs[0]
        check("a replay's frames: 2 of 4 (one far off, one missing)", r["frames_ok"] == 2 and r["frames_n"] == 4 and
              not r["frame_checks"]["glp_240.png"]["ok"] and r["frame_checks"]["glp_295.png"]["reason"] == "missing" and
              r["status"] == "FAIL" and r["fps"] == 44.2, "%s" % r)
        check("Glide's MGL-WC line and a direct session", sig["wc"] == "on" and sig["placement"] == "direct",
              "%s" % sig)
        check("a replay that fails its frames doesn't stop the session", judge(rj, jd, recs, sig, rp) ==
              ("PASS", "FAIL", False))
        recs, sig = job_records(dict(jobs[9]), jd, p=dict(plans[9], frames=[]))
        check("a speed replay: its time", recs[0]["test"] == "RPL-GTA-T" and recs[0]["status"] == "ok" and
              recs[0]["secs"] == 6.649, "%s" % recs)
    # the conformance runners' summaries
    with tempfile.TemporaryDirectory() as d:
        def summary(name):
            os.makedirs(os.path.join(d, name), exist_ok=True)
            with open(os.path.join(TESTDATA, "conform", name + ".json")) as src, \
                    open(os.path.join(d, name, "summary.json"), "w") as dst:
                dst.write(src.read())
            return os.path.join(d, name)
        recs, sig = job_records(jobs[6], summary("glide-summary"), p=dict(plans[6], session="S1"))
        r = recs[0]
        check("Glide's conformance: 1 of 3, the worst gating fraction", r["test"] == "GLIDE-CONFORM" and
              r["passed"] == 1 and r["failed"] == ["t07", "t22"] and r["worst_frac"] == 0.069 and r["status"] == "FAIL"
              and judge(jobs[6], None, recs, sig, plans[6]) == ("PASS", "FAIL", False), "%s" % r)
        recs, sig = job_records(jobs[6], summary("glide-summary-hang"), p=plans[6])
        check("a conformance test that hung stops the session", judge(jobs[6], None, recs, sig, plans[6]) ==
              ("HANG", "FAIL", True) and recs[0]["unfinished"] == {"t02": "HANG"})
        recs, sig = job_records(jobs[5], summary("gl-summary-32"), p=plans[5])
        check("DOS-GL at 32 bits with t33 skipped isn't a 32-bit pass", recs[0]["test"] == "GL-CONFORM-32" and
              recs[0]["status"] == "FAIL" and recs[0]["ran_32"] == {"t33": "SKIPPED", "t45": "PASS"} and
              recs[0]["bpp"] == 32, "%s" % recs)
        recs, sig = job_records(jobs[6], None, p=plans[6])
        check("no summary: NO-JOB, stop", judge(jobs[6], None, recs, sig, plans[6]) == ("NO-JOB", "no result", True))
        # glos ver's record
        out = os.path.join(d, "ver.txt")
        with open(out, "w") as f:
            f.write("GLOS 1.0 (API 2.33, built Dec 16 2026)\n")
        recs, sig = job_records(jobs[0], None, p=dict(plans[0], rc=0, out_file=out, session="S1"))
        check("glos ver: the kernel", recs[0]["kernel"] == "GLOS 1.0 (API 2.33, built Dec 16 2026)" and
              judge(jobs[0], None, recs, sig, plans[0]) == ("PASS", "ok", False), "%s" % recs)
        check("glos without an answer stops", judge(jobs[0], None, [], {"fault": False, "rc": 255}, plans[0]) ==
              ("NO-JOB", "FAIL", True))
    # ECHB's three scenes, and the annotations
    three = [{"test": "ECHB-%s-L" % s.upper(), "status": "ok"} for s in ECHB_SCENES]
    check("ECHB judged on its three scenes", judge(jobs[12], None, three, {"fault": False}, plans[12])[1] == "ok" and
          judge(jobs[12], None, three[:2], {"fault": False}, plans[12])[1] == "FAIL")
    recs = [{"test": "PROBE-DPROBE", "status": "ok", "run": "x", "mode": "-"}]
    annotate(recs, jobs[2], plans[2], None, {"wc": None, "stats": {}, "placement": "system"},
             {"pc": "testpc", "session": "S1", "source": "bench", "builds": {"DPROBE.EXE": "0123456789ab"},
              "kernel": "GLOS 1.0", "rgpu": "a77b2f6", "glosbench": "abc1234", "spec": "Radeon 7000 VE", "class": "radeon"})
    r = recs[0]
    check("a probe's record annotated", r["build"] == "0123456789ab" and r["placement"] == "system" and
          r["kernel"] == "GLOS 1.0" and r["rgpu"] == "a77b2f6" and r["spec"] == "Radeon 7000 VE" and r["step"] == 1 and
          r["wc"] == "?", "%s" % r)
    checks = provision_checks(dict(pc, games="C:\\TEST\\GAMES"), m)
    check("provision: the matrix's games where game_dirs say", ("glquake", "C:\\TEST\\QUAKE\\ID1\\PAK0.PAK") in checks and
          ("halflife", "C:\\TEST\\GAMES\\HL\\VALVE\\PAK0.PAK") in checks and ("glide-game", "C:\\TEST\\GAMES\\SR\\STRT3FX.EXE")
          in checks and not any(k in ("benchgl", "duke", "quake2") for k, _ in checks), "%s" % checks)
    return len(jobs)


def add_parsers(sub):
    """run.py's session and provision commands."""
    p = sub.add_parser("session", help="a profiling session: a matrix of jobs for one bench PC (tools/session.py)")
    p.add_argument("matrix")
    p.add_argument("--dry-run", action="store_true", help="print each job's command; run nothing")
    p.add_argument("--only", help="only these tests (%s)" % ",".join(KINDS))
    p.add_argument("--from", dest="start", type=int, default=1, help="start at this job (the dry run's numbers)")
    p.add_argument("--step", help="only the jobs of these steps (the matrix's step: 1-7, 8, 9; the fleet's visit)")
    p.add_argument("--session", help="the session id (default: now); give a stopped session's to go on with it")
    p.add_argument("--results", help="the results directory (default results/)")
    p.add_argument("--cpurate", help="CPURATE.EXE (default $CPURATE, else DOS-GL's gl/build/exe/CPURATE.EXE)")
    p.add_argument("--verbose", action="store_true", help="show run.py's output as it comes")
    p = sub.add_parser("provision", help="check a PC's game data; install DOSBench's scenes (tools/session.py)")
    p.add_argument("--pc", required=True)
    p.add_argument("--matrix", help="a session's matrix: only its games, and its game_dirs")
    p.add_argument("--check", action="store_true", help="only report: install nothing")
    p.add_argument("--dry-run", action="store_true", help="print the check job's command; run nothing")


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(selftest())
    sys.exit(__doc__)
