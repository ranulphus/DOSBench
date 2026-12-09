#!/usr/bin/env python3
"""GLBENCH's host test (make glbench-test, part of make tests-host): build/host/glbench, the headless OSMesa
build, run in RetroGPU's dev container on every GLBENCH test with -fixed and a few frames:

  a, b   twice the same way: well-formed H and T records, every test ok, the same frame CRCs and saved frames
  c      held to DX6 (GLBENCH_TIER=dx6): the DX9 test skipped with why= naming the extensions it lacks, the
         others as in a
  d      held to the base tier (--tier base): the smoke test on one texture unit
  e      two modes in one run (--modes): an H line and a T line each

Standard library only; reads the records as tools/report.py does.
"""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import registry  # noqa: E402
import report  # noqa: E402

EXE = os.path.join(ROOT, "build", "host", "glbench")
OUT = os.path.join(ROOT, "out", "glbench-test")
FRAMES = 6
H_KEYS = ("run", "prog", "ver", "build", "tag", "api", "impl", "card", "mode", "vsync", "submit", "timer", "cpu_mhz",
          "tex_kb", "quick", "display", "fit", "session", "preset", "colour", "depth", "samples", "aniso", "tier",
          "tier_card", "rated", "caps")
T_KEYS = ("run", "prog", "tag", "api", "mode", "test", "group", "status", "frames", "secs", "fps", "avg_ms", "med_ms",
          "p99_ms", "min_ms", "max_ms", "submit_ms", "tris_frame", "crc", "tier")
NUMBERS = ("frames", "secs", "fps", "avg_ms", "med_ms", "p99_ms", "min_ms", "max_ms", "submit_ms", "tris_frame")

checks = failures = 0


def check(ok, what):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("glbench test: FAIL %s" % what)
    return ok


def run(name, args, env=None):
    """One run into OUT/name: (its records by kind, its stdout)."""
    out = os.path.join(OUT, name)
    os.makedirs(out)
    e = dict(os.environ)
    e.pop("GLBENCH_TIER", None)
    e.update(env or {})
    p = subprocess.run([EXE] + args + ["--out", out], cwd=ROOT, env=e, capture_output=True, text=True, timeout=600)
    with open(os.path.join(out, "log.txt"), "w") as f:
        f.write(p.stdout + p.stderr)
    check(p.returncode == 0, "%s: exit status %d (%s)" % (name, p.returncode, os.path.join(out, "log.txt")))
    recs = {"H": [], "T": [], "S": []}
    path = os.path.join(out, "RESULTS.TXT")
    if check(os.path.exists(path), "%s: no RESULTS.TXT" % name):
        for line in open(path):
            rec = report.parse_line(line.strip())
            if check(rec is not None, "%s: not a record: %s" % (name, line.strip())):
                recs[rec["kind"]].append(rec)
        merged = report.read_results(path, warn=lambda m: check(False, "%s: %s" % (name, m)))
        check(len(merged) == len(recs["T"]) + len(recs["S"]), "%s: report.py reads every record" % name)
    return recs, p.stdout


def well_formed(name, recs, want_tests, frames=FRAMES):
    heads = {(h.get("run"), h.get("mode")) for h in recs["H"]}
    for h in recs["H"]:
        missing = [k for k in H_KEYS if k not in h]
        check(not missing, "%s: H line lacks %s" % (name, missing))
        check(h.get("prog") == "GLBENCH" and h.get("tag") == "B" and h.get("api") == "opengl",
              "%s: H line prog/tag/api" % name)
    by = {}
    for t in recs["T"]:
        tid = t.get("test")
        by[(tid, t.get("mode"))] = t
        missing = [k for k in T_KEYS if k not in t]
        check(not missing, "%s %s: T line lacks %s" % (name, tid, missing))
        check((t.get("run"), t.get("mode")) in heads, "%s %s: no H line for its run and mode" % (name, tid))
        check(t.get("tier") == registry.entry(tid)["tier"], "%s %s: tier %s" % (name, tid, t.get("tier")))
        check(all(isinstance(t.get(k), float) for k in NUMBERS), "%s %s: numeric fields" % (name, tid))
        if t.get("status") == "ok":
            check(t["frames"] == frames, "%s %s: %s frames, want %d" % (name, tid, t["frames"], frames))
            check(t["fps"] > 0 and t["secs"] > 0 and t["min_ms"] <= t["med_ms"] <= t["max_ms"],
                  "%s %s: timings" % (name, tid))
            check(t.get("crc") not in (None, "00000000"), "%s %s: frame CRC" % (name, tid))
            key = registry.entry(tid)["metric"]
            check(isinstance(t.get(key), float) and t[key] > 0, "%s %s: %s" % (name, tid, key))
    tests = sorted({k[0] for k in by})
    check(tests == sorted(want_tests), "%s: tests %s, want %s" % (name, tests, sorted(want_tests)))
    return by


def main():
    if not os.path.exists(EXE):
        sys.exit("glbench test: no %s (make glbench-host)" % EXE)
    shutil.rmtree(OUT, ignore_errors=True)
    every = registry.select("all", "glbench")
    common = ["--tests", "all", "--frames", str(FRAMES), "-fixed"]

    a, a_out = run("a", common + ["--shots", "-test"])
    b, _ = run("b", common + ["--shots"])
    ta, tb = well_formed("a", a, every), well_formed("b", b, every)
    check("HX-DONE 0" in a_out, "a: -test ends with HX-DONE 0")
    check(all(t["status"] == "ok" for t in ta.values()), "a: every test ok on Mesa (tier %s)" %
          (a["H"][0].get("tier") if a["H"] else "?"))
    for k, t in ta.items():
        check(tb.get(k, {}).get("crc") == t.get("crc"), "%s: CRC %s, then %s" % (k[0], t.get("crc"),
                                                                                 tb.get(k, {}).get("crc")))
        name = "B%s.PPM" % k[0]
        pa, pb = os.path.join(OUT, "a", name), os.path.join(OUT, "b", name)
        check(os.path.exists(pa) and os.path.exists(pb) and open(pa, "rb").read() == open(pb, "rb").read(),
              "%s: the same frame saved both times" % name)

    c, _ = run("c", common, {"GLBENCH_TIER": "dx6"})
    tc = well_formed("c", c, every)
    check(c["H"] and c["H"][0].get("tier") == "dx6" and c["H"][0].get("tier_card") == a["H"][0].get("tier"),
          "c: the H line says dx6, forced from the card's tier")
    for (tid, mode), t in tc.items():
        if registry.entry(tid)["tier"] == "dx9":
            why = str(t.get("why", ""))
            check(t["status"] == "skip" and why.startswith("needs_dx9:") and "GL_ARB_vertex_program" in why
                  and "GL_ARB_fragment_program" in why and t.get("forced") == "dx6",
                  "c %s: skipped with why=needs_dx9:..., forced=dx6 (got %s why=%s)" % (tid, t["status"], why))
        else:
            check(t["status"] == "ok" and t.get("crc") == ta[(tid, mode)].get("crc"),
                  "c %s: ok and drawn as before (%s)" % (tid, t["status"]))

    d, _ = run("d", ["--tests", "GB0SMK", "--frames", "3", "-fixed", "--tier", "base"])
    td = well_formed("d", d, ["GB0SMK"], 3)
    t = td.get(("GB0SMK", "640x480"), {})
    check(t.get("status") == "ok" and t.get("units") == 1.0 and t.get("crc") != ta[("GB0SMK", "640x480")]["crc"],
          "d: the smoke test on one texture unit, a different frame")

    e, _ = run("e", ["--tests", "GF1FIL", "--modes", "320x240,400x300", "--frames", "3", "-fixed"])
    te = well_formed("e", e, ["GF1FIL"], 3)
    check(sorted(h.get("mode") for h in e["H"]) == ["320x240", "400x300"] and len(te) == 2,
          "e: an H and a T line in each of two modes")

    print("glbench test: %d checks, %d failures (records in %s)" % (checks, failures, os.path.relpath(OUT, ROOT)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
