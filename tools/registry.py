#!/usr/bin/env python3
"""DOSBench's test registry: src/core/tests.json, read by everything.

  registry.py gen OUT.h [--prog P]   the C header a program includes: dosbench (BENCHG, BENCHGL and DBMENU,
                                     the default) or glbench (GLBENCH), each with its own rows only
  registry.py check                  validate the registry (also against tools/games.json)
  registry.py list [SEL] [--prog P]  the tests a selection runs, in run order
  registry.py selftest               the selection fixture tests/fixtures/select.txt

tools/report.py and tools/run.py import it. Standard library only.
"""
import json
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REGISTRY = os.path.join(ROOT, "src", "core", "tests.json")
GAMES = os.path.join(ROOT, "tools", "games.json")
# The code that draws each program's tests (a test_impl in src/core, or GLBENCH's src/glbench/t_*.c).
IMPLS = {"dosbench": ("basic", "fill", "tri", "tex", "sub", "state", "model", "level", "scene"),
         "glbench": ("gbsmoke", "gbprog", "gbfill", "gbtri", "gbtex", "gbsub", "gbstate", "gbplane", "gbcube",
                     "gbrtt", "gbshadow", "gbmsaa", "gbocc", "gbtown", "gbharb")}
IMPLS["glbench"] += ("gbcanyon",)      # GCANY, Canyon: the base tier's game test
IMPLS["glbench"] += ("gbforest",)      # GFORS, Forest: the DX9 tier's game test
PROGS = tuple(IMPLS)
# GLBENCH's feature tiers, lowest first (src/glbench/caps.c, docs/glosbench.md).
TIERS = ("base", "dx6", "dx7", "dx9")
# GLBENCH's feature tests after G3: the Z-only fill, point sprites, the high polygon count.
IMPLS["glbench"] += ("gbzonly", "gbsprite", "gbhipoly")

_reg = None


def load():
    """The registry with every test's inherited and default fields filled in."""
    global _reg
    if _reg is None:
        reg = json.load(open(REGISTRY))
        by = {}
        gsecs = {g["id"]: g.get("secs", 0) for g in reg["groups"]}
        for g in reg["groups"] + reg["presets"]:
            g.setdefault("prog", "dosbench")
        for t in reg["tests"]:
            if t.get("parent"):
                t["group"] = by[t["parent"]]["group"]
            t.setdefault("secs", gsecs.get(t["group"], 0))
            t.setdefault("parent", "")
            t.setdefault("suite", False)
            t.setdefault("metric", "fps")
            t.setdefault("unit", "fps")
            t.setdefault("weight", 0)
            t.setdefault("param", 0)
            t.setdefault("file", "")
            t.setdefault("gl_only", False)
            t.setdefault("headline", "")
            t.setdefault("derive", "")
            t.setdefault("budget", {})
            t.setdefault("prog", by[t["parent"]]["prog"] if t["parent"] else "dosbench")
            t.setdefault("tier", "")
            t.setdefault("floor", t["tier"])
            by[t["id"]] = t
        reg["by_id"] = by
        _reg = reg
    return _reg


def tests_in_order(prog=None):
    """Every row, suites included, in run order: every program's, or one program's."""
    return [t for t in load()["tests"] if prog is None or t["prog"] == prog]


def entry(tid):
    return load()["by_id"].get(tid)


def primary(tid):
    """(T-line key, unit) a test is judged by; fps for anything not in the registry (the games)."""
    t = entry(tid)
    return (t["metric"], t["unit"]) if t else ("fps", "fps")


def group_title(gid):
    for g in load()["groups"]:
        if g["id"] == gid:
            return g["title"]
    return {"game": "Real games (not in the score)"}.get(gid, gid)


def order_index(tid):
    for i, t in enumerate(tests_in_order()):
        if t["id"] == tid:
            return i
    return 10000


def _tokens(sel):
    return [x for x in sel.replace(" ", ",").split(",") if x]


def selected(t, sel):
    """Whether a leaf test runs for a --tests list (bench.c and select.c follow the same rules). A program's
    header holds its own rows only, so callers ask within one program (select's prog)."""
    reg = load()
    presets = {p["id"]: p["tests"] for p in reg["presets"] if p["prog"] == t["prog"]}
    for tok in _tokens(sel):
        if tok in presets:
            if selected(t, presets[tok]):
                return True
        elif (tok == "all" or tok == t["group"] or tok == t["id"] or tok == t["parent"]
              or (len(tok) <= 3 and t["id"].startswith(tok))):
            return True
    return False


def select(sel, prog="dosbench"):
    """The leaf tests a --tests list runs in a program (dosbench: BENCHG and BENCHGL; glbench), in run order."""
    return [t["id"] for t in tests_in_order(prog) if not t["suite"] and selected(t, sel)]


def score_sum(pairs, scale):
    """scale x the weighted sum of [(weight, fps)], an fps of 0 counting 0; 0 if a weight is not positive
    (score.c's score_sum)."""
    if not pairs or any(w <= 0 or f < 0 for w, f in pairs):
        return 0.0
    return scale * sum(w * f for w, f in pairs)


def derived_pairs():
    """{test: baseline}: state-change cost = (test avg_ms - baseline avg_ms) / changes."""
    return {t["id"]: t["derive"] for t in tests_in_order() if t["derive"]}


def scored(prog="dosbench"):
    """A program's scored tests: DOSBench's scenes (BENCHG, BENCHGL), or GLBENCH's game tests."""
    return [t["id"] for t in tests_in_order(prog) if t["weight"] > 0]


def score_spec(prog="dosbench"):
    """A program's score block: DOSBench's geometric mean ("score"), GLOS Bench's weighted sum ("glbench_score")."""
    reg = load()
    return reg["glbench_score"] if prog == "glbench" else reg["score"]


def score(fps_by_id, weights=None, prog="dosbench"):
    """The score from {test: fps}; None unless every scored test (of the program) has a positive fps. Under a
    sum (GLBENCH) an fps of 0 is a test above the card's tier, counting 0; a missing one still gives None.
    weights {test: weight} replaces the registry's (report.py's selftest)."""
    sc = score_spec(prog)
    if weights is None:
        weights = {i: entry(i)["weight"] for i in scored(prog)}
    ws = [(w, fps_by_id.get(i)) for i, w in weights.items()]
    if sc["mean"] == "sum":
        if not ws or any(f is None or f < 0 for _, f in ws):
            return None
        return score_sum(ws, sc["scale"])
    if not ws or any(f is None or f <= 0 for _, f in ws):
        return None
    return score_of(ws, sc["scale"])


def check():
    reg = load()
    errs = []
    ids = set()
    groups = {g["id"] for g in reg["groups"]}
    gprog = {g["id"]: g["prog"] for g in reg["groups"]}
    presets = {p["id"] for p in reg["presets"]}
    for g in reg["groups"] + reg["presets"]:
        if g["prog"] not in PROGS:
            errs.append("group or preset %s: unknown prog %s" % (g["id"], g["prog"]))
    for t in reg["tests"]:
        tid = t["id"]
        if tid in ids:
            errs.append("%s: duplicate id" % tid)
        ids.add(tid)
        if len(tid) > 7 or not tid.isalnum() or tid != tid.upper():
            errs.append("%s: ids are at most 7 upper-case letters or digits (8.3 shot names)" % tid)
        if tid.lower() in groups or tid.lower() in presets or tid.lower() == "all":
            errs.append("%s: clashes with a group or preset name" % tid)
        if t["group"] not in groups:
            errs.append("%s: unknown group %s" % (tid, t["group"]))
        elif gprog[t["group"]] != t["prog"]:
            errs.append("%s: in %s, a group of %s" % (tid, t["prog"], gprog[t["group"]]))
        if t["prog"] not in PROGS:
            errs.append("%s: unknown prog %s" % (tid, t["prog"]))
        if t["prog"] == "glbench" and not t["suite"] and t["tier"] not in TIERS:
            errs.append("%s: GLBENCH's tests name a tier (%s)" % (tid, ", ".join(TIERS)))
        if t["prog"] != "glbench" and t["tier"]:
            errs.append("%s: only GLBENCH's tests have a tier" % tid)
        if t["tier"] in TIERS and (t["floor"] not in TIERS or TIERS.index(t["floor"]) > TIERS.index(t["tier"])):
            errs.append("%s: its floor (the least tier it runs on, with a fallback) is a tier at most its own" % tid)
        if t["suite"]:
            if t.get("impl"):
                errs.append("%s: a suite has no impl" % tid)
            if t["headline"] and (t["headline"] not in reg["by_id"] or reg["by_id"][t["headline"]]["parent"] != tid):
                errs.append("%s: headline %s is not one of its phases" % (tid, t["headline"]))
            continue
        if t["parent"] and (t["parent"] not in reg["by_id"] or not reg["by_id"][t["parent"]]["suite"]):
            errs.append("%s: parent %s is not a suite listed before it" % (tid, t["parent"]))
        if t.get("impl") not in IMPLS.get(t["prog"], ()):
            errs.append("%s: unknown impl %s" % (tid, t.get("impl")))
        if t["derive"] and t["derive"] not in reg["by_id"]:
            errs.append("%s: derive baseline %s unknown" % (tid, t["derive"]))
        if t["weight"] and t["prog"] == "dosbench" and (t["gl_only"] or t["group"] != "scene"):
            errs.append("%s: only scene tests that run on both APIs are scored" % tid)
        if t["weight"] and t["prog"] == "glbench" and t["group"] != "game":
            errs.append("%s: only GLBENCH's game tests are scored" % tid)
    leaves = [t for t in reg["tests"] if not t["suite"] and t["prog"] == "dosbench"]
    if len(leaves) > 96:
        errs.append("%d tests: the menu holds at most 96" % len(leaves))
    for p in reg["presets"]:
        for tok in _tokens(p["tests"]):
            if tok not in groups and tok not in ids:
                errs.append("preset %s: unknown %s" % (p["id"], tok))
            elif tok in groups and gprog[tok] != p["prog"]:
                errs.append("preset %s: group %s is another program's" % (p["id"], tok))
    if os.path.exists(GAMES):
        for gid in json.load(open(GAMES)):
            if gid in ids:
                errs.append("%s: in both the registry and tools/games.json" % gid)
    return errs


def c_str(s):
    return '"' + s.replace("\\", "\\\\").replace('"', "\\\"") + '"'


def gen(out, prog="dosbench"):
    """The C header of one program's rows (its groups, presets and tests; DB_TIER for GLBENCH's tiers)."""
    reg = load()
    lines = ["/* GENERATED by tools/registry.py from src/core/tests.json (prog %s) - do not edit." % prog,
             " * X-macros: define the ones you need before including (no include guard). */",
             "#ifndef DB_IMPL", "#define DB_IMPL(name)", "#endif",
             "#ifndef DB_GROUP", "#define DB_GROUP(id, title)", "#endif",
             "#ifndef DB_PRESET", "#define DB_PRESET(id, title, tests)", "#endif",
             "#ifndef DB_SUITE", "#define DB_SUITE(id, group, title, what, headline)", "#endif",
             "#ifndef DB_TEST",
             "#define DB_TEST(id, group, parent, impl, param, file, flags, metric, unit, weight, secs, derive, title, what)",
             "#endif",
             "#ifndef DB_TIER", "#define DB_TIER(id, tier)", "#endif",
             "#ifndef DB_FLOOR", "#define DB_FLOOR(id, floor)", "#endif"]
    tests = tests_in_order(prog)
    used = []
    for t in tests:
        if not t["suite"] and t["impl"] not in used:
            used.append(t["impl"])
    lines += ["DB_IMPL(%s)" % i for i in used]
    lines += ["DB_GROUP(%s, %s)" % (c_str(g["id"]), c_str(g["title"])) for g in reg["groups"] if g["prog"] == prog]
    lines += ["DB_PRESET(%s, %s, %s)" % (c_str(p["id"]), c_str(p["title"]), c_str(p["tests"]))
              for p in reg["presets"] if p["prog"] == prog]
    for t in tests:
        if t["suite"]:
            lines.append("DB_SUITE(%s, %s, %s, %s, %s)" % (c_str(t["id"]), c_str(t["group"]), c_str(t["title"]),
                                                          c_str(t["what"]), c_str(t["headline"])))
        else:
            flags = (1 if t["gl_only"] else 0) | (2 if t["file"] else 0)
            lines.append("DB_TEST(%s, %s, %s, %s, %d, %s, %d, %s, %s, %d, %.1f, %s, %s, %s)" % (
                c_str(t["id"]), c_str(t["group"]), c_str(t["parent"]), t["impl"], t["param"],
                c_str(t["file"]) if t["file"] else "NULL", flags, c_str(t["metric"]), c_str(t["unit"]),
                t["weight"], t["secs"], c_str(t["derive"]), c_str(t["title"]), c_str(t["what"])))
    lines += ["DB_TIER(%s, %s)" % (c_str(t["id"]), c_str(t["tier"])) for t in tests if t["tier"]]
    lines += ["DB_FLOOR(%s, %s)" % (c_str(t["id"]), c_str(t["floor"])) for t in tests if t["tier"] and t["floor"] != t["tier"]]
    sc = score_spec(prog)
    lines += ["#undef DB_IMPL", "#undef DB_GROUP", "#undef DB_PRESET", "#undef DB_SUITE", "#undef DB_TEST", "#undef DB_TIER",
              "#undef DB_FLOOR",
              "#ifndef DB_SCORE_SCALE", "#define DB_SCORE_SCALE %.1f" % sc["scale"],
              "#define DB_SCORE_VER %d" % sc["scorever"], "#define DB_SCORE_SUM %d" % (sc["mean"] == "sum"),
              "#endif"]
    text = "\n".join(lines) + "\n"
    if not os.path.exists(out) or open(out).read() != text:   # keep the date: no needless rebuilds
        os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
        open(out, "w").write(text)


def score_of(pairs, scale=None):
    """scale x the weighted geometric mean of [(weight, fps)]; 0 if any is not positive (score.c's score_of)."""
    if scale is None:
        scale = load()["score"]["scale"]
    if not pairs or any(w <= 0 or f <= 0 for w, f in pairs):
        return 0.0
    return scale * math.exp(sum(w * math.log(f) for w, f in pairs) / sum(w for w, _ in pairs))


def selftest_score():
    """tests/fixtures/score.txt (geometric) and score_sum.txt (GLOS Bench's sum): 'w:fps ... -> score' per line."""
    bad = n = 0
    for line in open(os.path.join(ROOT, "tests", "fixtures", "score.txt")):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        left, _, want = line.partition("->")
        pairs = [(float(w), float(f)) for w, f in (x.split(":") for x in left.split())]
        n += 1
        if round(score_of(pairs, 100.0)) != int(want):
            print("registry selftest: score %s = %.1f, want %s" % (left.strip(), score_of(pairs, 100.0), want.strip()))
            bad += 1
    for line in open(os.path.join(ROOT, "tests", "fixtures", "score_sum.txt")):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        left, _, want = line.partition("->")
        pairs = [(float(w), float(f)) for w, f in (x.split(":") for x in left.split())]
        n += 1
        if round(score_sum(pairs, 10.0)) != int(want):
            print("registry selftest: sum %s = %.1f, want %s" % (left.strip(), score_sum(pairs, 10.0), want.strip()))
            bad += 1
    print("registry selftest: %d score cases, %d failures" % (n, bad))
    return bad


def selftest():
    """tests/fixtures/select.txt: '<list> -> <ids in run order>' per line."""
    path = os.path.join(ROOT, "tests", "fixtures", "select.txt")
    bad = 0
    n = 0
    for line in open(path):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        sel, _, want = line.partition("->")
        got = " ".join(select(sel.strip()))
        n += 1
        if got != " ".join(want.split()):
            print("registry selftest: %s -> %s, want %s" % (sel.strip(), got, want.strip()))
            bad += 1
    # GLBENCH's rows never reach the other programs' selection, nor theirs GLBENCH's.
    gf1 = "GF1FLT GF1GOU GF1PNT GF1FIL GF1BLD GF1FOG GF1MTX GF1ZON GF1ZFB GF1BWD"
    for sel, prog, want in (("smoke", "glbench", "GB0SMK GB0SM9"), ("GB0", "glbench", "GB0SMK GB0SM9"),
                            ("GB0SMK", "dosbench", ""), ("S1TEXP", "glbench", ""), ("GF1", "glbench", gf1),
                            ("GB0SM9,GF1", "glbench", "GB0SM9 " + gf1), ("GF4T1,GF4D1", "glbench", "GF4D1 GF4T1"),
                            ("GF1FIL", "dosbench", "")):
        got = " ".join(select(sel, prog))
        n += 1
        if got != want:
            print("registry selftest: %s (%s) -> %s, want %s" % (sel, prog, got, want))
            bad += 1
    # every GLBENCH test is a smoke, game or feature test, and "all" is the three groups in run order
    every, groups = select("all", "glbench"), select("smoke,game,feature", "glbench")
    n += 1
    games = select("game", "glbench")
    if not every or every != groups or not every[0].startswith("GB0") or "GTOWN" not in games or \
            any(entry(t)["group"] != "game" for t in games):
        print("registry selftest: glbench all -> %s, want smoke, game, then feature (%s)" % (every, groups))
        bad += 1
    print("registry selftest: %d cases, %d failures" % (n, bad))
    return bad


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    args = sys.argv[2:]
    prog = "dosbench"
    if "--prog" in args:
        i = args.index("--prog")
        prog = args[i + 1] if i + 1 < len(args) else ""
        del args[i:i + 2]
        if prog not in PROGS:
            sys.exit("registry: --prog is one of %s" % ", ".join(PROGS))
    if cmd == "gen" and len(args) == 1:
        errs = check()
        if errs:
            sys.exit("registry: " + "\nregistry: ".join(errs))
        gen(args[0], prog)
    elif cmd == "check":
        errs = check()
        for e in errs:
            print("registry: " + e)
        sys.exit(1 if errs else 0)
    elif cmd == "list":
        print(" ".join(select(args[0] if args else "all", prog)))
    elif cmd == "selftest":
        sys.exit(1 if selftest() + selftest_score() else 0)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
