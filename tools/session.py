#!/usr/bin/env python3
"""DOSBench profiling sessions: a matrix of jobs for one bench PC, run one at a time.

  run.py session MATRIX.json [--dry-run] [--only TEST,...] [--from N] [--session ID] [--results DIR]
                             [--cpurate EXE] [--verbose]
  run.py provision --pc PC [--check] [--dry-run]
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

provision checks a PC's games folder for the commercial data the game tests need (a job never copies it: the
owner puts it there) and, without --check, installs DOSBench's scenes where a session's BENCHGL reads them.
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

KINDS = ("cpurate", "benchgl", "glquake", "quake2", "fw1", "fw1h", "fw3", "fw3h", "prboom", "duke")
TIDS = {"glquake": "Q1D1", "quake2": "Q2D1", "fw1": "FW1", "fw1h": "FW1H", "fw3": "FW3", "fw3h": "FW3H",
        "prboom": "PBD1"}
MAIN = {"cpurate": "CPURATE.EXE", "benchgl": "BENCHGL.EXE", "glquake": "QDOSDGL.EXE", "quake2": "Q2DGL.EXE",
        "fw1": "FWHEEL.EXE", "fw1h": "FWHEEL.EXE", "fw3": "FWHEEL.EXE", "fw3h": "FWHEEL.EXE", "prboom": "PRBOOMP.EXE",
        "duke": "DUKEDGL.EXE"}
# Fifth Wheel's FW3 and FW3H write three T lines each, the mission's highlights (games.json): FW3-couple, FW3-town and
# FW3-dock; the job is judged ok when all three have come
PIECES = {"fw3": ("couple", "town", "dock"), "fw3h": ("couple", "town", "dock")}
DEFAULT_ENV = {"DGL_STATS": "1", "DGL_VSYNC": "0"}      # a DGL-STAT line a second; vsync off, as every measurement
TIMEOUT = {"cpurate": 300, "benchgl": 3600}             # seconds; the games 1200, Duke bench.sh's own
STOP = ("CRASH", "NO-JOB", "NOT-PICKED-UP", "HANG", "TIMEOUT")
FAULT = re.compile(r"DGL-FAULT|why=fault|GLOS-NDOS fault")
# Quake 2's gl_mode numbers (DOS-GL's q2dos, null/vid_null.c vid_modes)
Q2_MODES = {"320x240": 0, "400x300": 1, "512x384": 2, "640x480": 3, "800x600": 4, "960x720": 5, "1024x768": 6,
            "1152x864": 7, "1280x960": 8, "1600x1200": 9, "2048x1536": 10}
# The commercial data the game tests read from the PC's games folder: (folder, file, test)
GAME_DATA = (("QUAKE", "ID1\\PAK0.PAK", "glquake"), ("QUAKE2", "BASEQ2\\PAK0.PAK", "quake2"),
             ("DOOM2", "DOOM2.WAD", "prboom"), ("DUKE3D", "DUKE3D.GRP", "duke"))

_vars = None


def V():
    """RETROGPU, DOSGL and FIFTHWHEEL as tools/run.py has them (config.mk, config.local.mk, the environment)."""
    global _vars
    if _vars is None:
        import run
        _vars = run.VARS
    return _vars


def binaries(cpurate=None):
    """Where each file a job sends comes from: DOSBench's BENCHGL, DOS-Ports' builds (DUKE_BUILD for Duke), Fifth
    Wheel's build, CPURATE (--cpurate, $CPURATE, else DOS-GL's build)."""
    gl, ports = V()["DOSGL"], V()["DOSPORTS"]
    fw = V().get("FIFTHWHEEL") or os.path.expanduser("~/FifthWheel")
    duke = os.environ.get("DUKE_BUILD", os.path.join(ports, "build", "duke3d"))
    return {"BENCHGL.EXE": os.path.join(ROOT, "build", "dos", "BENCHGL.EXE"),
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
            "DUKEDGL.EXE": os.path.join(duke, "DUKEDGL.EXE")}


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


def game_dir(pc, sub):
    """(drive line, CD line) for a game's folder under the PC's `games`: D:\\TEST\\GAMES -> D:, CD \\TEST\\GAMES\\QUAKE."""
    g = str(pc.get("games") or "").rstrip("\\")
    if not g:
        raise SystemExit("session: this PC has no games folder (bench.toml: games); the game tests need one")
    return g[:2], "CD %s\\%s" % (g[2:], sub)


def listed(v, default):
    return list(default) if v is None else list(v) if isinstance(v, (list, tuple)) else [v]


def expand(m):
    """The matrix's jobs in order, numbered from 1: each its matrix entry with test, mode (BENCHGL's: its modes
    joined, one run for all), bpp and demo (Duke) set; one job per resolution, colour depth and demo."""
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
        if kind == "cpurate":
            combos = [(None, None, None)]
        elif kind == "benchgl":
            combos = [(",".join(modes), b, None) for b in bpps]
        else:
            demos = [int(d) for d in listed(spec.get("demos", spec.get("demo")), [1])] if kind == "duke" else [None]
            combos = [(mo, b, d) for mo in modes for b in bpps for d in demos]
        for mode, bpp, demo in combos:
            jobs.append(dict(spec, n=len(jobs) + 1, test=kind, mode=mode, bpp=bpp, demo=demo))
    return jobs


def chosen(jobs, only=None, start=1):
    """The jobs --only (test kinds) and --from (a job number) leave."""
    kinds = {k.strip().lower() for k in only.split(",")} if only else None
    return [j for j in jobs if (kinds is None or j["test"] in kinds) and j["n"] >= start]


def plan(job, m, pc, pcname, session, stage):
    """What runs a job: run.py's arguments (Duke: bench.sh's command and environment), the files it sends by name,
    its response files (written under stage), its DOS environment. Commands name C:\\TEST and C:\\OUT, which run.py
    moves to the PC's own; response files name the PC's own already."""
    kind, mode, bpp, n = job["test"], job["mode"], job["bpp"], job["n"]
    env = dict(DEFAULT_ENV)
    env.update({k: str(v) for k, v in m.get("env", {}).items()})
    env.update({k: str(v) for k, v in job.get("env", {}).items()})
    if kind in ("benchgl", "glquake", "quake2", "prboom"):
        env["DGL_COLOR_BITS"] = str(bpp)            # (Fifth Wheel takes -colour, Duke bench.sh's BPP)
    out, extra = fwd(dos_dir(pc, "OUT")), job.get("extra", "")
    w, h = mode.split("x") if mode and kind != "benchgl" else (None, None)
    name = "ses-" + "-".join(str(x) for x in (kind, kind != "benchgl" and mode, bpp, job["demo"]) if x)
    files, cmds, rsp = [], [], {}
    if kind == "duke":
        denv = {"VIDMODE": "gl", "WIDTH": w, "HEIGHT": h, "BPP": str(bpp),
                "DOSENV": " ".join("%s=%s" % kv for kv in sorted(env.items()))}
        denv.update({k: job[k.lower()] for k in ("LABEL", "EXTRA") if job.get(k.lower())})
        tag = "gl%d" % bpp + ("-" + job["label"] if job.get("label") else "")
        return {"kind": kind, "name": "duke3d-demo%d-%s" % (job["demo"], tag), "env": env, "denv": denv,
                "cmd": [os.path.join(V()["DOSPORTS"], "tools", "duke3d", "bench.sh"), pcname, str(job["demo"])],
                "files": ["DUKEDGL.EXE"], "rsp": {}}
    if kind == "cpurate":
        files, cmds = ["CPURATE.EXE"], ["C:\\TEST\\CPURATE.EXE > C:\\OUT\\CPURATE.TXT", "SERSAY HX-DONE 0"]
    elif kind == "benchgl":
        tests = job.get("tests", "all")
        rsp["BGL.ARG"] = "--tests %s --data %s --secs %s --modes %s --session %s%s%s" % (
            ",".join(tests) if isinstance(tests, list) else tests, data_dir(m, pc), job.get("secs", 5), mode, session,
            " --submit " + job["submit"] if job.get("submit") else "", " " + extra if extra else "")
        files, cmds = ["BENCHGL.EXE"], ["BENCHGL.EXE --args C:\\TEST\\BGL.ARG"]   # (its own HX-START, HX-DONE)
    elif kind == "glquake":
        rsp["Q1D1.RSP"] = ("-width %s -height %s -nosound -nocdaudio -nolan +timedemo demo1 -tdquit -tdresult %s/TD.TXT "
                           "-dosbench %s Q1D1%s" % (w, h, out, out, " " + extra if extra else ""))
        files, cmds = ["QDOSDGL.EXE"], list(game_dir(pc, "QUAKE"))
    elif kind == "quake2":
        # (GAMEX86.DXE goes into BASEQ2, matching the EXE sent; DOS command lines stop at 126 characters: @RSP)
        rsp["Q2D1.RSP"] = ("+set gl_mode %d +set s_initsound 0 +set timedemo 1 +set fixedtime 14 +set td_quit 1 "
                           "+set td_dbdir %s +set td_dbtest Q2D1 %s+demomap demo1.dm2" % (Q2_MODES[mode], out,
                                                                                         extra + " " if extra else ""))
        files = ["Q2DGL.EXE", "GAMEX86.DXE", "DOSLFN.COM"]
        cmds = list(game_dir(pc, "QUAKE2")) + ["C:\\TEST\\DOSLFN.COM > NUL",
                                                "COPY C:\\TEST\\GAMEX86.DXE BASEQ2\\GAMEX86.DXE > NUL"]
    elif kind == "prboom":
        rsp["PBD1.RSP"] = "-iwad DOOM2.WAD -vidmode gl -width %s -height %s -nosound -timedemo demo1 -dosbench %s PBD1%s" % (
            w, h, out, " " + extra if extra else "")
        env.setdefault("LFN", "n")                 # (8.3 names, as DOSBench's Loop A runs; PRBOOM.WAD beside the EXE)
        files, cmds = ["PRBOOMP.EXE", "PRBOOM.WAD"], list(game_dir(pc, "DOOM2"))
    else:                                           # Fifth Wheel's: everything in TEST, results through HX_OUT
        tid = TIDS[kind]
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
    if kind in TIDS:
        tid, exe = TIDS[kind], MAIN[kind]
        cmds += ["SERSAY HX-START %s" % tid, "C:\\TEST\\%s @C:\\TEST\\%s.RSP" % (exe, tid), "SERSAY HX-DONE 0"]
    sdir = os.path.join(stage, "%02d-%s" % (n, name))
    os.makedirs(sdir, exist_ok=True)
    for fn, text in rsp.items():
        with open(os.path.join(sdir, fn), "w", newline="\r\n") as f:
            f.write(text + "\n")
    args = ["--pc", pcname, "--name", name, "--timeout", str(job.get("timeout", TIMEOUT.get(kind, 1200))),
            "--idle", str(job.get("idle", 300))]
    for k, v in sorted(env.items()):
        args += ["--set", "%s=%s" % (k, v)]
    return {"kind": kind, "name": name, "env": env, "files": files, "rsp": rsp, "stage": sdir, "args": args,
            "cmds": cmds}


def runpy_args(p, bins):
    """run.py's whole argument list for a plan: the files by path, then the commands."""
    args = list(p["args"])
    for f in p["files"]:
        if f in ("WORLDHI.PAK", "BUDGET.CFG") and not os.path.exists(bins[f]):
            continue                                # (optional: HIGH's textured world, the presets' numbers)
        args += ["--file", "%s=%s" % (bins[f], f)]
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
        if p["kind"] == "duke":
            out.append("  " + " ".join("%s=%s" % (k, shlex.quote(v)) for k, v in sorted(p["denv"].items())) + " " +
                       shlex.join(p["cmd"]))
        else:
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
    """DOS-GL's write-combining line, `DGL-WC on <base> <KB> KB (...)` or `DGL-WC none: <why>`: (on|none, the rest),
    the first of the job's; (None, "") without one (an older DOS-GL, or the line at debug level only)."""
    m = re.search(r"DGL-WC (on|none):? ?(.*)", text)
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


def run_id(jd):
    """A run id for records a program did not write itself: the job's start (its directory's -<time> suffix)."""
    m = re.search(r"-(\d+)$", os.path.basename(os.path.normpath(jd or "")))
    return "%08x" % ((int(m.group(1)) if m else int(time.time())) & 0xFFFFFFFF)


def job_records(job, jd, warn=None):
    """A finished job's records, before annotate(): RESULTS.TXT's (BENCHGL's, the games' -dosbench, td_dbtest and
    -dbtest), GLQuake's TD.TXT (a record of its own only where -dosbench wrote none: else its fps as td_fps on that
    one), Duke's DUKE-TIMED (DK<demo>), CPURATE.TXT; and the log's signals {wc, wc_note, stats, fault}."""
    if not jd:
        return [], {"wc": None, "wc_note": "", "stats": {}, "fault": False}
    files = os.path.join(jd, "files")
    text = read(os.path.join(jd, "serial.log")) + "\n" + read(os.path.join(jd, "stdout.txt"))
    kind, recs = job["test"], []
    if kind == "cpurate":
        r = parse_cpurate(read(os.path.join(files, "CPURATE.TXT")) or text)
        recs = [r] if r else []
    elif kind == "duke":
        r = parse_duke(text, "DK%d" % job["demo"])
        recs = [r] if r else []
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
    return recs, {"wc": wc, "wc_note": note, "stats": parse_stats(text, kind == "benchgl"),
                  "fault": bool(FAULT.search(text))}


def judge(job, jd, recs, sig):
    """(run.py's status, the verdict, stop?) Stop at CRASH, NO-JOB / NOT-PICKED-UP, HANG and TIMEOUT, and at a
    fault in the log. A game is judged by its result arriving (its commands end with SERSAY HX-DONE 0, so CRASH
    means RUN.BAT never got there); CPURATE by its line; BENCHGL by run.py's status (its own HX-DONE)."""
    res = os.path.join(jd, "result.json") if jd else ""
    status = json.load(open(res)).get("status", "?") if os.path.exists(res) else "NO-JOB"
    if job["test"] == "benchgl":
        ok = status == "PASS" and bool(recs)
    elif job["test"] in PIECES:
        tid = TIDS[job["test"]]
        ok = all(any(r.get("test") == "%s-%s" % (tid, piece) and r.get("status") == "ok" for r in recs)
                 for piece in PIECES[job["test"]])
    else:
        want = "CPURATE" if job["test"] == "cpurate" else "DK%d" % job["demo"] if job["test"] == "duke" \
            else TIDS[job["test"]]
        ok = any(r.get("test") == want and r.get("status") == "ok" for r in recs)
    stop = status in STOP or sig["fault"]
    return status, ("ok" if ok else "FAULT" if sig["fault"] else "no result" if not recs else "FAIL"), stop


def sha12(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()[:12] if os.path.exists(path) else None


def annotate(recs, job, p, jd, sig, ctx):
    """Each record's session fields: pc, bpp, wc, drain_ms and stat_fps (the run's DGL-STAT means), env, build (the
    binary's sha256, 12 digits: the program's own build id stays as prog_build), session, source, job (its
    directory under RetroGPU), when, and the matrix's note. The card comes at flush()."""
    when = time.strftime("%Y-%m-%d %H:%M")
    for r in recs:
        if "build" in r:
            r["prog_build"] = r.pop("build")
        lines = sig["stats"].get(r.get("mode") if job["test"] == "benchgl" else None, [])
        r.update(stat_means(lines))
        r.update(pc=ctx["pc"], wc=sig["wc"] or "?", env=p["env"], build=ctx["builds"].get(MAIN[job["test"]]),
                 session=ctx["session"], source=ctx["source"], when=when,
                 job=os.path.relpath(jd, V()["RETROGPU"]) if jd else None)
        if job["bpp"]:
            r["bpp"] = job["bpp"]
        if ctx.get("note"):
            r["note"] = ctx["note"]


def flush(pending, card, out):
    """Write held records with the session's card (a program's own H-line card, where it differs, as card_h)."""
    for r in pending:
        if r.get("card") and r["card"] != card:
            r["card_h"] = r["card"]
        r["card"] = card
    n = report.append_records(pending, out)
    del pending[:]
    return n


def execute(job, p, bins, pcname, sdir, verbose):
    """Run one job; (its directory or None, the runner's exit status, its log). The directory is the one run.py's
    last line names (bench.sh's run.py prints it too), else the newest of the job's name since it started."""
    rg, t0 = V()["RETROGPU"], time.time()
    log = os.path.join(sdir, "%02d-%s.log" % (job["n"], p["name"]))
    if p["kind"] == "duke":
        cmd, env = p["cmd"], dict(os.environ, **p["denv"])
    else:
        cmd, env = [sys.executable, os.path.join(rg, "tools", "bench", "run.py")] + runpy_args(p, bins), None
    with open(log, "w") as f:
        proc = subprocess.Popen(cmd, cwd=rg, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                errors="replace")
        for line in proc.stdout:
            f.write(line)
            if verbose:
                print("    " + line, end="", flush=True)
        rc = proc.wait()
    found = re.findall(r"^bench: \S+ \S+ \(\d+ files \w+\) -> (.+?)\s*$", read(log), re.M)
    jd = found[-1] if found else None
    if not jd:
        cands = [d for d in glob.glob(os.path.join(rg, "out", "bench", pcname, p["name"] + "-*"))
                 if os.path.getmtime(d) >= t0 - 2]
        jd = max(cands, key=os.path.getmtime) if cands else None
    return jd, rc, log


def line_of(recs, sig, limit=3):
    """A job's figures for its summary line: each record's test and figure, the first few."""
    figs = []
    for r in recs[:limit]:
        key, unit = report.metric(r.get("test", ""))
        figs.append("%s %s %s" % (r.get("test", "S"), report.fmt(r.get(key)) if isinstance(r.get(key), float)
                                  else "-", unit))
    if len(recs) > limit:
        figs.append("+%d more" % (len(recs) - limit))
    allm = stat_means([d for v in sig["stats"].values() for d in v])
    return "%s; wc=%s drain=%s stat_fps=%s" % (", ".join(figs) or "no records", sig["wc"] or "?",
                                              "%.0f ms/s" % allm["drain_ms"] if allm else "-",
                                              allm.get("stat_fps", "-"))


def cmd_session(a):
    m = json.load(open(a.matrix))
    pcname = m.get("pc") or sys.exit("session: the matrix names no pc")
    pc = bench_pcs().get(pcname)
    if pc is None:
        sys.exit("session: no PC %s in RetroGPU's tools/bench/bench.toml or bench.local.toml" % pcname)
    session = a.session or time.strftime("%Y%m%d-%H%M%S")
    bins = binaries(a.cpurate)
    jobs = expand(m)
    run = chosen(jobs, a.only, a.start)
    source = m.get("source") or ("loopa" if pcname.startswith("vbench-") else "bench")   # (an emulated PC's: apart)
    out = report.results_file(pcname, source, a.results or report.RESULTS)
    stage = os.path.join(ROOT, "build", "session", pcname, session)
    plans = [plan(j, m, pc, pcname, session, stage) for j in run]
    print("session %s on %s (%s): %d of %d jobs; records to %s" % (session, pcname, m.get("card") or pc.get("card"),
                                                                   len(run), len(jobs), out))
    need = sorted({f for p in plans for f in p["files"] if f not in ("WORLDHI.PAK", "BUDGET.CFG")})
    missing = [bins[f] for f in need if not os.path.exists(bins[f])]
    if a.dry_run:
        print("\n".join(show(run, plans, bins, len(jobs))))
        if missing:
            print("session: missing (a real run stops before its first job): %s" % ", ".join(missing))
        return 0
    if missing:
        sys.exit("session: missing %s" % ", ".join(missing))
    sdir = os.path.join(ROOT, "out", "sessions", "%s-%s" % (pcname, session))
    os.makedirs(sdir, exist_ok=True)
    ctx = {"pc": pcname, "session": session, "source": source, "note": m.get("note"),
           "builds": {f: sha12(bins[f]) for f in need}}
    manifest = {"session": session, "pc": pcname, "matrix": m, "matrix_file": os.path.abspath(a.matrix),
                "results": out, "jobs": []}
    card, pending, written, stopped = m.get("card"), [], 0, None
    for j, p in zip(run, plans):
        head = "[%2d/%d] %-8s %-17s %-4s " % (j["n"], len(jobs), j["test"], j["mode"] or "-", j["bpp"] or "-")
        print(head + ("" if not a.verbose else "\n"), end="", flush=True)
        jd, rc, log = execute(j, p, bins, pcname, sdir, a.verbose)
        recs, sig = job_records(j, jd, warn=lambda msg: print("\n  " + msg, end=""))
        status, word, stop = judge(j, jd, recs, sig)
        annotate(recs, j, p, jd, sig, ctx)
        if card is None and j["test"] == "benchgl":
            card = next((r["card"] for r in recs if r.get("card")), None)    # (the batch's first BENCHGL H line)
        pending += recs
        if card:
            written += flush(pending, card, out)
        print("%-9s %-9s %s -> %s" % (status, word, line_of(recs, sig), os.path.relpath(jd, V()["RETROGPU"])
                                      if jd else "no job directory"), flush=True)
        manifest["jobs"].append({"n": j["n"], "test": j["test"], "mode": j["mode"], "bpp": j["bpp"], "demo": j["demo"],
                                 "name": p["name"], "status": status, "verdict": word, "runner_rc": rc,
                                 "records": len(recs), "dir": jd, "log": log})
        json.dump(manifest, open(os.path.join(sdir, "session.json"), "w"), indent=1)
        if stop:
            stopped = j["n"]
            print("session: stopped at job %d (%s%s): see %s; --from %d --session %s goes on after a check" % (
                j["n"], status, ", a fault in its log" if sig["fault"] else "", jd or log, j["n"] + 1, session))
            break
    if pending:                                     # (no BENCHGL H line: any program's, else bench.toml's card)
        card = card or next((r["card"] for r in pending if r.get("card")), None) or pc.get("card", "?")
        written += flush(pending, card, out)
    print("session %s: %d new records (card %s) in %s; jobs in %s" % (session, written, card, out,
                                                                       os.path.join(sdir, "session.json")))
    return 1 if stopped else 0


# ---- provision ------------------------------------------------------------
def provision_checks(pc):
    """(what, DOS path) a session needs on the PC: each game's data in its games folder, DOSBench's scenes."""
    checks = []
    if pc.get("games"):
        g = str(pc["games"]).rstrip("\\")
        checks += [(kind, "%s\\%s\\%s" % (g, sub, f)) for sub, f, kind in GAME_DATA]
    return checks + [("benchgl", data_dir({}, pc) + "\\CITY.DBS")]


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
    checks = provision_checks(pc)
    cmd = [sys.executable, os.path.join(rg, "tools", "bench", "run.py"), "--pc", a.pc, "--name", "dosbench-prov",
           "--timeout", "300", "--extender", "dos4gw"]
    for c in provision_cmds(checks):
        cmd += ["--cmd", c]
    if not pc.get("games"):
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
        data, dbs = data_dir({}, pc), sorted(glob.glob(os.path.join(ROOT, "build", "data", "*.DBS")))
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
    for b in bad:
        print("session selftest: %s" % b)
    print("session selftest: %d jobs expanded, parsers on %d job directories, %d failures" % (
        len(jobs), len(glob.glob(os.path.join(TESTDATA, "job-*"))), len(bad)))
    return 1 if bad else 0


def add_parsers(sub):
    """run.py's session and provision commands."""
    p = sub.add_parser("session", help="a profiling session: a matrix of jobs for one bench PC (tools/session.py)")
    p.add_argument("matrix")
    p.add_argument("--dry-run", action="store_true", help="print each job's command; run nothing")
    p.add_argument("--only", help="only these tests (%s)" % ",".join(KINDS))
    p.add_argument("--from", dest="start", type=int, default=1, help="start at this job (the dry run's numbers)")
    p.add_argument("--session", help="the session id (default: now); give a stopped session's to go on with it")
    p.add_argument("--results", help="the results directory (default results/)")
    p.add_argument("--cpurate", help="CPURATE.EXE (default $CPURATE, else DOS-GL's gl/build/exe/CPURATE.EXE)")
    p.add_argument("--verbose", action="store_true", help="show run.py's output as it comes")
    p = sub.add_parser("provision", help="check a PC's game data; install DOSBench's scenes (tools/session.py)")
    p.add_argument("--pc", required=True)
    p.add_argument("--check", action="store_true", help="only report: install nothing")
    p.add_argument("--dry-run", action="store_true", help="print the check job's command; run nothing")


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(selftest())
    sys.exit(__doc__)
