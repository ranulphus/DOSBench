#!/usr/bin/env python3
"""DOSBench results: ingest measurement records, print tables, render a page.

  report.py ingest DIR [DIR...] [--source bench|loopa] [--pc NAME]
      Read DIR/files/RESULTS.TXT (a Loop A or bench job's output) or
      DIR/RESULTS.TXT and append its records to results/<pc>.jsonl (one JSON
      object per test result, header fields merged in; duplicates skipped).
      Each score (S line) is recomputed from its run's test lines; a
      difference is reported.
  report.py table [FILES...] [--latest] [--mode 640x480] [--include-loopa]
      Text tables: the score card (the DOSBench score per mode and target),
      then one row per test, one column per target (pc, card, api, impl).
  report.py cards [FILES...] [--pc NAME] [--include-loopa]
      One row per test and mode, one column per card (card @ pc when several
      PCs are shown): each test's figure (fps for the games; CPURATE's rating).
  report.py bound [FILES...] [--pc NAME] [--include-loopa]
      Per card and game: fps at each resolution, fps(highest)/fps(lowest), the
      share of the time the CPU waited for the card (DGL-STAT drain_ms) at the
      highest, and whether the game is CPU-bound, GPU-bound or MIXED there
      (docs/methodology.md).
  report.py specs [FILES...] [--include-loopa]
      Each measured card's textured fill (S1TEXP Mpix/s) against its peak in
      tools/specs.json; cards more than 25% below the median ratio flagged.
  report.py clocks [FILES...] [--pc NAME] [--include-loopa]
      Each card's clocks as a session's probes read them (the engine, the
      memory, the pixel clock: RetroGPU's clock readers) against its entry in
      tools/specs.json; a clock below 97% of the spec flagged (the fleet).
  report.py selftest
      Score lines against tests/fixtures/results.txt, the cards, bound, specs
      and clocks views on synthetic records (part of make tests-host).
  report.py html [FILES...] [--out out/report.html] [--include-loopa]
      A self-contained page: the score card, per-group tables, bar charts comparing targets,
      runs over time, and derived figures (state-change cost). Publish it as
      a private page when asked; nothing leaves the machine otherwise.

Records from Loop A describe the emulator, not hardware: they are kept
apart (source=loopa), left out of tables and pages unless asked for, and
marked "(emulator)" when included.
"""
import argparse
import glob
import html
import json
import os
import re
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ROOT, "results")

NUMERIC = re.compile(r"^-?\d+(\.\d+)?$")

# What each test is judged by, its group and the run order: the registry
# (src/core/tests.json through tools/registry.py). Tests it does not hold
# (the games' timedemos) are judged by fps and listed under their own group.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import registry  # noqa: E402

GROUPS = [(g["id"], g["title"]) for g in registry.load()["groups"]]
GROUPS += [] if any(g == "game" for g, _ in GROUPS) else [("game", registry.group_title("game"))]


def primary(test):
    return registry.primary(test)


def parse_line(line):
    parts = line.split()
    if not parts or parts[0] not in ("H", "T", "S"):
        return None
    rec = {"kind": parts[0]}
    for p in parts[1:]:
        if "=" in p:
            k, v = p.split("=", 1)
            rec[k] = float(v) if NUMERIC.match(v) and k not in ("run", "crc", "build", "session") else v
    return rec


def score_rec(s):
    """An S line as a record: the scenes' fps under "fps", the rest as is."""
    fixed = ("run", "prog", "tag", "api", "mode", "scorever", "status", "score", "scenes", "missing", "zero", "tier",
             "tier_card", "forced")
    rec = {k: v for k, v in s.items() if k in fixed}
    rec["fps"] = {k: v for k, v in s.items() if k.isupper()}      # test ids are upper case
    rec["rec"] = "score"
    return rec


def rescore(s, tests, weights=None):
    """Problems with an S record against its run's T records (same run and mode), as text."""
    prog = "glbench" if s.get("prog") == "GLBENCH" else "dosbench"
    spec = registry.score_spec(prog)
    fps = {t["test"]: t.get("fps") for t in tests if t.get("status") == "ok"}
    probs = []
    if s.get("scorever") != spec["scorever"]:
        return ["scorever %s, the registry's is %s: recomputation skipped" % (s.get("scorever"), spec["scorever"])]
    zero = [z for z in str(s.get("zero", "")).split(",") if z]
    if zero and spec["mean"] != "sum":
        probs.append("zero=%s under a geometric mean" % ",".join(zero))
    for z in zero:                              # (above the card's tier: its T line a skip why=needs_<tier>)
        t = [t for t in tests if t["test"] == z]
        if not t or t[0].get("status") != "skip" or not str(t[0].get("why", "")).startswith("needs_"):
            probs.append("%s counted 0, but its T line is %s" % (z, "missing" if not t else
                         "%s %s" % (t[0].get("status"), t[0].get("why", ""))))
        elif spec["mean"] == "sum":
            fps[z] = 0.0
    got = registry.score(fps, weights, prog)
    for tid, f in s["fps"].items():
        if fps.get(tid) is None or abs(fps[tid] - f) > 0.011:
            probs.append("%s %.2f fps, its T line %s" % (tid, f, fps.get(tid)))
    if s.get("status") in ("ok", "quick"):
        # (within 1, and what the T lines' fps rounded to 0.01 can move the score: a geometric mean's slow tests
        # most; a sum by scale x the weights' total x 0.005)
        if spec["mean"] == "sum":
            ws = weights or {i: registry.entry(i)["weight"] for i in registry.scored(prog)}
            tol = 1 + spec["scale"] * sum(ws.values()) * 0.0051
        else:
            tol = 1 + (got or 0) * 0.0051 * sum(1.0 / f for f in s["fps"].values() if f > 0) / max(1, len(s["fps"]))
        if got is None or abs(got - s.get("score", 0)) > tol:
            probs.append("score %s, recomputed %s" % (s.get("score"), "none" if got is None else "%.0f" % got))
    elif s.get("score") is not None:
        probs.append("status %s carries a score" % s.get("status"))
    return probs


def read_results(path, warn=None, weights=None):
    heads, tests, scores = {}, [], []
    for line in open(path, encoding="latin-1"):
        rec = parse_line(line.strip())
        if not rec:
            continue
        if rec["kind"] == "H":
            heads[(rec.get("run"), rec.get("mode"))] = rec
        elif rec["kind"] == "S":
            scores.append(score_rec(rec))
        else:
            tests.append(rec)
    out = []
    for t in tests + scores:
        h = heads.get((t.get("run"), t.get("mode")), {})
        rec = {k: v for k, v in h.items() if k not in ("kind",)}
        rec.update({k: v for k, v in t.items() if k != "kind"})
        out.append(rec)
    for s in scores:
        same = [t for t in tests if t.get("run") == s.get("run") and t.get("mode") == s.get("mode")]
        for p in rescore(s, same, weights):
            (warn or print)("report: %s run %s %s: %s" % (s.get("prog"), s.get("run"), s.get("mode"), p))
    return out


def rkey(r):
    return (r.get("run"), r.get("mode"), r.get("test") or "S")


def load(files):
    recs = []
    for f in files:
        for line in open(f):
            line = line.strip()
            if line:
                recs.append(json.loads(line))
    return recs


def default_files():
    return sorted(glob.glob(os.path.join(RESULTS, "*.jsonl")))


def card_label(r):
    """The card as its H line names it ("MGA-G400/G450 rev5 16MB"), or as a session's matrix gave it."""
    return str(r.get("card") or "?").replace("_", " ")


def target(r):
    """A column: where and how the numbers were taken (the PC, the card in it, the API, the runtime); a 32-bit
    colour run (a session's bpp=32) apart from the 16-bit ones."""
    where = r.get("pc") or "?"
    if r.get("source") == "loopa":
        where += " (emulator)"
    api = {"glide": "Glide", "cpu": "CPU"}.get(r.get("api"), "OpenGL")
    if r.get("bpp") == 32:
        api += " 32-bit"
    impl = r.get("impl", "")
    if r.get("tag") == "V":
        impl = "3dfx " + impl
    elif r.get("api") == "glide":
        impl = "MGA-Glide " + impl
    sub = r.get("submit", "arrays")
    if r.get("api") == "opengl" and sub != "arrays":
        api += "/" + sub
    return "%s | %s | %s | %s" % (where, card_label(r), api, impl.replace("_", " "))


# ---- ingest -------------------------------------------------------------
def results_file(pc, source, results=RESULTS):
    """results/<pc>.jsonl; emulator records (source loopa) in results/loopa-<pc>.jsonl, kept apart and not
    committed."""
    base = re.sub(r"[^A-Za-z0-9_.-]", "_", pc)
    if source == "loopa" and not base.startswith("loopa-"):
        base = "loopa-" + base
    return os.path.join(results, "%s.jsonl" % base)


def append_records(recs, out):
    """Append records to a results file, skipping those whose rkey (run, mode, test) it holds already; how
    many were written."""
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    seen = {rkey(r) for r in load([out])} if os.path.exists(out) else set()
    n = 0
    with open(out, "a") as f:
        for r in recs:
            if rkey(r) in seen:
                continue
            f.write(json.dumps(r, sort_keys=True) + "\n")
            seen.add(rkey(r))
            n += 1
    return n


def cmd_ingest(a):
    os.makedirs(RESULTS, exist_ok=True)
    total = 0
    for d in a.dirs:
        path = None
        for cand in (os.path.join(d, "files", "RESULTS.TXT"), os.path.join(d, "RESULTS.TXT"), d):
            if os.path.isfile(cand):
                path = cand
                break
        if not path:
            print("report: no RESULTS.TXT under %s" % d)
            continue
        pc = a.pc or os.path.basename(os.path.normpath(d if not os.path.isfile(d) else os.path.dirname(d)))
        if pc == "files":
            pc = os.path.basename(os.path.dirname(os.path.normpath(os.path.dirname(path))))
        recs = read_results(path)
        stamp = time.strftime("%Y-%m-%d %H:%M", time.localtime(os.path.getmtime(path)))
        out = results_file(pc, a.source)            # (emulator records: kept apart, not committed)
        for r in recs:
            r.update(source=a.source, pc=pc, when=stamp)
        n = append_records(recs, out)
        print("report: %s -> %s (%d new records)" % (path, os.path.relpath(out, ROOT), n))
        total += n
    return 0


# ---- selection ------------------------------------------------------------
def select(recs, a, kind="test"):
    """Test records with status ok (kind "test") or score records (kind "score"), filtered by the options."""
    if kind == "score":
        recs = [r for r in recs if r.get("rec") == "score"]
    else:
        recs = [r for r in recs if r.get("rec") != "score" and r.get("status") == "ok"]
    if not a.include_loopa:
        recs = [r for r in recs if r.get("source") != "loopa"]
    if a.mode:
        recs = [r for r in recs if r.get("mode") == a.mode]
    return recs


def latest_scores(recs):
    """The newest score record per (target, mode)."""
    best = {}
    for r in recs:
        k = (target(r), r.get("mode"))
        if k not in best or r.get("when", "") >= best[k].get("when", ""):
            best[k] = r
    return best


def score_cell(r):
    """('4356', 'quick run, 4/4 scenes') or ('incomplete', 'G2RACE skip') for a score record."""
    if r is None:
        return None, ""
    if r.get("scorever") != registry.score_spec("glbench" if r.get("prog") == "GLBENCH" else "dosbench")["scorever"]:
        return "old", "score version %s" % r.get("scorever")
    st = r.get("status")
    zero = [z for z in str(r.get("zero", "")).split(",") if z]
    zero = ", %s above the tier" % " ".join(zero) if zero else ""
    if r.get("forced"):
        zero += ", forced to %s" % r.get("tier")
    if st in ("ok", "quick") and r.get("score") is not None:
        return "%.0f" % r["score"], ("quick run, " if st == "quick" else "") + "%s scenes%s" % (r.get("scenes"), zero)
    why = ", ".join(m.replace(":", " ") for m in str(r.get("missing", "")).split(",") if m)
    return st, why or "%s scenes" % r.get("scenes")


SCORE_WHAT = ("100 x the geometric mean of the game scenes' average frame rates, from one program run per "
              "mode; no reference machine. A run that misses a scene has no score.")


def latest_by(recs):
    """The newest record per (target, mode, test)."""
    best = {}
    for r in recs:
        k = (target(r), r.get("mode"), r.get("test"))
        if k not in best or r.get("when", "") >= best[k].get("when", ""):
            best[k] = r
    return best


def derived(best, tgt, mode):
    """State-change cost: (test frame time - its baseline's) / changes, in
    microseconds, for the registry's derive pairs (S4T/S4B against S4D)."""
    out = {}
    for test, base in registry.derived_pairs().items():
        d = best.get((tgt, mode, base))
        r = best.get((tgt, mode, test))
        if d and r:
            changes = float(str(r.get("changes", 0)) or 0)
            if changes:
                out[test] = (r["avg_ms"] - d["avg_ms"]) * 1000.0 / changes
    return out


def shown_in(best, mode):
    """' (shown in 640x480: integer)' when a size was scaled or zoomed into a
    larger BIOS mode (H line display= fit=, from 2026-09); else ''."""
    seen = sorted({(r.get("display"), r.get("fit")) for k, r in best.items() if k[1] == mode
                   and r.get("fit") not in (None, "", "?", "native")})
    return "" if not seen else " (shown in " + ", ".join("%s: %s" % (d or "?", f) for d, f in seen) + ")"


def matrix(recs):
    best = latest_by(recs)
    targets = sorted({k[0] for k in best})
    modes = sorted({k[1] for k in best}, key=area)
    tests = []
    for k in best:
        if k[2] not in tests:
            tests.append(k[2])
    group_of = {r.get("test"): r.get("group") for r in best.values()}
    tests.sort(key=lambda t: (registry.order_index(t), t))       # run order; games after, by id
    return best, targets, modes, tests, group_of


# ---- table ----------------------------------------------------------------
def fmt(v):
    if v is None:
        return "-"
    return "%.0f" % v if v >= 100 else "%.1f" % v if v >= 10 else "%.2f" % v


def area(m):
    w, _, h = (m or "0x0").partition("x")
    return (int(w) * int(h) if w.isdigit() and h.isdigit() else 0, m or "")


def cmd_table(a):
    every = load(a.files or default_files())
    recs, srecs = select(every, a), select(every, a, "score")
    if not recs and not srecs:
        print("report: no records (use --include-loopa for Loop A runs)")
        return 1
    best, targets, modes, tests, _ = matrix(recs)
    sbest = latest_scores(srecs)
    targets = sorted(set(targets) | {k[0] for k in sbest})
    smodes = sorted({k[1] for k in sbest}, key=area)
    if smodes:
        print("== %s: %s" % (registry.load()["score"]["title"], SCORE_WHAT))
        for i, t in enumerate(targets):
            print("  [%d] %s" % (i + 1, t))
        for mode in smodes:
            cells = []
            for i, t in enumerate(targets):
                v, why = score_cell(sbest.get((t, mode)))
                if v is not None:
                    cells.append("[%d] %s%s" % (i + 1, v, " (%s)" % why if why else ""))
            print("  %-10s %s" % (mode, "   ".join(cells)))
    for mode in modes:
        print("\n== %s%s" % (mode, shown_in(best, mode)))
        for i, t in enumerate(targets):
            print("  [%d] %s" % (i + 1, t))
        print("  %-8s %-10s " % ("test", "metric") + " ".join("%10s" % ("[%d]" % (i + 1)) for i in range(len(targets))))
        for test in tests:
            key, label = primary(test)
            row = [best.get((t, mode, test), {}).get(key) for t in targets]
            if all(v is None for v in row):
                continue
            print("  %-8s %-10s " % (test, label) + " ".join("%10s" % fmt(v) for v in row))
        for ti, t in enumerate(targets):
            d = derived(best, t, mode)
            if d:
                print("  state-change cost [%d]: " % (ti + 1) + ", ".join("%s %.2f us" % (k, v) for k, v in sorted(d.items())))
    return 0


# ---- cards, bound, specs (profiling sessions: tools/session.py) -------------
def metric(test):
    """(record key, unit) a test is shown by: the registry's figure, fps for the games, CPURATE's rating."""
    return ("rating", "rating") if test == "CPURATE" else primary(test)


def mode_label(r):
    """The mode, and the colour depth where a session ran it at 32 bits."""
    return (r.get("mode") or "-") + (" 32-bit" if r.get("bpp") == 32 else "")


def newest(recs, key):
    """The newest record per key(r)."""
    best = {}
    for r in recs:
        k = key(r)
        if k not in best or r.get("when", "") >= best[k].get("when", ""):
            best[k] = r
    return best


def row_order(row):
    """CPURATE first, then the registry's run order, then the games by id; each test's modes by size."""
    test, mode = row
    return (test != "CPURATE", registry.order_index(test), test, area(mode.split()[0]), mode)


def cards_text(recs, pc=None):
    """The cards table as lines: a row per test and mode, a column per card (card @ pc when the records come
    from several PCs; Glide runs apart), the newest figure in each cell."""
    recs = [r for r in recs if r.get("test") and (pc is None or r.get("pc") == pc)]
    multi = len({r.get("pc") for r in recs}) > 1

    def col(r):
        return card_label(r) + (" Glide" if r.get("api") == "glide" else "") + (" @ %s" % r.get("pc") if multi else "")
    best = newest(recs, lambda r: ((r["test"], mode_label(r)), col(r)))
    cols = sorted({k[1] for k in best})
    rows = sorted({k[0] for k in best}, key=row_order)
    out = ["  [%d] %s" % (i + 1, c) for i, c in enumerate(cols)]
    out.append("  %-8s %-16s %-8s " % ("test", "mode", "metric") + " ".join("%10s" % ("[%d]" % (i + 1))
                                                                       for i in range(len(cols))))
    for test, mode in rows:
        key, unit = metric(test)
        vals = [best.get(((test, mode), c), {}).get(key) for c in cols]
        if all(v is None for v in vals):
            continue
        out.append("  %-8s %-16s %-8s " % (test, mode, unit) + " ".join("%10s" % fmt(v) for v in vals))
    return out


def classify(ratio, drain, lo_px, hi_px):
    """CPU, GPU or MIXED (docs/methodology.md). CPU: the frame rate holds as the pixels grow (fps(highest)/
    fps(lowest) >= 0.85) and the CPU seldom waits for the card (drain < 10%). GPU: the frame rate falls with the
    pixels (ratio <= 1 - 0.7 (1 - lowest pixels / highest pixels), 70% of a fall in proportion) or the CPU waits for
    the card more than 30% of the time. Without DGL-STAT lines (drain None) the ratio alone decides; with one
    resolution only the drain can say GPU, else "?"."""
    if ratio is not None and ratio >= 0.85 and (drain is None or drain < 0.10):
        return "CPU"
    if (ratio is not None and hi_px > lo_px and ratio <= 1 - 0.7 * (1 - lo_px / hi_px)) or \
            (drain is not None and drain > 0.30):
        return "GPU"
    return "?" if ratio is None else "MIXED"


def bound_rows(recs, pc=None):
    """Per (pc, card, game, bpp): [(mode, fps, drain_ms)] by size, the ratio, the drain share at the highest
    resolution and the class (classify)."""
    games = [r for r in recs if r.get("group") == "game" and r.get("fps") and (pc is None or r.get("pc") == pc)]
    best = newest(games, lambda r: (r.get("pc"), r.get("card"), r["test"], r.get("bpp", 16), r.get("mode")))
    groups = {}
    for (p, c, t, b, m), r in best.items():
        groups.setdefault((p, c, t, b), []).append((m, r["fps"], r.get("drain_ms")))
    out = []
    for k in sorted(groups, key=lambda k: (str(k[0]), str(k[1]), registry.order_index(k[2]), k[2], k[3])):
        pts = sorted(groups[k], key=lambda x: area(x[0]))
        lo, hi = pts[0], pts[-1]
        ratio = hi[1] / lo[1] if len(pts) > 1 and lo[1] else None
        drain = hi[2] / 1000.0 if hi[2] is not None else None
        out.append({"pc": k[0], "card": k[1], "test": k[2], "bpp": k[3], "points": pts, "ratio": ratio,
                    "drain": drain, "class": classify(ratio, drain, area(lo[0])[0], area(hi[0])[0])})
    return out


def bound_text(rows):
    out = ["  %-12s %-28s %-6s %-4s %-6s %-7s %-6s %s" % ("pc", "card", "game", "bpp", "class", "ratio", "drain",
                                                         "fps by mode (ratio: highest/lowest; drain: at the highest)")]
    for b in rows:
        out.append("  %-12s %-28s %-6s %-4s %-6s %-7s %-6s %s" % (
            b["pc"], str(b["card"] or "?").replace("_", " ")[:28], b["test"], b["bpp"], b["class"],
            "-" if b["ratio"] is None else "%.2f" % b["ratio"], "-" if b["drain"] is None else "%.0f%%" % (100 * b["drain"]),
            "  ".join("%s %s" % (m, fmt(f)) for m, f, _ in b["points"])))
    return out


SPECS = os.path.join(ROOT, "tools", "specs.json")


def load_specs(path=SPECS):
    return {k: v for k, v in json.load(open(path))["cards"].items()}


def spec_of(card, specs):
    """The specs.json entry for a card as a record names it ("GeForce_7600_GT_rev161_256MB": the name
    without the revision and memory size against each entry's `match`, its revision against rev_min and
    rev_max: the G400 and G450 share a device id), or a session matrix's card given as an entry's own name."""
    name = str(card or "").replace("_", " ").strip()
    m = re.match(r"^(.*?)(?: rev(\d+))?(?: \d+MB)?$", name)
    base, rev = m.group(1), int(m.group(2)) if m.group(2) else None
    for key, s in specs.items():
        if key.lower() == name.lower():
            return key
    for key, s in specs.items():
        if s.get("match") and re.fullmatch(s["match"], base, re.I) and \
                (rev is None or s.get("rev_min", 0) <= rev <= s.get("rev_max", 1 << 16)):
            return key
    return None


def specs_rows(recs, specs):
    """Per measured card: its best S1TEXP (textured fill, OpenGL) in Mpix/s against the entry's peak; flagged
    when its ratio is more than 25% below the median of every card's (a card the driver leaves slow, a wrong
    clock, or a wrong entry)."""
    fill = [r for r in recs if r.get("test") == "S1TEXP" and r.get("mpix_s") and r.get("api") != "glide"]
    best = {}
    for r in fill:
        if r["mpix_s"] > best.get(r.get("card"), {}).get("mpix_s", 0):
            best[r.get("card")] = r
    rows = []
    for card, r in sorted(best.items(), key=lambda x: str(x[0])):
        key = r.get("spec") if r.get("spec") in specs else spec_of(card, specs)   # (a session's matrix may name it)
        peak = specs[key].get("peak_mpix") if key else None
        rows.append({"card": card, "spec": key, "peak": peak, "mpix": r["mpix_s"], "mode": r.get("mode"),
                     "ratio": r["mpix_s"] / peak if peak else None, "flag": ""})
    ratios = sorted(x["ratio"] for x in rows if x["ratio"] is not None)
    med = (ratios[len(ratios) // 2] if len(ratios) % 2 else (ratios[len(ratios) // 2 - 1] + ratios[len(ratios) // 2]) / 2
           ) if ratios else None
    for x in rows:
        if x["spec"] is None:
            x["flag"] = "no entry in tools/specs.json"
        elif x["ratio"] is not None and med and x["ratio"] < 0.75 * med:
            x["flag"] = "LOW: %.0f%% below the median ratio %.2f" % (100 * (1 - x["ratio"] / med), med)
        if x["spec"] and specs[x["spec"]].get("uncertain"):
            x["flag"] = (x["flag"] + "; " if x["flag"] else "") + "spec uncertain"
    return rows, med


def specs_text(rows, med):
    out = ["  %-34s %-22s %8s %8s %6s  %s" % ("card", "spec", "peak", "S1TEXP", "ratio", "")]
    for x in rows:
        out.append("  %-34s %-22s %8s %8s %6s  %s" % (str(x["card"]).replace("_", " ")[:34], x["spec"] or "-",
                                                     fmt(x["peak"]), fmt(x["mpix"]),
                                                     "-" if x["ratio"] is None else "%.2f" % x["ratio"], x["flag"]))
    out.append("  median ratio: %s (Mpix/s measured / peak)" % ("-" if med is None else "%.2f" % med))
    return out


def clocks_rows(recs, specs, pc=None):
    """Per card (and PC), its clock readers' newest figures (a session's probe records: the engine's, the memory's
    and the pixel clock in MHz, RetroGPU's DPROBE-CLK, RPROBE-CLK, VPROBE-CLK, SPROBE-CLK, NPROBE-CLK, SISPROBE-CLK,
    PM2PROBE-MCLK) against its specs.json entry (the record's spec, else spec_of): the engine below 97% of core_mhz
    flagged; the memory below 97% of mem_mhz_eff (twice the clock where the entry's mem_ddr says DDR; where the entry
    doesn't say, flagged only when the clock is below both readings, and marked "SDR or DDR?")."""
    probes = [r for r in recs if r.get("group") == "probe" and (pc is None or r.get("pc") == pc)
              and any(isinstance(r.get(k), (int, float)) for k in ("core_mhz", "mem_mhz", "pixel_mhz"))]
    best = newest(probes, lambda r: (r.get("pc"), r.get("card")))
    rows = []
    for (where, card), r in sorted(best.items(), key=lambda x: (str(x[0][0]), str(x[0][1]))):
        key = r.get("spec") if r.get("spec") in specs else spec_of(card, specs)
        s, flags = specs.get(key, {}), []
        core, mem = r.get("core_mhz"), r.get("mem_mhz")
        if not key:
            flags.append("no entry in tools/specs.json")
        if isinstance(core, (int, float)) and s.get("core_mhz") and core < 0.97 * s["core_mhz"]:
            flags.append("ENGINE %.0f%% of spec" % (100 * core / s["core_mhz"]))
        eff = s.get("mem_mhz_eff")
        if isinstance(mem, (int, float)) and eff:
            ddr = s.get("mem_ddr")
            got = mem * (2 if ddr else 1)
            if ddr is None and mem < 0.97 * eff and 2 * mem < 0.97 * eff:
                flags.append("MEMORY %.0f%% of spec (SDR or DDR?)" % (100 * mem / eff))
            elif ddr is not None and got < 0.97 * eff:
                flags.append("MEMORY %.0f%% of spec" % (100 * got / eff))
        rows.append({"pc": where, "card": card, "spec": key, "core": core, "mem": mem, "pixel": r.get("pixel_mhz"),
                     "spec_core": s.get("core_mhz"), "spec_mem_eff": eff, "probe": r.get("prog"),
                     "flag": "; ".join(flags) + ("; spec uncertain" if s.get("uncertain") and flags else "")})
    return rows


def clocks_text(rows):
    out = ["  %-10s %-26s %-8s %8s %8s %8s %8s %8s  %s" % ("pc", "card", "probe", "engine", "spec", "memory", "spec eff",
                                                            "pixel", "")]
    for x in rows:
        out.append("  %-10s %-26s %-8s %8s %8s %8s %8s %8s  %s" % (
            x["pc"], str(x["card"]).replace("_", " ")[:26], x["probe"] or "-", fmt(x["core"]), fmt(x["spec_core"]),
            fmt(x["mem"]), fmt(x["spec_mem_eff"]), fmt(x["pixel"]), x["flag"]))
    return out


def picked(a):
    """Test records with status ok from the files given (or results/*.jsonl), Loop A's only when asked."""
    recs = select(load(a.files or default_files()), argparse.Namespace(include_loopa=a.include_loopa, mode=None))
    if not recs:
        print("report: no records (use --include-loopa for Loop A and emulated bench PCs)")
    return recs


def cmd_cards(a):
    recs = picked(a)
    for line in cards_text(recs, a.pc) if recs else []:
        print(line)
    return 0 if recs else 1


def cmd_bound(a):
    recs = picked(a)
    for line in bound_text(bound_rows(recs, a.pc)) if recs else []:
        print(line)
    return 0 if recs else 1


def cmd_clocks(a):
    recs = picked(a)
    for line in clocks_text(clocks_rows(recs, load_specs(), a.pc)) if recs else []:
        print(line)
    return 0 if recs else 1


def cmd_specs(a):
    recs = picked(a)
    for line in specs_text(*specs_rows(recs, load_specs())) if recs else []:
        print(line)
    return 0 if recs else 1


# ---- html -----------------------------------------------------------------
CSS = """
:root { --bg:#fbfaf7; --fg:#1d1d1b; --muted:#6b6a64; --line:#dddad2; --card:#ffffff;
        --c1:#2f6db3; --c2:#c4572a; --c3:#3d8b4f; --c4:#8a5bb0; --c5:#b38f2f; --c6:#2a9aa0; }
@media (prefers-color-scheme: dark) { :root:not([data-theme="light"]) {
        --bg:#171716; --fg:#ecebe6; --muted:#a09e96; --line:#34332f; --card:#1f1f1d;
        --c1:#6ea3e0; --c2:#e7865c; --c3:#72bd83; --c4:#b692d8; --c5:#dcbc62; --c6:#5fc8cd; } }
:root[data-theme="dark"] { --bg:#171716; --fg:#ecebe6; --muted:#a09e96; --line:#34332f; --card:#1f1f1d;
        --c1:#6ea3e0; --c2:#e7865c; --c3:#72bd83; --c4:#b692d8; --c5:#dcbc62; --c6:#5fc8cd; }
* { box-sizing: border-box; }
body { margin:0; background:var(--bg); color:var(--fg); font:15px/1.5 system-ui, sans-serif; }
main { max-width: 1100px; margin: 0 auto; padding: 24px 16px 64px; }
h1 { font-size: 26px; margin: 0 0 4px; } h2 { font-size: 19px; margin: 36px 0 8px; }
h3 { font-size: 15px; margin: 20px 0 6px; color: var(--muted); font-weight: 600; }
p.lede { color: var(--muted); margin: 0 0 20px; }
.targets { list-style: none; padding: 0; margin: 0 0 8px; display: grid; gap: 4px; }
.targets li { display: flex; gap: 8px; align-items: center; font-size: 14px; }
.sw { width: 12px; height: 12px; border-radius: 3px; flex: none; }
.scroll { overflow-x: auto; }
table { border-collapse: collapse; width: 100%; background: var(--card); font-size: 13.5px; }
th, td { padding: 5px 8px; border-bottom: 1px solid var(--line); text-align: right; white-space: nowrap; }
th:first-child, td:first-child, th:nth-child(2), td:nth-child(2) { text-align: left; }
thead th { color: var(--muted); font-weight: 600; }
td.what { color: var(--muted); white-space: normal; min-width: 180px; }
svg text { fill: var(--fg); font-size: 11px; } svg .muted { fill: var(--muted); }
.note { color: var(--muted); font-size: 13px; }
.score { font-size: 20px; font-weight: 700; }
"""
COLOURS = ["var(--c1)", "var(--c2)", "var(--c3)", "var(--c4)", "var(--c5)", "var(--c6)"]


def bars(test, label, values, width=520):
    """Horizontal bars, one per target."""
    vals = [(i, v) for i, v in enumerate(values) if v is not None]
    if not vals:
        return ""
    top = max(v for _, v in vals) or 1
    rowh, left, top_pad = 18, 8, 18
    h = rowh * len(values) + 8 + top_pad
    out = ['<svg viewBox="0 0 %d %d" width="100%%" style="max-width:%dpx" role="img" aria-label="%s">' %
           (width, h, width, html.escape("%s %s" % (test, label)))]
    for i, v in enumerate(values):
        y = top_pad + 4 + i * rowh
        if v is None:
            out.append('<text x="%d" y="%d" class="muted">n/a</text>' % (left, y + 12))
            continue
        w = max(1, (width - left - 70) * v / top)
        out.append('<rect x="%d" y="%d" width="%.1f" height="%d" rx="2" fill="%s"/>' %
                   (left, y, w, rowh - 5, COLOURS[i % len(COLOURS)]))
        out.append('<text x="%.1f" y="%d">%s</text>' % (left + w + 4, y + 11, fmt(v)))
    out.append('<text x="0" y="%d" class="muted">%s</text>' % (12, html.escape(test)))
    out.append("</svg>")
    return "".join(out)


def history(recs, test, key, targets, width=520, height=120):
    """Primary figure over time per target (only drawn with two or more runs)."""
    series = {}
    for r in recs:
        if r.get("test") == test and key in r:
            series.setdefault(target(r), []).append((r.get("when", ""), r[key]))
    series = {t: sorted(v) for t, v in series.items() if len(v) > 1}
    if not series:
        return ""
    whens = sorted({w for v in series.values() for w, _ in v})
    top = max(val for v in series.values() for _, val in v) or 1
    out = ['<svg viewBox="0 0 %d %d" width="100%%" style="max-width:%dpx" role="img">' % (width, height, width)]
    for t, pts in series.items():
        i = targets.index(t) if t in targets else 0
        xy = ["%.1f,%.1f" % (10 + (width - 20) * whens.index(w) / max(1, len(whens) - 1),
                             height - 10 - (height - 24) * val / top) for w, val in pts]
        out.append('<polyline fill="none" stroke="%s" stroke-width="2" points="%s"/>' % (COLOURS[i % len(COLOURS)],
                                                                                          " ".join(xy)))
    out.append('<text x="10" y="12" class="muted">%s over time</text></svg>' % html.escape(test))
    return "".join(out)


def cmd_html(a):
    every = load(a.files or default_files())
    recs, srecs = select(every, a), select(every, a, "score")
    if not recs and not srecs:
        print("report: no records (use --include-loopa for Loop A runs)")
        return 1
    best, targets, modes, tests, group_of = matrix(recs)
    sbest = latest_scores(srecs)
    targets = sorted(set(targets) | {k[0] for k in sbest})
    body = ["<h1>DOSBench results</h1>",
            '<p class="lede">Glide 2.x and OpenGL 1.1 under DOS: the same tests through each API. '
            "Latest run per target; %d records, generated %s.%s</p>" %
            (len(recs), time.strftime("%Y-%m-%d %H:%M"),
             " Includes Loop A (86Box) runs: those describe the emulator, not hardware." if a.include_loopa else "")]
    body.append('<ul class="targets">' + "".join(
        '<li><span class="sw" style="background:%s"></span>%s</li>' % (COLOURS[i % len(COLOURS)], html.escape(t))
        for i, t in enumerate(targets)) + "</ul>")
    smodes = sorted({k[1] for k in sbest}, key=area)
    if smodes:
        body.append("<h2>%s</h2>" % html.escape(registry.load()["score"]["title"]))
        body.append('<p class="note">%s</p>' % html.escape(SCORE_WHAT))
        rows = []
        for mode in smodes:
            cells = []
            for tg in targets:
                v, why = score_cell(sbest.get((tg, mode)))
                cells.append("<td>%s</td>" % ("-" if v is None else '<span class="score">%s</span>%s' % (
                    html.escape(v), "<br><span class=note>%s</span>" % html.escape(why) if why else "")))
            rows.append("<tr><td>%s</td><td>score</td>%s</tr>" % (html.escape(mode), "".join(cells)))
        head = "".join("<th>[%d]</th>" % (i + 1) for i in range(len(targets)))
        body.append('<div class="scroll"><table><thead><tr><th>mode</th><th>metric</th>%s</tr></thead>'
                    "<tbody>%s</tbody></table></div>" % (head, "".join(rows)))
        for mode in smodes:
            vals = [sbest.get((tg, mode), {}).get("score") for tg in targets]
            vals = [v if v is not None and sbest[(tg, mode)].get("status") in ("ok", "quick") else None
                    for tg, v in zip(targets, vals)]
            body.append(bars("score, %s" % mode, "score", vals))
    for mode in modes:
        body.append("<h2>%s</h2>" % html.escape(mode + shown_in(best, mode)))
        for g, gname in GROUPS:
            gtests = [t for t in tests if group_of.get(t) == g and any((tg, mode, t) in best for tg in targets)]
            if not gtests:
                continue
            body.append("<h3>%s</h3>" % gname)
            rows = []
            for t in gtests:
                key, label = primary(t)
                cells = []
                for tg in targets:
                    r = best.get((tg, mode, t))
                    cells.append("<td>%s</td>" % ("%s<br><span class=note>%s fps, p99 %s ms</span>" %
                                                  (fmt(r.get(key)), fmt(r.get("fps")), fmt(r.get("p99_ms")))
                                                  if r else "-"))
                rows.append("<tr><td>%s</td><td>%s</td>%s</tr>" % (html.escape(t), html.escape(label), "".join(cells)))
            head = "".join("<th>[%d]</th>" % (i + 1) for i in range(len(targets)))
            body.append('<div class="scroll"><table><thead><tr><th>test</th><th>metric</th>%s</tr></thead>'
                        "<tbody>%s</tbody></table></div>" % (head, "".join(rows)))
            for t in gtests:
                key, label = primary(t)
                body.append(bars("%s (%s)" % (t, label), label,
                                 [best.get((tg, mode, t), {}).get(key) for tg in targets]))
                body.append(history([r for r in recs if r.get("mode") == mode], t, key, targets))
        costs = [(tg, derived(best, tg, mode)) for tg in targets]
        if any(c for _, c in costs):
            body.append("<h3>State-change cost (microseconds per change)</h3>")
            body.append('<p class="note">Frame time with a change every k triangles, less the frame time with '
                        "a draw call every k triangles and no change, divided by the number of changes.</p>")
            keys = sorted({k for _, c in costs for k in c})
            rows = "".join("<tr><td>%s</td><td>us</td>%s</tr>" % (k, "".join(
                "<td>%s</td>" % (fmt(c.get(k)) if k in c else "-") for _, c in costs)) for k in keys)
            head = "".join("<th>[%d]</th>" % (i + 1) for i in range(len(targets)))
            body.append('<div class="scroll"><table><thead><tr><th>test</th><th>unit</th>%s</tr></thead>'
                        "<tbody>%s</tbody></table></div>" % (head, rows))
    page = ('<!doctype html><html lang="en"><head><meta charset="utf-8">'
            '<meta name="viewport" content="width=device-width, initial-scale=1">'
            "<title>DOSBench Results</title><style>%s</style></head><body><main>%s</main></body></html>" %
            (CSS, "\n".join(body)))
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    open(a.out, "w").write(page)
    print("report: %s (%d targets, %d tests)" % (os.path.relpath(a.out, ROOT), len(targets), len(tests)))
    return 0


def cmd_selftest(a):
    """tests/fixtures/results.txt: each S line's expect=N is how many problems rescore() must find."""
    path = os.path.join(ROOT, "tests", "fixtures", "results.txt")
    weights, expect = {}, {}
    for line in open(path):
        if line.startswith("# weights:"):
            weights = {k: float(v) for k, v in (x.split("=") for x in line.split(":", 1)[1].split())}
        rec = parse_line(line.strip())
        if rec and rec["kind"] == "S":
            expect[rec["run"]] = int(rec.get("expect", 0))
    found = {}
    def warn(msg):
        run = msg.split(" run ", 1)[1].split()[0]
        found[run] = found.get(run, 0) + 1
    recs = read_results(path, warn, weights)
    bad = 0
    for run, n in sorted(expect.items()):
        if found.get(run, 0) != n:
            print("report selftest: run %s: %d problems, want %d" % (run, found.get(run, 0), n))
            bad += 1
    cells = {r["run"]: score_cell(r) for r in recs if r.get("rec") == "score"}
    if cells.get("00000001") != ("6000", "2/2 scenes") or cells.get("00000003") != ("incomplete", "XB skip"):
        print("report selftest: score cells %s" % cells)
        bad += 1
    # GLOS Bench's sum, the registry's own weights (tests/fixtures/results_glbench.txt)
    gpath = os.path.join(ROOT, "tests", "fixtures", "results_glbench.txt")
    gexpect = {}
    for line in open(gpath):
        rec = parse_line(line.strip())
        if rec and rec["kind"] == "S":
            gexpect[rec["run"]] = int(rec.get("expect", 0))
    found.clear()
    grecs = read_results(gpath, warn)
    for run, n in sorted(gexpect.items()):
        if found.get(run, 0) != n:
            print("report selftest: glbench run %s: %d problems, want %d" % (run, found.get(run, 0), n))
            bad += 1
    gcells = {r["run"]: score_cell(r) for r in grecs if r.get("rec") == "score"}
    if gcells.get("0000a001") != ("2408", "2/4 scenes, GHARB GFORS above the tier"):
        print("report selftest: glbench score cells %s" % gcells)
        bad += 1
    expect.update(gexpect)
    print("report selftest: %d score lines, %d failures" % (len(expect), bad))
    views = selftest_views()
    return 1 if bad or views else 0


def selftest_views():
    """The cards, bound and specs views on synthetic records, and tools/specs.json's own arithmetic; failures."""
    bad = []

    def rec(card, test, mode, fps, drain=None, pc="pc1", **kw):
        r = {"pc": pc, "card": card, "test": test, "mode": mode, "fps": fps, "group": "game", "status": "ok",
             "api": "opengl", "bpp": 16, "when": "2026-12-09 12:00"}
        if drain is not None:
            r["drain_ms"] = drain
        r.update(kw)
        return r
    # bound: a CPU-bound game (the frame rate holds, the CPU seldom waits), a GPU-bound one (it falls with the
    # pixels), a mixed one; 640x480 -> 1024x768 is 0.39 of the pixels: GPU at a ratio <= 0.573
    recs = [rec("CardA", "Q1D1", "640x480", 100.0, 40), rec("CardA", "Q1D1", "1024x768", 95.0, 50),
            rec("CardA", "Q2D1", "640x480", 100.0, 300), rec("CardA", "Q2D1", "1024x768", 45.0, 450),
            rec("CardA", "FW1", "640x480", 100.0, 150), rec("CardA", "FW1", "1024x768", 75.0, 200),
            rec("CardA", "FW1H", "640x480", 80.0, 500)]          # one mode, drain 50%: GPU on the drain alone
    got = {b["test"]: b["class"] for b in bound_rows(recs)}
    want = {"Q1D1": "CPU", "Q2D1": "GPU", "FW1": "MIXED", "FW1H": "GPU"}
    if got != want:
        bad.append("bound classes %s, want %s" % (got, want))
    if classify(0.9, None, 1, 2) != "CPU" or classify(None, 0.2, 1, 1) != "?" or classify(0.95, 0.35, 1, 2) != "GPU":
        bad.append("classify without a drain or a second mode")
    # cards: two cards, a game at two modes, CPURATE's rating, BENCHGL's fill in Mpix/s
    recs = [rec("MGA-G400/G450_rev5_16MB", "Q1D1", "640x480", 55.3), rec("GeForce_7600_GT_rev161_256MB", "Q1D1",
            "640x480", 210.0), rec("GeForce_7600_GT_rev161_256MB", "Q1D1", "1024x768", 180.4, bpp=32),
            rec("MGA-G400/G450_rev5_16MB", "CPURATE", "-", None, group="cpu", api="cpu", rating=49.0),
            rec("MGA-G400/G450_rev5_16MB", "S1TEXP", "640x480", 300.0, group="synth", mpix_s=245.1)]
    lines = cards_text(recs)
    want = ["  [1] GeForce 7600 GT rev161 256MB", "  [2] MGA-G400/G450 rev5 16MB",
            "  CPURATE  -                rating            -       49.0",
            "  S1TEXP   640x480          Mpix/s            -        245",
            "  Q1D1     640x480          fps             210       55.3",
            "  Q1D1     1024x768 32-bit  fps             180          -"]
    if [l for l in lines if not l.startswith("  test")] != want:
        bad.append("cards table:\n" + "\n".join(lines))
    # specs: every entry's arithmetic, the card names the HAL gives, and the flag on a slow card
    specs = load_specs()
    need = ("vendor", "core_mhz", "pixel_pipes", "tmus", "bus_bits", "mem_mhz_eff", "peak_mpix", "gbs", "source")
    for k, s in specs.items():
        miss = [f for f in need if f not in s]
        units = s.get("rops", s.get("pixel_pipes", 0))
        if miss:
            bad.append("specs %s: no %s" % (k, ",".join(miss)))
        elif abs(units * s["core_mhz"] - s["peak_mpix"]) > 1 or abs(s["bus_bits"] / 8 * s["mem_mhz_eff"] / 1000 - s["gbs"]) > 0.06:
            bad.append("specs %s: peak_mpix or gbs does not follow from the clocks and units" % k)
    names = {"MGA-G400/G450_rev5_16MB": "Matrox G400", "MGA-G450_rev130_16MB": "Matrox G450",
             "MGA-G400/G450_rev133_32MB": "Matrox G450", "MGA-G200_(AGP)_rev0_8MB": "Matrox G200",
             "GeForce_7600_GT_rev161_256MB": "GeForce 7600 GT", "GeForce_FX_5200_rev161_128MB": "GeForce FX 5200",
             "Radeon_X1650_Pro_(RV530)_rev0_127MB": "Radeon X1650 Pro", "ATI_Rage_128_rev0_16MB": "Rage 128 Pro",
             "Riva_TNT2_rev21_32MB": "Riva TNT2 Pro", "Riva_TNT2_M64_rev21_32MB": "Riva TNT2 M64", "S3_Savage4": "Savage4",
             "Permedia_2": "Permedia 2", "SiS_6326": "SiS 6326", "S3_Trio3D": "Trio3D", "S3_ViRGE/DX": "ViRGE/DX",
             "Radeon_X300_/_X550_/_X1050_(RV370)_rev0_128MB": "Radeon X550", "GeForce 7900 GTX": "GeForce 7900 GTX"}
    for card, key in names.items():
        if spec_of(card, specs) != key:
            bad.append("spec_of(%s) = %s, want %s" % (card, spec_of(card, specs), key))
    fills = [rec(c, "S1TEXP", "640x480", 100.0, group="synth", mpix_s=m) for c, m in
             (("MGA-G400/G450_rev5_16MB", 160.0), ("GeForce_7600_GT_rev161_256MB", 2900.0),
              ("Radeon_9200_(RV280)_rev1_128MB", 640.0), ("GeForce_FX_5200_rev161_128MB", 300.0))]
    rows, med = specs_rows(fills, specs)
    flagged = sorted(str(x["card"]) for x in rows if x["flag"].startswith("LOW"))
    if flagged != ["GeForce_FX_5200_rev161_128MB"]:
        bad.append("specs flags %s (median %s):\n%s" % (flagged, med, "\n".join(specs_text(rows, med))))
    probes = [rec("Permedia_2", "PROBE-PM2PROBE", "-", None, group="probe", prog="PM2PROBE", mem_mhz=50.11),
              rec("Radeon_7000", "PROBE-DPROBE", "-", None, group="probe", prog="DPROBE", spec="Radeon 7000 VE",
                  core_mhz=166.5, mem_mhz=166.5, pixel_mhz=28.29),
              rec("S3_Savage4", "PROBE-SPROBE", "-", None, group="probe", prog="SPROBE", mem_mhz=124.77),
              rec("Unknown_Card", "PROBE-VPROBE", "-", None, group="probe", prog="VPROBE", mem_mhz=50.0)]
    crows = {x["card"]: x for x in clocks_rows(probes, specs)}
    want = {"Permedia_2": "MEMORY 60% of spec; spec uncertain",
            "Radeon_7000": "ENGINE 91% of spec; MEMORY 45% of spec (SDR or DDR?); spec uncertain",
            "S3_Savage4": "", "Unknown_Card": "no entry in tools/specs.json"}
    for card, flag in want.items():
        if crows.get(card, {}).get("flag") != flag:
            bad.append("clocks %s: %r, want %r\n%s" % (card, crows.get(card, {}).get("flag"), flag,
                                                        "\n".join(clocks_text(list(crows.values())))))
    for b in bad:
        print("report selftest: %s" % b)
    print("report selftest: cards, bound, specs and clocks views, %d failures" % len(bad))
    return len(bad)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    p = sub.add_parser("ingest")
    p.add_argument("dirs", nargs="+")
    p.add_argument("--source", default="bench", choices=["bench", "loopa"])
    p.add_argument("--pc")
    for name in ("table", "html"):
        p = sub.add_parser(name)
        p.add_argument("files", nargs="*")
        p.add_argument("--mode")
        p.add_argument("--include-loopa", action="store_true")
        if name == "html":
            p.add_argument("--out", default=os.path.join(ROOT, "out", "report.html"))
    for name in ("cards", "bound", "specs", "clocks"):
        p = sub.add_parser(name)
        p.add_argument("files", nargs="*")
        p.add_argument("--include-loopa", action="store_true")
        if name != "specs":
            p.add_argument("--pc", help="only this PC's records")
    sub.add_parser("selftest")
    a = ap.parse_args()
    return {"ingest": cmd_ingest, "table": cmd_table, "html": cmd_html, "selftest": cmd_selftest, "cards": cmd_cards,
            "bound": cmd_bound, "specs": cmd_specs, "clocks": cmd_clocks}[a.what](a)


if __name__ == "__main__":
    sys.exit(main())
