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
  v      GFORS with GFORS_LITE=1: every fragment program family on its cheaper variant (lite=f), a different frame,
         twice the same
  w      GFORS with -samples 4: drawn multisampled (Mesa's llvmpipe gives no samples to the screen: a multisampled
         framebuffer, resolved to it), its foliage by alpha to coverage (samples=4), twice the same frame
  i      the point sprites hidden (GLBENCH_NOEXT): GF5SPR skipped with why=needs_GL_ARB_point_sprite

The feature tests after G3 in a (feature_notes): the high polygon count's lights and triangles, the Z-only
fill's frame the clear's colour alone (the colour writes masked), the bandwidth fill's depths and its estimate,
the fragment programs' instruction counts, the sprites' points.
  r      GCANY (the base tier's game test, GCANY.PAK) its whole story: its triangles and draws a frame within the
         budget a Pentium II and G200 can draw
  s, t   GCANY held to DX7 (--tier dx7) and to DX9 (GLBENCH_TIER=dx9): the same frame as a's (one unit, one pass
         at every tier)

GTOWN in a and b: its record (group game, tier dx6, one pass, its draws and triangles a frame within budget), the
same frame both times, a picture neither dark nor blank; the S line its score. GCANY likewise (group game, tier
base), and at DX6 and the base tier (c, d) drawn as in a. GFORS likewise (group game, tier dx9, every program its full variant, no samples, its draws and triangles within the DX9 budget).

GHARB (the DX7 game test, GHARB.PAK from build/data), the same in a and b (tier dx7, its budget), skipped below DX7 in
c and d, and:
  i      held to DX7 (GLBENCH_TIER=dx7, the paths a DX7 card takes): the cube map's reflections, one pass on Mesa's
         eight units, the same frame as a (a higher tier draws it the same)
  j, k   GLBENCH_NOCUBE=1 (the Quadro2's way: no cube maps): the sphere map's reflections, a frame of its own, the
         same both times
  l      GHARB_UNITS=2 (a two-unit card's way, the Quadro2's): the bump-mapped surfaces' lightmap a second pass
         (passes=2)
  m      GLBENCH_NOS3TC=1: the S3TC blocks decoded to 565 and 4444 at load, the picture as i's but for rounding
  n      GHARB_CLEAR=1: over all 950 frames, every hull's plan (a rectangle as wide as the hull at its sheer) where
         the story puts it against every other hull's and every wall the water meets: none overlap; a boat under
         way keeps 5 m from any hull and 3 m from any wall, any two hulls 2 m apart, a moored one 0.3 m off its
         wall (alongside, its fenders between)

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
DATA = os.path.join(ROOT, "build", "data")            # GTOWN.PAK, GHARB.PAK and GCANY.PAK (make glbench-host makes them)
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


def feature_notes(by, mode):
    """The notes of the feature tests added after G3, in run a."""
    for tid, lights in (("GF2HL1", 1.0), ("GF2HL8", 8.0)):
        t = by.get((tid, mode), {})
        check(t.get("lights") == lights and t.get("objects") == 4.0 and t.get("tnl") == 0.0 and
              t.get("tris_frame") == 40000.0, "a %s: lights=%s, 4 objects, tnl=0 on OSMesa, 40000 triangles (%s)" %
              (tid, lights, {k: t.get(k) for k in ("lights", "objects", "tnl", "tris_frame")}))
    for tid, order in (("GF1ZON", "b2f"), ("GF1ZFB", "f2b")):
        t = by.get((tid, mode), {})
        check(t.get("order") == order, "a %s: order=%s (%s)" % (tid, order, t.get("order")))
        path = os.path.join(OUT, "a", "B%s.PPM" % tid)
        if check(os.path.exists(path), "a %s: its frame saved" % tid):
            data = open(path, "rb").read()
            body = data[data.index(b"255\n") + 4:]
            check(len(set(body[i:i + 3] for i in range(0, len(body), 3 * 997))) == 1,
                  "a %s: the frame the clear's colour alone (colour writes masked)" % tid)
    t = by.get(("GF1BWD", mode), {})
    px = t.get("bytes_px", 0)
    check(t.get("colour_bits") in (16.0, 32.0) and t.get("depth_bits", 0) > 0 and
          px == 2 * (4 if t["colour_bits"] > 16 else 2) + (4 if t["depth_bits"] > 16 else 2) and
          abs(t.get("mbyte_s", 0) - t.get("mpix_s", 0) * px) <= 0.02 * px + 0.01,
          "a GF1BWD: colour_bits, depth_bits, bytes_px and mbyte_s = mpix_s x bytes_px (%s)" %
          {k: t.get(k) for k in ("colour_bits", "depth_bits", "bytes_px", "mpix_s", "mbyte_s")})
    for tid, alu in (("GF5FPS", 4.0), ("GF5FPM", 16.0), ("GF5FPL", 48.0)):
        t = by.get((tid, mode), {})
        check(t.get("alu") == alu and t.get("tex") == 2.0 and t.get("native") == 1.0,
              "a %s: alu=%s tex=2 native=1 (%s)" % (tid, alu, {k: t.get(k) for k in ("alu", "tex", "nalu", "native")}))
    t = by.get(("GF5SPR", mode), {})
    check(t.get("points") == 5120.0 and t.get("kpoint_s", 0) > 0 and t.get("mpix_s", 0) > 0,
          "a GF5SPR: 5120 points, kpoint_s and mpix_s (%s)" % {k: t.get(k) for k in ("points", "kpoint_s", "mpix_s")})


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


def harb(recs, by, mode):
    """GHARB's record in a run of every test: tier dx7, the cube map's reflections, its work a frame within the DX7
    budget, a lit picture, the S line its score."""
    t = by.get(("GHARB", mode), {})
    check(t.get("status") == "ok" and t.get("group") == "game" and t.get("tier") == "dx7" and t.get("refl") == "cube"
          and t.get("passes") == 1.0,
          "a GHARB: ok, group game, tier dx7, cube maps, one pass (%s)" %
          {k: t.get(k) for k in ("status", "group", "tier", "refl", "passes")})
    check(isinstance(t.get("draws"), float) and 20 <= t["draws"] <= 300 and t.get("draws_max", 999) <= 300,
          "a GHARB: draws a frame %s (max %s) within 300" % (t.get("draws"), t.get("draws_max")))
    check(9000 <= t.get("tris_frame", 0) <= 23500 and t.get("tris_max", 99999) <= 23500,
          "a GHARB: %s triangles a frame (max %s) within the budget" % (t.get("tris_frame"), t.get("tris_max")))
    path = os.path.join(OUT, "a", "BGHARB.PPM")
    if check(os.path.exists(path), "a GHARB: its frame saved"):
        data = open(path, "rb").read()
        body = data[data.index(b"255\n") + 4:]
        lum = sum(body[::97]) / max(1, len(body[::97]))
        check(80 <= lum <= 220, "a GHARB: its frame neither dark nor blank (mean %.0f)" % lum)
    srec = [r for r in recs["S"] if "GHARB" in r]
    check(srec and srec[0].get("GHARB") == t.get("fps"), "a: the S line scores GHARB")


def harb_paths(ta, mode):
    """GHARB held to DX7, then by its own fallbacks: the sphere map (twice), two units, S3TC decoded."""
    one = ["--tests", "GHARB", "--frames", str(FRAMES), "-fixed"]
    got = {}
    for name, env, want in (("i", {"GLBENCH_TIER": "dx7"}, {"refl": "cube", "passes": 1.0}),
                            ("j", {"GLBENCH_TIER": "dx7", "GLBENCH_NOCUBE": "1"}, {"refl": "sphere", "passes": 1.0}),
                            ("k", {"GLBENCH_TIER": "dx7", "GLBENCH_NOCUBE": "1"}, {"refl": "sphere", "passes": 1.0}),
                            ("l", {"GLBENCH_TIER": "dx7", "GHARB_UNITS": "2"}, {"refl": "cube", "passes": 2.0}),
                            ("m", {"GLBENCH_TIER": "dx7", "GLBENCH_NOS3TC": "1"}, {"refl": "cube", "passes": 1.0})):
        r, _ = run(name, one, env)
        tt = well_formed(name, r, ["GHARB"])
        t = tt.get(("GHARB", mode), {})
        check(r["H"] and r["H"][0].get("tier") == "dx7", "%s: the H line says dx7" % name)
        check(t.get("status") == "ok" and all(t.get(k) == v for k, v in want.items()),
              "%s GHARB: ok, %s (got %s)" % (name, want, {k: t.get(k) for k in ("status", "refl", "passes", "why")}))
        got[name] = t.get("crc")
    check(got["i"] == ta.get(("GHARB", mode), {}).get("crc"),
          "i: GHARB at DX7 draws a's frame (dx9 draws it the same): %s against %s" %
          (got["i"], ta.get(("GHARB", mode), {}).get("crc")))
    check(got["j"] == got["k"] and got["j"] != got["i"],
          "j, k: the sphere map's frame, the same both times and not the cube map's (%s, %s, %s)" %
          (got["j"], got["k"], got["i"]))
    check(got["l"] not in (None, "00000000") and got["m"] not in (None, "00000000"),
          "l, m: two units and decoded S3TC drawn (%s, %s)" % (got["l"], got["m"]))


# GHARB_CLEAR's limits, metres: a boat under way from any other hull and from any wall, any two hulls, any hull
# from a wall (a boat moored alongside)
CLEAR = {"under_way": 5.0, "under_way_walls": 3.0, "hulls": 2.0, "walls": 0.3}


def harb_clear():
    """GHARB's boats never touch: n, GHARB_CLEAR=1 (the test's own check over every frame of the story)."""
    r, _ = run("n", ["--tests", "GHARB", "--frames", "1", "-fixed"], {"GLBENCH_TIER": "dx7", "GHARB_CLEAR": "1"})
    well_formed("n", r, ["GHARB"], 1)
    line = [l for l in open(os.path.join(OUT, "n", "log.txt")) if l.startswith("HB-CLEAR ")]
    if not check(len(line) == 1, "n GHARB: one HB-CLEAR line (%d)" % len(line)):
        return
    print("glbench test: %s" % line[0].strip())
    words = line[0].split()
    got = {w.split("=")[0]: float(w.split("=")[1]) for w in words if "=" in w and w.split("=")[0] in CLEAR}
    over = [w for w in words if w.startswith("overlaps=")]
    check(over == ["overlaps=0"], "n GHARB: no hull overlaps another or a wall in any frame (%s)" % over)
    for key, least in CLEAR.items():
        check(got.get(key, -1.0) >= least, "n GHARB: clearance %s %s m, at least %s" % (key, got.get(key), least))
def canyon(recs, by, mode):
    """GCANY's record in a run of every test: one pass, a lit picture, the S line scores it."""
    t = by.get(("GCANY", mode), {})
    check(t.get("status") == "ok" and t.get("group") == "game" and t.get("tier") == "base" and t.get("passes") == 1.0,
          "a GCANY: ok, group game, tier base, one pass (%s)" % {k: t.get(k) for k in ("status", "group", "passes")})
    path = os.path.join(OUT, "a", "BGCANY.PPM")
    if check(os.path.exists(path), "a GCANY: its frame saved"):
        data = open(path, "rb").read()
        body = data[data.index(b"255\n") + 4:]
        lum = sum(body[::97]) / max(1, len(body[::97]))
        check(70 <= lum <= 220, "a GCANY: its frame neither dark nor blank (mean %.0f)" % lum)
    srec = [r for r in recs["S"] if "GCANY" in r]
    check(srec and srec[0].get("GCANY") == t.get("fps"), "a: the S line scores GCANY")


def canyon_budget(t):
    """GCANY's whole story: triangles and draws a frame for a Pentium II and G200 (docs/glosbench.md)."""
    check(t.get("status") == "ok" and t.get("frames") == 875.0, "i GCANY: the whole story drawn (%s frames)" %
          t.get("frames"))
    check(2000 <= t.get("tris_frame", 0) <= 3300 and t.get("tris_max", 99999) <= 5600,
          "i GCANY: %s triangles a frame (max %s) within the budget" % (t.get("tris_frame"), t.get("tris_max")))
    check(isinstance(t.get("draws"), float) and t["draws"] <= 60 and t.get("draws_max", 999) <= 80,
          "i GCANY: draws a frame %s (max %s) within 60 (80)" % (t.get("draws"), t.get("draws_max")))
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
    feature_notes(ta, mode)
    town(a, ta, mode)
    harb(a, ta, mode)
    canyon(a, ta, mode)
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

    harb_paths(ta, mode)
    harb_clear()
    i, _ = run("q", ["--tests", "GF5SPR", "--frames", "3", "-fixed"],
               {"GLBENCH_NOEXT": "GL_ARB_point_sprite,GL_NV_point_sprite"})
    ti = well_formed("q", i, ["GF5SPR"], 3)
    check(all(t["status"] == "skip" and t.get("why") == "needs_GL_ARB_point_sprite" for t in ti.values()),
          "q: the point sprites hidden, GF5SPR skipped with why=needs_GL_ARB_point_sprite")
    i, _ = run("r", ["--tests", "GCANY", "--frames", "875", "-fixed"])
    ti = well_formed("r", i, ["GCANY"], 875)
    for t in ti.values():
        canyon_budget(t)
    tc_a = ta.get(("GCANY", mode), {})
    for name, args, env, tier in (("s", ["--tier", "dx7"], None, "dx7"), ("t", [], {"GLBENCH_TIER": "dx9"}, "dx9")):
        r, _ = run(name, ["--tests", "GCANY", "--frames", str(FRAMES), "-fixed"] + args, env)
        for t in well_formed(name, r, ["GCANY"]).values():
            check(t["status"] == "ok" and t.get("crc") == tc_a.get("crc") and t.get("passes") == 1.0,
                  "%s: GCANY at %s: the same frame as a's (crc %s, a's %s)" % (name, tier, t.get("crc"), tc_a.get("crc")))
    i, _ = run("u", ["--tests", "GFORS", "--frames", "3", "-fixed"], {"GLBENCH_TIER": "dx7"})
    ti = well_formed("u", i, ["GFORS"], 3)
    for t in ti.values():
        why = str(t.get("why", ""))
        check(t["status"] == "skip" and why.startswith("needs_dx9:") and all(x in why for x in NEEDS["dx9"]) and
              t.get("forced") == "dx7", "u: GFORS at GLBENCH_TIER=dx7 skipped with why=needs_dx9:... (%s %s)" %
              (t["status"], why))

    ta_f = ta.get(("GFORS", mode), {})
    for name, args, env, want in (("v", [], {"GFORS_LITE": "1"}, {"lite": 15.0, "samples": 0.0}),
                                  ("w", ["-samples", "4"], {}, {"lite": 0.0, "samples": 4.0})):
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
