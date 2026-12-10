#!/usr/bin/env python3
"""GLBENCH's host test (make glbench-test, part of make tests-host): build/host/glbench, the headless OSMesa
build, run in RetroGPU's dev container on every GLBENCH test (the smoke and feature tests) with -fixed and a few
frames. OSMesa lists no GL_DGL_hw_tnl, so GLBENCH_FAKE_TNL=1 lets the tests that need it draw (plain GL, tnl=0):

  a, b   twice the same way: well-formed H and T records, every test ok with its registry metric, the same frame
         CRCs, saved frames and notes (the occlusion counts) both times; the state-change tests' us_change
  c      held to DX6 (GLBENCH_TIER=dx6): every DX7 and DX9 test skipped with why=needs_<tier>: naming the
         extensions it lacks and forced=dx6, the others drawn as in a
  d      held to the base tier (--tier base): the DX6 tests skipped likewise, the smoke test on one texture unit,
         every other base test drawn as in a
  e      two modes in one run (--modes): an H line and a T line each
  f      without GLBENCH_FAKE_TNL: the hardware-transform tests skipped with why=needs_GL_DGL_hw_tnl
  g      -samples 4 (OSMesa has none): the MSAA test skipped with why=needs_samples:asked_4_got_0
  h      GTOWN (the DX6 game test, GTOWN.PAK from build/data) held to the base tier by GLBENCH_TIER=base: its
         fallback (the lightmaps a second pass) drawn, the same frame as d's --tier base
  i      GFORS (the DX9 game test, GFORS.PAK) held to DX7 by GLBENCH_TIER=dx7: skipped with why=needs_dx9:...
  j      GFORS with GFORS_LITE=1: every fragment program family on its cheaper variant (lite=f), a different frame,
         twice the same
  k      GFORS with -samples 4: drawn multisampled (Mesa's llvmpipe gives no samples to the screen: a multisampled
         framebuffer, resolved to it), its foliage by alpha to coverage (samples=4), twice the same frame

GTOWN in a and b: its record (group game, tier dx6, one pass, its draws and triangles a frame within budget), the
same frame both times, a picture neither dark nor blank; the S line its score. GFORS likewise (group game, tier dx9,
every program its full variant, no samples, its draws and triangles within the DX9 budget).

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
DATA = os.path.join(ROOT, "build", "data")            # GTOWN.PAK (make build/data/GTOWN.PAK)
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
    """One run into OUT/name: (its records by kind, its stdout). GLBENCH_FAKE_TNL=1 unless env says otherwise."""
    out = os.path.join(OUT, name)
    os.makedirs(out)
    e = dict(os.environ)
    e.pop("GLBENCH_TIER", None)
    e["GLBENCH_FAKE_TNL"] = "1"
    e["DGK_DATA_DIR"] = DATA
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


# What a test held below its tier must name (caps.c's caps_meets): the extensions of the tier's rule.
NEEDS = {"dx9": ("GL_ARB_vertex_program", "GL_ARB_fragment_program"),
         "dx7": ("GL_ARB_texture_env_dot3",),
         "dx6": ("GL_ARB_multitexture",)}
TIERS = ("base", "dx6", "dx7", "dx9")


def held(name, recs, ta, tier, tier_card):
    """A run held to tier: the tests above it skipped with why=needs_<their tier>:... and forced=tier, the rest
    drawn as in a (but at the base tier GB0SMK on one unit, GTOWN by its fallback). The records by test."""
    tt = well_formed(name, recs, registry.select("all", "glbench"))
    check(recs["H"] and recs["H"][0].get("tier") == tier and recs["H"][0].get("tier_card") == tier_card,
          "%s: the H line says %s, forced from the card's tier" % (name, tier))
    for (tid, mode), t in tt.items():
        need = registry.entry(tid)["floor"]             # (the least tier it runs on: its own, or its fallback's)
        if TIERS.index(need) > TIERS.index(tier):
            why = str(t.get("why", ""))
            check(t["status"] == "skip" and why.startswith("needs_%s:" % need) and all(x in why for x in NEEDS[need])
                  and t.get("forced") == tier,
                  "%s %s: skipped with why=needs_%s:..., forced=%s (got %s why=%s forced=%s)" %
                  (name, tid, need, tier, t["status"], why, t.get("forced")))
        elif tid == "GB0SMK" and tier == "base":
            check(t["status"] == "ok" and t.get("units") == 1.0 and t.get("crc") != ta[(tid, mode)]["crc"],
                  "%s: the smoke test on one texture unit, a different frame" % name)
        elif tid == "GTOWN" and tier == "base":
            check(t["status"] == "ok" and t.get("passes") == 2.0 and t.get("forced") is None,
                  "%s: GTOWN below its tier by its fallback (passes=2): %s passes=%s" % (name, t["status"],
                                                                                      t.get("passes")))
        else:
            check(t["status"] == "ok" and t.get("crc") == ta[(tid, mode)].get("crc"),
                  "%s %s: ok and drawn as before (%s, crc %s against %s)" % (name, tid, t["status"], t.get("crc"),
                                                                           ta[(tid, mode)].get("crc")))
    return tt


def town(recs, by, mode):
    """GTOWN's record in a run of every test: one pass, its work a frame within the DX6 budget, a lit picture,
    the S line its score."""
    t = by.get(("GTOWN", mode), {})
    check(t.get("status") == "ok" and t.get("group") == "game" and t.get("tier") == "dx6" and t.get("passes") == 1.0,
          "a GTOWN: ok, group game, tier dx6, one pass (%s)" % {k: t.get(k) for k in ("status", "group", "passes")})
    check(isinstance(t.get("draws"), float) and 20 <= t["draws"] <= 150 and t.get("draws_max", 999) <= 150,
          "a GTOWN: draws a frame %s (max %s) within 150" % (t.get("draws"), t.get("draws_max")))
    check(2000 <= t.get("tris_frame", 0) <= 6000 and t.get("tris_max", 99999) <= 7500,
          "a GTOWN: %s triangles a frame (max %s) within the budget" % (t.get("tris_frame"), t.get("tris_max")))
    path = os.path.join(OUT, "a", "BGTOWN.PPM")
    if check(os.path.exists(path), "a GTOWN: its frame saved"):
        data = open(path, "rb").read()
        body = data[data.index(b"255\n") + 4:]
        lum = sum(body[::97]) / max(1, len(body[::97]))
        check(70 <= lum <= 220, "a GTOWN: its frame neither dark nor blank (mean %.0f)" % lum)
    srec = [r for r in recs["S"] if "GTOWN" in r]
    check(srec and srec[0].get("GTOWN") == t.get("fps"), "a: the S line scores GTOWN")


def mean_lum(path):
    data = open(path, "rb").read()
    body = data[data.index(b"255\n") + 4:]
    return sum(body[::97]) / max(1, len(body[::97]))


def forest(recs, by, mode):
    """GFORS's record in a run of every test: ok, its programs' full variants, no samples, its work a frame within
    the DX9 budget (the story's opening: the busiest stretch), a lit picture, the S line its score."""
    t = by.get(("GFORS", mode), {})
    check(t.get("status") == "ok" and t.get("group") == "game" and t.get("tier") == "dx9" and t.get("lite") == 0.0
          and t.get("samples") == 0.0,
          "a GFORS: ok, group game, tier dx9, lite=0, samples=0 (%s)" %
          {k: t.get(k) for k in ("status", "group", "tier", "lite", "samples", "why")})
    check(isinstance(t.get("draws"), float) and 60 <= t["draws"] <= 300 and t.get("draws_max", 999) <= 400,
          "a GFORS: draws a frame %s (max %s) within 400" % (t.get("draws"), t.get("draws_max")))
    check(30000 <= t.get("tris_frame", 0) <= 75000 and t.get("tris_max", 999999) <= 90000,
          "a GFORS: %s triangles a frame (max %s) within the budget" % (t.get("tris_frame"), t.get("tris_max")))
    path = os.path.join(OUT, "a", "BGFORS.PPM")
    if check(os.path.exists(path), "a GFORS: its frame saved"):
        lum = mean_lum(path)
        check(60 <= lum <= 220, "a GFORS: its frame neither dark nor blank (mean %.0f)" % lum)
    srec = [r for r in recs["S"] if "GFORS" in r]
    check(srec and srec[0].get("GFORS") == t.get("fps"), "a: the S line scores GFORS")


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
    check(all(t["status"] == "ok" for t in ta.values()), "a: every test ok on Mesa (tier %s): %s" %
          (a["H"][0].get("tier") if a["H"] else "?", [k[0] for k, t in ta.items() if t["status"] != "ok"]))
    for k, t in ta.items():
        tb_k = tb.get(k, {})
        check(tb_k.get("crc") == t.get("crc"), "%s: CRC %s, then %s" % (k[0], t.get("crc"), tb_k.get("crc")))
        name = "B%s.PPM" % k[0]
        pa, pb = os.path.join(OUT, "a", name), os.path.join(OUT, "b", name)
        check(os.path.exists(pa) and os.path.exists(pb) and open(pa, "rb").read() == open(pb, "rb").read(),
              "%s: the same frame saved both times" % name)
        for key in ("visible", "samples", "queries", "copies", "changes"):     # (the notes a frame can change)
            check(t.get(key) == tb_k.get(key), "%s: %s=%s, then %s" % (k[0], key, t.get(key), tb_k.get(key)))
    mode = "640x480"
    for tid in ("GF4T1", "GF4T16", "GF4B1", "GF4B16"):
        check(isinstance(ta.get((tid, mode), {}).get("us_change"), float),
              "a %s: us_change against %s" % (tid, registry.entry(tid)["derive"]))
    check(not any("us_change" in t for k, t in ta.items() if not registry.entry(k[0])["derive"]),
          "a: us_change on the state-change tests only")
    check(ta.get(("GF5MSA", mode), {}).get("samples") == 0.0, "a GF5MSA: samples=0 (OSMesa's screen)")
    check(ta.get(("GF5OCC", mode), {}).get("queries") == 256.0 and ta[("GF5OCC", mode)].get("visible", 0) > 0,
          "a GF5OCC: 256 queries, some quads seen")
    check(ta.get(("GF2HLT", mode), {}).get("tnl") == 0.0, "a GF2HLT: tnl=0 (drawn by GLBENCH_FAKE_TNL)")
    town(a, ta, mode)
    forest(a, ta, mode)

    card = a["H"][0].get("tier") if a["H"] else "?"
    c, _ = run("c", common, {"GLBENCH_TIER": "dx6"})
    held("c", c, ta, "dx6", card)
    d, _ = run("d", common + ["--tier", "base"])
    d_by = held("d", d, ta, "base", card)

    e, _ = run("e", ["--tests", "GF1FIL", "--modes", "320x240,400x300", "--frames", "3", "-fixed"])
    te = well_formed("e", e, ["GF1FIL"], 3)
    check(sorted(h.get("mode") for h in e["H"]) == ["320x240", "400x300"] and len(te) == 2,
          "e: an H and a T line in each of two modes")

    f, _ = run("f", ["--tests", "GF2H16,GF2HLT", "--frames", "3", "-fixed"], {"GLBENCH_FAKE_TNL": "0"})
    tf = well_formed("f", f, ["GF2H16", "GF2HLT"], 3)
    check(all(t["status"] == "skip" and t.get("why") == "needs_GL_DGL_hw_tnl" for t in tf.values()),
          "f: the hardware-transform tests skipped with why=needs_GL_DGL_hw_tnl on OSMesa")

    g, _ = run("g", ["--tests", "GF5MSA", "--frames", "3", "-fixed", "-samples", "4"])
    tg = well_formed("g", g, ["GF5MSA"], 3)
    check(all(t["status"] == "skip" and t.get("why") == "needs_samples:asked_4_got_0" for t in tg.values()),
          "g: the MSAA test skipped when samples were asked for and none given")

    h, _ = run("h", ["--tests", "GTOWN", "--frames", str(FRAMES), "-fixed"], {"GLBENCH_TIER": "base"})
    th = well_formed("h", h, ["GTOWN"])
    tg_d = d_by.get(("GTOWN", mode), {})
    for t in th.values():
        check(t["status"] == "ok" and t.get("passes") == 2.0 and t.get("crc") == tg_d.get("crc"),
              "h: GTOWN at GLBENCH_TIER=base: the fallback, as --tier base drew it (crc %s, d's %s)" %
              (t.get("crc"), tg_d.get("crc")))

    i, _ = run("i", ["--tests", "GFORS", "--frames", "3", "-fixed"], {"GLBENCH_TIER": "dx7"})
    ti = well_formed("i", i, ["GFORS"], 3)
    for t in ti.values():
        why = str(t.get("why", ""))
        check(t["status"] == "skip" and why.startswith("needs_dx9:") and all(x in why for x in NEEDS["dx9"]) and
              t.get("forced") == "dx7", "i: GFORS at GLBENCH_TIER=dx7 skipped with why=needs_dx9:... (%s %s)" %
              (t["status"], why))

    ta_f = ta.get(("GFORS", mode), {})
    for name, args, env, want in (("j", [], {"GFORS_LITE": "1"}, {"lite": 15.0, "samples": 0.0}),
                                  ("k", ["-samples", "4"], {}, {"lite": 0.0, "samples": 4.0})):
        crcs = []
        for rep in ("1", "2"):
            r, _ = run(name + rep, ["--tests", "GFORS", "--frames", "3", "-fixed", "--shots"] + args, env)
            tr = well_formed(name + rep, r, ["GFORS"], 3)
            for t in tr.values():
                check(t["status"] == "ok" and all(t.get(k) == v for k, v in want.items()),
                      "%s: GFORS ok with %s (got %s)" % (name + rep, want, {k: t.get(k) for k in want}))
                crcs.append(t.get("crc"))
            path = os.path.join(OUT, name + rep, "BGFORS.PPM")
            if check(os.path.exists(path), "%s: GFORS's frame saved" % (name + rep)):
                lum = mean_lum(path)
                check(60 <= lum <= 220, "%s: GFORS's frame neither dark nor blank (mean %.0f)" % (name + rep, lum))
        check(len(crcs) == 2 and crcs[0] == crcs[1] and crcs[0] != ta_f.get("crc"),
              "%s: GFORS the same frame twice, not a's (%s, a's %s)" % (name, crcs, ta_f.get("crc")))

    print("glbench test: %d checks, %d failures (records in %s)" % (checks, failures, os.path.relpath(OUT, ROOT)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
