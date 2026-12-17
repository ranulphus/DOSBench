#!/usr/bin/env bash
# fleet/visit.sh - one card's visit to the Tualatin (docs/fleet.md; the fleet plan's "Each card's visit"): its matrix,
# fleet/cards/CARD.json (made by fleet/cards.py), through GLOSBench's session runner (tools/session.py): steps 1-7
# unattended, step 8 with the owner at the screen, step 9 to settle. The session stops at the first CRASH, NO-JOB or
# HANG (or a fault in a job's log, a job refused, a conformance test that hung) and says how to go on; so does this.
#
#   fleet/visit.sh CARD [--session ID] [--from-step N] [--no-watch] [--yes] [--dry-run] [--verbose]
#
#   CARD          a key of fleet/cards.py's table (fleet/cards.py --list: the visiting order)
#   --session ID  go on with a visit's session (the default: fleet-CARD-<date>-<time>, new)
#   --from-step N start at step N (1-9): after a stop, with the session's own --from for the jobs left
#   --no-watch    leave step 8 out (no owner at the screen); --yes: don't ask before it
#   --dry-run     the checks and every job's command; nothing runs on the PC
#
# Before the first job, and the visit stops when one fails:
#   - the card's conformance class is the PC's in RetroGPU's bench.local.toml ([pc.tualatin] card = CLASS: Glide's
#     and DOS-GL's conformance runners judge by it; the owner's swap changes the card, this file must follow);
#   - every program the matrix sends is built (the session's dry run: RetroGPU's make fleet-exes and make -C gl
#     conform-dos cpurate, GLOSBench's make glbench, DOS-Ports', Fifth Wheel's and Echoes' builds; DOS-GL's
#     conformance references made in RetroGPU's dev container);
#   - no other run.py job is on the PC, and GLOS answers there (glos ver: the kernel, recorded with every job too).
# The card's hazards, its owed items and the owner's watch list are printed first (the matrix's "visit"). At the end:
# report.py clocks (the clocks against the spec) and cards (the batch beside the cards before it) for the PC.
#
# Bench E is shared with GLOS: tell GLOS before a visit starts and when it ends. Power cycles are the owner's; never a
# BIOS call on a dead card (a card that stopped answering: stop and ask).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
card= sid= from=1 watch=1 ask=1 dry= verbose=
usage() { awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"; }
while [ $# -gt 0 ]; do
    case $1 in
        --session) sid=$2; shift ;;
        --from-step) from=$2; shift ;;
        --no-watch) watch= ;;
        --yes) ask= ;;
        --dry-run) dry=1 ;;
        --verbose) verbose=--verbose ;;
        -h|--help) usage; exit 0 ;;
        -*) echo "visit: unknown option $1" >&2; exit 2 ;;
        *) [ -z "$card" ] && card=$1 || { echo "visit: one card at a time" >&2; exit 2; } ;;
    esac
    shift
done
[ -n "$card" ] || { usage >&2; exit 2; }
matrix=$here/cards/$card.json
[ -f "$matrix" ] || { echo "visit: no $matrix (fleet/cards.py --list)" >&2; exit 2; }
case $from in [1-9]) ;; *) echo "visit: --from-step 1 to 9" >&2; exit 2 ;; esac
sid=${sid:-fleet-$card-$(date +%Y%m%d-%H%M)}
cd "$root" || exit 2

# The matrix's facts and the PC's, in one go (tools/session.py's own reading of RetroGPU's bench.toml).
facts=$(python3 - "$matrix" <<'PY'
import json, shlex, sys
sys.path.insert(0, "tools")
import session
m = json.load(open(sys.argv[1]))
pc = session.bench_pcs().get(m["pc"], {})
v = m.get("visit", {})
for k, val in (("pc", m["pc"]), ("name", m["card"]), ("want_class", m.get("class", "")),
               ("have_class", session.class_of(pc)), ("ssh", pc.get("ssh", "")), ("order", v.get("order", "?"))):
    print("%s=%s" % (k, shlex.quote(str(val))))
PY
) || { echo "visit: cannot read $matrix or RetroGPU's bench.toml" >&2; exit 2; }
eval "$facts"
echo "visit: $name ($card, $order of the fleet) on $pc, session $sid"
python3 - "$matrix" <<'PY'
import json, sys
v = json.load(open(sys.argv[1])).get("visit", {})
for title, key in (("hazards", "hazards"), ("owed besides the batch", "owed"), ("the owner's watch (step 8)", "watch")):
    print("  %s:" % title)
    for line in v.get(key, []):
        print("    - %s" % line)
PY

# The checks.
bad=
if [ "$want_class" != "$have_class" ]; then
    echo "visit: RetroGPU's bench.local.toml has [pc.$pc] card = \"$have_class\"; this card's class is \"$want_class\":" \
         "set it (the conformance runners judge by it), then run this again"
    bad=1
fi
steps="$from-9"
plan=$(python3 tools/run.py session "$matrix" --dry-run --session "$sid" --step "$steps" 2>&1) || bad=1
if echo "$plan" | grep -q "^session: missing"; then
    echo "$plan" | grep "^session: missing" | tr ',' '\n' | sed 's/^/  /'
    echo "visit: build what is missing first (docs/fleet.md, \"Builds\")"
    bad=1
fi
echo "$plan" | grep "^session: optional" || true
if pgrep -f "bench/run.py --pc $pc( |$)" > /dev/null; then
    echo "visit: another run.py job is on $pc:"; pgrep -af "bench/run.py --pc $pc( |$)" | cut -c1-160
    bad=1
fi
if [ -n "$dry" ]; then
    echo "$plan"
    [ -n "$bad" ] && echo "visit: (dry run) the checks above would stop the visit"
    exit 0
fi
if [ -n "$ssh" ]; then
    ver=$(python3 - "$matrix" <<'PY'
import json, sys
sys.path.insert(0, "tools")
import session
m = json.load(open(sys.argv[1]))
rc, said = session.glos_cmd(session.bench_pcs().get(m["pc"], {}), "glos ver", timeout=30)
print(said.strip() if rc == 0 else "")
PY
)
    [ -n "$ver" ] && echo "visit: $pc answers: $ver" || { echo "visit: GLOS doesn't answer on $pc ($ssh)"; bad=1; }
fi
[ -z "$bad" ] || exit 2

run_steps() {   # run_steps STEPS: the session's jobs of those steps; a stop ends the visit
    python3 tools/run.py session "$matrix" --session "$sid" --step "$1" $verbose
    local rc=$?
    if [ $rc -ne 0 ]; then
        echo "visit: stopped in steps $1 (rc $rc): the session's last line says which job and how to go on"
        echo "visit: after a check: fleet/visit.sh $card --session $sid --from-step N (and the session's own --from)"
        exit $rc
    fi
}

if [ "$from" -le 7 ]; then
    run_steps "$from-7"
fi
if [ "$from" -le 8 ]; then
    if [ -z "$watch" ]; then
        echo "visit: step 8 (the owner's watch) left out: run it later with --from-step 8 --session $sid"
    else
        go=y
        if [ -n "$ask" ]; then
            printf 'visit: step 8 wants the owner at the screen (the watch list above). Go on? [y/N] '
            read -r go < /dev/tty || go=n
        fi
        case $go in
            y|Y) run_steps 8 ;;
            *) echo "visit: step 8 left for later: fleet/visit.sh $card --session $sid --from-step 8" ;;
        esac
    fi
fi
run_steps 9
echo "visit: $name done (session $sid). Its clocks against the spec, then the batch beside the other cards:"
python3 tools/report.py clocks --pc "$pc" || true
python3 tools/report.py cards --pc "$pc" || true
echo "visit: the card's page in RetroGPU's docs/fleet-2026-12.md is owed: identity, BIOS, clocks against spec, WC," \
     "conformance, the owed items closed or left with reasons"
