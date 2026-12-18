#!/usr/bin/env python3
"""The fleet session's cards (docs/fleet.md): every PCI/AGP card visits the Tualatin in turn, in the plan's order,
and each visit runs one session matrix, fleet/cards/<key>.json, made here from the table below so that every card's
visit has the same steps:

  1  identity     glos ver, glos pci, ROMDUMP (the ROM kept by its hash), VBELIST (GLOS's: the VBE modes' depths)
  2  clocks       the family's probe with its clock reader (DPROBE-CLK, RPROBE-CLK, VPROBE-CLK, SPROBE-CLK, NPROBE-CLK,
                  SISPROBE-CLK, PM2PROBE-MCLK; CLKINFO on the Matrox cards)
  3  health       the family's 2D and first-triangle probes, RGDEV
  4  WC           the family's write-combining check, as GLOS leaves the range and with glos mtrr lfb on
  5  correctness  DOS-GL's conformance at 16 bits (and 32 where the card has it), Glide's, the GTA and Screamer Rally
                  replays against the emulated Voodoo's frames
  6  batch        GLBENCH (default, and high where 32-bit), GLQuake demo1 at 320x240, 640x480 and 1024x768, Quake 2
                  demo1, FW1 and FW1H, Duke's demo 1 on Polymost, Echoes' ECHB (Low, Medium, High), PrBoom-plus on GL,
                  Half-Life's hlbench1, the replays' speed, one GLQuake pass on a PROF=1 build (when FLEET_PROF names
                  it); CPURATE and PrBoom-plus's software renderer once (the first card and the drift repeat)
  7  owed         the card's own loose ends (the plan's table), as jobs where they are jobs
  8  watched      the flip and cursor tests, a live Glide game, a DOS-GL game with vsync on (the owner at the screen)
  9  settle       the identity probe and the 2D probe again: the card as it was found

Every probe runs in GLOS's system VM (run.py --sysvm: the card's own ports, whatever its GLW mark). The session stops at
the first CRASH, NO-JOB or HANG (tools/session.py); fleet/visit.sh runs steps 1-7, the owner's 8, then 9.

  python3 fleet/cards.py           write fleet/cards/*.json
  python3 fleet/cards.py --check   the files as this table makes them (make tests-host)
  python3 fleet/cards.py --list    the visiting order
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "cards")
PC = "tualatin"

# Each family's programs (RetroGPU's make fleet-exes builds them): the clock reader (with its arguments), the health
# probes, the write-combining check (with its arguments; None: the family has none, DOS-GL's DGL-WC says), the watched
# flip and cursor tests.
FAMILY = {
    "3dlabs": {"reader": [("PM2PROBE.EXE", None)], "health": ["PM2TWOD.EXE", "PM2TRI0.EXE"],
               "wc": ("PM2FILL.EXE", None), "watch": ["PM2FLIP.EXE", "PM2CURS.EXE"]},
    "savage": {"reader": [("SPROBE.EXE", None)], "health": ["STWOD.EXE", "STRI0.EXE"], "wc": ("SPERF.EXE", "only=vram"),
               "watch": ["SFLIP.EXE", "SCURSOR.EXE"]},
    "nv11": {"reader": [("NPROBE.EXE", None)], "health": ["NTWOD.EXE", "DCEL0.EXE"], "wc": None, "watch": []},
    "riva": {"reader": [("NPROBE.EXE", None)], "health": ["NTWOD.EXE", "NTRI0.EXE"], "wc": None, "watch": []},
    "radeon": {"reader": [("DPROBE.EXE", None)], "health": ["DTWOD.EXE", "DTRI0.EXE"], "wc": ("DWC.EXE", None),
               "watch": ["DFLIP.EXE", "DCURSOR.EXE"]},
    "rage": {"reader": [("RPROBE.EXE", None)], "health": ["RTWOD.EXE", "RTRI0.EXE"], "wc": None, "watch": ["RFLIP.EXE"]},
    "sis": {"reader": [("SISPROBE.EXE", None)], "health": ["SISTWOD.EXE", "SISTRI0.EXE"], "wc": ("SISWC.EXE", None),
            "watch": ["SISFLIP.EXE", "SISCURS.EXE"]},
    "s3": {"reader": [("VPROBE.EXE", "--list-only")], "health": ["VTWOD.EXE", "VTRI.EXE"], "wc": ("VWC.EXE", None),
           "watch": ["VFLIP.EXE"]},
    "mga": {"reader": [("CLKINFO.EXE", None)], "health": ["TWODTEST.EXE", "WARPTRI.EXE"], "wc": None, "watch": []},
    "mga-g100": {"reader": [("CLKINFO.EXE", None)], "health": ["TWODTEST.EXE"], "wc": None, "watch": []},
}

# The plan's visiting order (2026-12-14, the owner's answers): key, the records' card, its specs.json entry, the
# conformance class (RetroGPU's bench.local.toml card for the visit), the family, the bus, 32-bit colour on offer
# (DOS-GL draws the G100 and the ViRGE at 16 bits, the SiS 6326 too), a slow card (GLBENCH's limit doubled), the
# known hazards (the scripts' headers), what it owes besides the batch (the plan's table) and the owed jobs.
CARDS = [
    ("pm2", "Permedia 2", "Permedia 2", "3dlabs", "3dlabs", "PCI", True, True,
     ["A killed mode set can leave ChipConfig's VGA bit off: a BIOS call then hangs the PC (bench E, 2026-12-11). "
      "GLOS's guard settles it (pm2-settle); never INT 10h with the VGA off",
      "MClk: the chip powers up at 50.11 MHz; DOS-GL raises it to 75 MHz (83 only by DGL_PM2_MCLK): recorded, not "
      "changed in the session"],
     ["after its merge: the SR slowness (2.8 fps replay against GTA's 28: being profiled)", "the batch on main"],
     [{"test": "replay", "game": "sr", "speed": True, "ovl": "prof", "label": "prof", "optional": True,
       "env": {"MGAGLIDE": "stats=10"}},        # (MGL-PROF comes with MGL-STAT: none without stats=N)
      {"test": "replay", "game": "gta", "speed": True, "ovl": "prof", "label": "prof", "optional": True,
       "env": {"MGAGLIDE": "stats=10"}}]),
    ("savage4", "Savage4", "Savage4", "savage", "savage", "AGP", True, False,
     ["Proven in this slot; SFLIP and SCURSOR are watched (the owner)"],
     ["SFLIP and SCURSOR watched", "the 2048-byte-pitch display seen by eye"], []),
    ("quadro2", "Quadro2 MXR", "Quadro2 MXR", "nv11", "nv11", "AGP", True, False,
     ["nv11caps (anisotropy 2:1) merged first; its BIOS is a Quadro2 EX's (175/166 MHz)"],
     ["nv11caps (aniso 2:1) merged first", "retail Glide games watched", "LOD bias, cube maps, Z24S8 (conformance)"], []),
    ("radeon7000", "Radeon 7000 VE", "Radeon 7000 VE", "radeon", "radeon", "AGP", True, False,
     ["The RV100 wants 5 ms after each PLL access (DPROBE keeps it)", "the HIS board's memory is SDR: half the spec's "
      "bandwidth"],
     ["live games, DFLIP, DCURSOR (watched)", "FW (the batch)", "GLOS's savers (watched)"], []),
    ("radeon7500le", "Radeon 7500 LE", "Radeon 7500", "radeon", "radeon", "AGP", True, False,
     ["Nothing run on it since D6-D10 and the dead-card marker: a first run's surprises"],
     ["nothing run since D6-D10 and the dead-card marker", "T&L with and without WC"],
     [{"test": "fw1", "env": {"DGL_TNL": "0"}, "label": "notnl"}, {"test": "fw1", "env": {"DGL_WC": "0"}, "label": "nowc"},
      {"test": "glquake", "env": {"DGL_WC": "0"}, "label": "nowc"}]),
    ("radeon9200", "Radeon 9200", "Radeon 9200", "radeon", "radeon", "AGP", True, False,
     ["The system-memory vertex area hang (P3, 2026-12): reproduce it, then the owner decides; the R200's T&L stall "
      "after ~21,600 engine draws fixed in d020db6"],
     ["the system-memory vertex area hang (reproduce, then decide)", "Echoes' timings (ECHB in the batch)"], []),
    ("rage128pro", "Rage 128 Pro", "Rage 128 Pro", "rage", "rage", "AGP 4x", True, False,
     ["The 12 ms frame floor: the PROF pass says where it goes"],
     ["R5 live games, RFLIP watched", "the 12 ms frame floor profiled (the PROF pass)"], []),
    ("tnt2pro", "Riva TNT2 Pro", "Riva TNT2 Pro", "riva", "riva", "AGP", True, False,
     ["Screamer Rally's name screen trapped it (bench G, 2026-12): the live SR watched"],
     ["the Screamer Rally name-screen trap (live SR, watched)"], []),
    ("tnt2m64", "Riva TNT2 M64", "Riva TNT2 M64", "riva", "riva", "AGP", True, False,
     ["Its first run on the whole conformance suite"], ["first run on the 85-test suite"], []),
    ("g450agp", "Matrox G450 (AGP)", "Matrox G450", "g450", "mga", "AGP", True, False,
     ["A G450's soft reset kills its memory: no RSTTEST/RSTMEM on it", "AGP 2x on the i815 untried"],
     ["first conformance on silicon", "AGP 2x on the i815 (untried)"],
     [{"test": "fw1", "env": {"DGL_AGP": "1"}, "label": "agp1x"}, {"test": "fw1", "env": {"DGL_AGP": "2"}, "label": "agp2x"}]),
    ("g550", "Matrox G550", "Matrox G550", "g550", "mga", "AGP", True, False,
     ["G550 windows on the CPU's set-up (glwin-w1b)"],
     ["G3: GLQuake, FW, savers, live", "Glide t07/t08/t12 against a G450's"],
     [{"test": "glide-conform", "tests": ["t07", "t08", "t12"], "label": "t07-t12"}]),
    ("g400", "Matrox G400", "Matrox G400", "g400", "mga", "AGP", True, False,
     ["From ibm300pl when GLOS's P1 allows (the owner); the G400's DWGSYNC and ILOAD quirks are the HAL's"],
     ["FW1 full-screen in the system VM exits 1", "WARP AGP 2x on the i815"],
     [{"test": "fw1", "env": {"DGL_AGP": "1"}, "label": "agp1x"}, {"test": "fw1", "env": {"DGL_AGP": "2"}, "label": "agp2x"}]),
    ("sis6326", "SiS 6326", "SiS 6326", "sis", "sis", "PCI", False, True,
     ["A stuck engine: SISRESET reads and recovers it; the P3's records are the CPU-scaling comparison"],
     ["the P3-to-Tualatin comparison (CPU scaling)"], []),
    ("g450pci", "Matrox G450 (PCI)", "Matrox G450", "g450pci", "mga", "PCI", True, False,
     ["A G450's soft reset kills its memory: no RSTTEST/RSTMEM on it"], ["conformance from t14 on (the whole suite)"], []),
    ("virgedx", "ViRGE/DX", "ViRGE/DX", "s3", "s3", "PCI", False, True,
     ["From the 486 once V4 is built; the 486 keeps its own VR3. Its flips wait for the latch (V4)"],
     ["V5's owed runs: VFLIP, Glide conformance, replays, live GTA and SR", "V4's VR3 on a fast CPU"], []),
    ("g100", "Matrox G100", "Matrox G100", "g100", "mga-g100", "AGP", False, True,
     ["3.3 V AGP: the universal slot (the owner checks the notches)", "no g100 manifest class yet: the defaults judge it"],
     ["its first run on the 85-test suite", "no g100 manifest class yet"], []),
    ("g200a", "Matrox G200 #1", "Matrox G200", "g200", "mga", "AGP", True, False,
     ["3.3 V AGP: the universal slot", "the HAL keeps the WARP's rings on PCI (WARP AGP owed)"],
     ["no recent silicon run", "WARP AGP (the HAL keeps it on PCI)"],
     [{"test": "fw1", "env": {"DGL_AGP": "0"}, "label": "pci-rings"}]),
    ("g200b", "Matrox G200 #2", "Matrox G200", "g200", "mga", "AGP", True, False,
     ["3.3 V AGP: the universal slot", "the HAL keeps the WARP's rings on PCI (WARP AGP owed)"],
     ["no recent silicon run", "WARP AGP (the HAL keeps it on PCI)"],
     [{"test": "fw1", "env": {"DGL_AGP": "0"}, "label": "pci-rings"}]),
    ("tnt", "Riva TNT", "Riva TNT", "riva", "riva", "AGP", True, False,
     ["3.3 V AGP: the universal slot", "t11 and t35 with DGL_TNT2_GUARD=1 (a candidate)"],
     ["t11/t35 (DGL_TNT2_GUARD=1 a candidate)", "GLQuake 27.7 never profiled (the PROF pass)"],
     [{"test": "gl-conform", "tests": ["t11", "t35"], "env": {"DGL_TNT2_GUARD": "1"}, "label": "guard"}]),
]

# The first card, and the drift repeat at the end (the first card again), carry the PC's own measures.
ONCE = ("pm2",)


def probe(exe, step, args=None, **kw):
    j = {"test": "probe", "exe": exe, "sysvm": True, "step": step}
    if args:
        j["args"] = args
    j.update(kw)
    return j


def matrix(key, card, spec, cls, fam, bus, bits32, slow, hazards, owed, owed_jobs, n):
    f = FAMILY[fam]
    jobs = [{"test": "glos", "cmds": ["glos ver", "glos pci"], "step": 1},
            probe("ROMDUMP.EXE", 1, keep="VIDEOROM.BIN"),
            probe("VBELIST.EXE", 1, optional=True)]          # (GLOS's tests/dos/vbelist.c: $GLOS/build/dj)
    jobs += [probe(exe, 2, args) for exe, args in f["reader"]]
    jobs += [probe(exe, 3) for exe in f["health"]] + [probe("RGDEV.EXE", 3)]
    if f["wc"]:
        exe, args = f["wc"]
        jobs += [probe(exe, 4, args, label="uc"), probe(exe, 4, args, label="wc", mtrr="lfb")]
    jobs += [{"test": "gl-conform", "bpp": [16, 32] if bits32 else [16], "in_machine": True, "step": 5},
             {"test": "glide-conform", "step": 5},
             {"test": "replay", "games": ["gta", "sr"], "step": 5}]
    if key in ONCE:
        jobs += [{"test": "cpurate", "step": 6}, {"test": "prboom", "vidmode": 8, "label": "soft", "step": 6}]
    jobs += [{"test": "glbench", "preset": ["default", "high"] if bits32 else ["default"], "step": 6}
             if not slow else {"test": "glbench", "preset": ["default"] + (["high"] if bits32 else []), "step": 6,
                               "timeout": 7200},
             {"test": "glquake", "res": ["320x240", "640x480", "1024x768"], "step": 6},
             {"test": "quake2", "res": "640x480", "step": 6},
             {"test": "fw1", "res": "640x480", "step": 6},
             {"test": "fw1h", "res": "640x480", "step": 6},
             {"test": "duke", "res": "640x480", "demos": [1], "step": 6},
             {"test": "echb", "presets": ["low", "medium", "high"], "step": 6},
             {"test": "prboom", "res": "640x480", "step": 6},
             {"test": "halflife", "res": "640x480", "step": 6},
             {"test": "replay", "games": ["gta", "sr"], "speed": True, "step": 6},
             {"test": "glquake", "res": "640x480", "label": "prof", "bins": {"QDOSDGL.EXE": "$FLEET_PROF/QDOSDGL.EXE"},
              "env": {"DGL_STATS": "2"}, "optional": True, "step": 6}]    # (DGL_STATS=2: the PROF build's DGL-PROF lines)
    jobs += [dict(j, step=7) for j in owed_jobs]
    jobs += [probe(exe, 8) for exe in f["watch"]]
    jobs += [{"test": "glide-game", "game": "sr", "exit_after": 3000, "step": 8, "timeout": 900},
             {"test": "glquake", "res": "640x480", "env": {"DGL_VSYNC": "1"}, "label": "watched", "step": 8}]
    jobs += [probe(exe, 9, args, label="settle") for exe, args in f["reader"]] + [probe(f["health"][0], 9, label="settle")]
    return {"pc": PC, "card": card, "spec": spec, "class": cls, "note": "fleet 2026-12: %s (%d of %d)" % (card, n, len(CARDS)),
            "game_dirs": {"QUAKE": "C:\\TEST\\QUAKE"},
            "visit": {"order": n, "key": key, "bus": bus, "bits32": bits32, "family": fam, "hazards": hazards,
                      "owed": owed, "watch": ["the flip and cursor tests: %s" % (", ".join(f["watch"]) or "none for this "
                                                                                       "family"),
                                              "a live Glide game: Screamer Rally from the PC's games folder",
                                              "a DOS-GL game: GLQuake's demo1 at 640x480 with vsync on",
                                              "GLOS's desktop where the card has one (glos shot, or the screen)"]},
            "jobs": jobs}


def made():
    return {c[0]: matrix(*c, n=i + 1) for i, c in enumerate(CARDS)}


def text(m):
    return json.dumps(m, indent=1, sort_keys=False) + "\n"


def main(argv):
    ms = made()
    if argv[1:] == ["--list"]:
        for k, m in ms.items():
            v = m["visit"]
            print("%2d %-14s %-20s %-8s class %-8s %s" % (v["order"], k, m["card"], v["bus"], m["class"],
                                                         "32-bit" if v["bits32"] else "16-bit"))
        return 0
    if argv[1:] == ["--check"]:
        bad = []
        for k, m in ms.items():
            path = os.path.join(OUT, k + ".json")
            if not os.path.exists(path) or open(path).read() != text(m):
                bad.append(k)
        extra = sorted(set(f[:-5] for f in os.listdir(OUT) if f.endswith(".json")) - set(ms)) if os.path.isdir(OUT) else []
        for k in bad:
            print("fleet/cards.py --check: fleet/cards/%s.json is not as the table makes it (python3 fleet/cards.py)" % k)
        for k in extra:
            print("fleet/cards.py --check: fleet/cards/%s.json has no card in the table" % k)
        print("fleet/cards.py --check: %d cards, %d differ" % (len(ms), len(bad) + len(extra)))
        return 1 if bad or extra else 0
    if argv[1:]:
        sys.exit(__doc__)
    os.makedirs(OUT, exist_ok=True)
    for k, m in ms.items():
        with open(os.path.join(OUT, k + ".json"), "w") as f:
            f.write(text(m))
    print("fleet/cards.py: %d matrices in %s" % (len(ms), os.path.relpath(OUT)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
