#!/usr/bin/env bash
# pool_lanes.sh — count the LIVE LANES from OPENCODE ITSELF, not from the ledger.
#
# WHY THIS EXISTS. `run_status.sh`'s `pool` row counts the DISTINCT lanes that
# hold a `live` row in the claims ledger. A ledger row is a CLAIM, not a
# measurement: on 2026-11-03 a lane was claimed, its worktree was created, and
# NO AGENT WAS EVER DISPATCHED — the ledger said "live", the UI said "0 live
# agents", and the two disagreed. The disagreement was the LEDGER's error, not
# the UI's: the claim was filed for an agent that did not exist.
#
# THIS SCRIPT asks the SERVER. A lane is live iff there is a child session of
# this session with NO outcome yet (`outcome` is null while a session runs and
# is set to "succeeded"/"error" when it ends).
#
#   scripts/pool_lanes.sh [--claims <path>] [--project <dir>] [--sessions <json>]
#
# It prints the live lanes and then a RECONCILIATION against the ledger:
#
#   PHANTOM   a `live` claim with NO running session   (the erroneous count)
#   UNCLAIMED a running session with NO `live` claim    (an unrecorded lane)
#
# Exit 0 when the two agree; exit 3 when they do not (so a heartbeat can act).
# Exit 70 when the MEASUREMENT could not be completed at all (the server, the
# session list, or the claims ledger could not be read).
#
# THE LEDGER. `$BEZEL_STATUS_CLAIMS` when it is set, else `$BEZEL_SCRATCH/claims.tsv`
# (`BEZEL_SCRATCH` defaults to /var/tmp/bezel-scratch) — THE SAME DEFAULT
# `run_status.sh`'s `pool` row uses, so the two tools that count the pool can
# never disagree about WHICH file they read. Before this, the default pointed at
# the R38 run's ledger, so with the variable unset the script reconciled the
# WRONG RUN's claims against the current server (#10277).
#
# A LEDGER THAT CANNOT BE READ IS NOT AN EMPTY POOL. A missing, non-regular,
# unreadable or UNDECODABLE ledger means the RECONCILIATION DID NOT HAPPEN:
# the script says so loudly and exits 70 rather than reporting "the ledger and
# opencode AGREE" (the fail-open shape #10302 measured in gc_scratch.sh — a
# read that failed must not be indistinguishable from a read of nothing).
# Point the script at the run's ledger with `--claims <path>` (or
# `BEZEL_STATUS_CLAIMS`).
#
# THE LEDGER IS READ STRICTLY (#10311). A corrupt byte used to be replaced by
# U+FFFD, so the session id in a `live` row was MANGLED, the mangled id
# matched no live session, and a lane that was RUNNING was reported DEAD —
# a false verdict, on both sides (the real session was reported UNRECORDED),
# produced from a corrupt file with no loud line anywhere. A reconciliation run
# on a mangled ledger is not a measurement. The sibling that reconciles the
# SAME file (live_lanes.py) has read it strictly since #10304, so this one
# does too: two tools, one ledger, one conclusion.
#
# NOTE: the ledger's last-wins key is (lane, issue) — a lane is cleared by
# appending a done-row under its ORIGINAL issue key, not a new one.

set -uo pipefail

# THE LEDGER — the same default `run_status.sh` uses (#10277: the default used
# to name the R38 run's file, so with BEZEL_STATUS_CLAIMS unset this script
# counted the WRONG run's lanes).
SCRATCH="${BEZEL_SCRATCH:-/var/tmp/bezel-scratch}"
CLAIMS="${BEZEL_STATUS_CLAIMS:-$SCRATCH/claims.tsv}"
PROJECT="${BEZEL_PROJECT_DIR:-$PWD}"
SESSIONS=""
OPENCODE_BIN="${OPENCODE_BIN:-opencode}"
export PATH="${HOME}/.opencode/bin:${PATH}"

usage() { sed -n '2,/^$/p' "$0" | sed 's/^# \{0,1\}//'; }

while [ $# -gt 0 ]; do
  case "$1" in
    --claims)   CLAIMS="$2"; shift 2 ;;
    --project)  PROJECT="$2"; shift 2 ;;
    --sessions) SESSIONS="$2"; shift 2 ;;
    -h|--help)  usage; exit 0 ;;
    *) echo "pool_lanes: unknown argument '$1'" >&2; exit 64 ;;
  esac
done

tmp=""
cleanup() { [ -n "$tmp" ] && rm -f "$tmp"; }
trap cleanup EXIT

if [ -z "$SESSIONS" ]; then
  tmp="$(mktemp)"
  if ! "$OPENCODE_BIN" api session.list --param "directory=$PROJECT" >"$tmp" 2>/dev/null; then
    echo "pool_lanes: could not reach the opencode server (opencode api session.list failed)" >&2
    exit 70
  fi
  SESSIONS="$tmp"
fi

python3 - "$SESSIONS" "$CLAIMS" <<'PY'
import json, os, subprocess, sys

sess_path, claims_path = sys.argv[1], sys.argv[2]

# The AGENT PROCESSES that are alive right now.  A lane is an `opencode run`
# process, so the process table is the DIRECT measure of "an agent exists" --
# the session's own timestamps are only a proxy (see below).
ps_ok = True
try:
    ps_out = subprocess.run(["ps", "-eo", "args="], capture_output=True,
                            text=True, timeout=30).stdout
except Exception:
    ps_out = ""
    ps_ok = False
agent_sessions = set()
for line in ps_out.splitlines():
    parts = line.split()
    # THE ARGV MUST LOOK LIKE THE AGENT'S, not merely CONTAIN IT.  A shell
    # command line that merely MENTIONS the words -- e.g. the coordinator's
    # own `ps ... | grep -F "opencode run --session ses_..."` -- would
    # otherwise be read as an AGENT, and a DEAD lane would be counted LIVE
    # (measured 2026-11-03: the scan invented two sessions, one of them
    # the coordinator's own grep).  So: argv[0] must be the opencode
    # binary and argv[1] must be `run`.
    if len(parts) < 3:
        continue
    if os.path.basename(parts[0]) != "opencode" or parts[1] != "run":
        continue
    if "--session" in parts:
        i = parts.index("--session")
        if i + 1 < len(parts):
            agent_sessions.add(parts[i + 1])

try:
    with open(sess_path, encoding="utf-8") as fh:
        blob = json.load(fh)
except Exception as exc:
    print(f"pool_lanes: cannot parse the session list: {exc}", file=sys.stderr)
    sys.exit(70)
rows = blob.get("data", blob) if isinstance(blob, dict) else blob

# A lane is live iff ITS AGENT PROCESS IS ALIVE.
#
# WHY THE PROCESS, AND NOT THE SESSION (measured 2026-11-03, the R38 run).
# A lane IS an `opencode run --session <id>` process, so the process table is
# the DIRECT measure of "an agent exists".  The session's own fields are only
# a proxy, and the proxy is wrong in TWO measured ways:
#   * a RESUMED session keeps the OUTCOME OF ITS PREVIOUS RUN until the new
#     run ends, so `outcome is None` alone calls a RUNNING lane DEAD; and
#   * an agent whose PROCESS died leaves a session whose `outcome` is still
#     None and whose `time.idle` was never refreshed, so `outcome is None`
#     alone calls a DEAD lane LIVE.  Measured: 8 sessions read live while
#     only 6 agent processes existed -- two lanes had already finished and
#     the pool over-counted them.
# ⇒ SO: the process table decides.  A session with no agent process has no
# agent.  If the process table cannot be READ AT ALL (`ps` failed), fall back
# to the session fields -- never report a pool of zero because `ps` failed.
# ⇒ BUT an EMPTY PROCESS TABLE IS NOT A FAILURE: it means there is no agent
# right now, and the session fields would then OVER-count (a dead agent
# leaves a session whose `idle` was never refreshed).  So the fallback is
# taken only when `ps` FAILED, not when `ps` answered.
live = {}
if not ps_ok:
    for r in rows:
        if not r.get("parentID"):
            continue
        t = r.get("time") or {}
        if r.get("outcome") is None or ((t.get("updated") or 0) > (t.get("idle") or 0)):
            live[r["id"]] = (r.get("title") or "")[:60]
else:
    for r in rows:
        if not r.get("parentID"):
            continue
        if r["id"] in agent_sessions:
            live[r["id"]] = (r.get("title") or "")[:60]

print(f"pool_lanes: {len(live)} live agent session(s) per opencode")

# The ledger: last-wins per (lane, issue); a lane is live while it holds a
# `live` claim.
#
# A LEDGER THAT CANNOT BE READ IS NOT AN EMPTY LEDGER. The reconciliation
# exists to compare the ledger with the server; with no ledger there is
# nothing to compare, and saying "the ledger and opencode AGREE" would be a
# FAIL-OPEN (the shape #10302 measured in gc_scratch.sh: a read that failed
# must not be indistinguishable from a read of nothing). So the read is
# checked, and a ledger that is missing / not a regular file / unreadable
# ends the run with exit 70 — the status this script already uses for a
# measurement it could not complete — and a loud line naming the path.
#
# AND A LEDGER THAT CANNOT BE DECODED IS IN THE SAME STATE (#10311). The
# read is STRICT — no errors="replace" — so a corrupt byte is a decode
# failure rather than a silent U+FFFD. The consequence is the same as an
# unreadable path: the ledger's claims are NOT AVAILABLE, so the
# reconciliation did not happen, so the tool must not report a verdict about
# it. Exit 70, the same status as the other unreadable shapes, with the same
# loud line naming the path and the reason.
claims = {}
ledger_problem = None
if not os.path.exists(claims_path):
    ledger_problem = "no such file"
elif not os.path.isfile(claims_path):
    ledger_problem = "not a regular file"
else:
    try:
        with open(claims_path, encoding="utf-8") as fh:
            for line in fh:
                parts = line.rstrip("\n").split("\t")
                if len(parts) < 2 or parts[0] == "issue":
                    continue
                claims[(parts[1], parts[0])] = parts[-1]
    except UnicodeDecodeError as exc:
        # The BYTES are readable; the ledger's TEXT is not. Same consequence:
        # no claims, no reconciliation, no verdict. The reason is named in
        # live_lanes.py's words, so the two tools name the same reason for the
        # same file.
        ledger_problem = "not valid UTF-8 (%s)" % exc.reason
    except OSError as exc:
        ledger_problem = exc.strerror or str(exc)

if ledger_problem is not None:
    sys.stdout.flush()
    print(f"pool_lanes: the claims ledger {claims_path} CANNOT BE READ "
          f"({ledger_problem}) — the reconciliation was NOT performed, so the "
          "pool is UNKNOWN, not 0; pass --claims <path> (or set "
          "BEZEL_STATUS_CLAIMS) to point at the run's ledger", file=sys.stderr)
    sys.exit(70)
print(f"pool_lanes: claims ledger {claims_path}")

live_claims = {}
for (lane, issue), status in claims.items():
    if status.startswith("live"):
        live_claims[lane] = status

# The ledger now carries the session id in the status (status=live:…:ses_…).
claim_sessions = {}
for lane, status in live_claims.items():
    for tok in status.split(":"):
        if tok.startswith("ses_"):
            claim_sessions[lane] = tok

phantom = sorted(l for l in live_claims if l not in claim_sessions)
dead = sorted(l for l in live_claims
              if l in claim_sessions and claim_sessions[l] not in live)
unrecorded = sorted(
    sid for sid in live
    if not any(v == sid for v in claim_sessions.values())
)

for lane in sorted(live_claims):
    sid = claim_sessions.get(lane, "-")
    title = live.get(sid, "")
    if sid == "-":
        mark = "?? "          # a live claim with NO session id: unverifiable
    elif sid in live:
        mark = "OK "
    else:
        mark = "!! "          # the session ENDED: the lane is DEAD
    print(f"  {mark}{lane:<24} {sid:<28} {title}")

for lane in phantom:
    print(f"  PHANTOM   {lane}: a `live` claim with NO running session "
          f"— the claim is a promise, not an agent")
for lane in dead:
    print(f"  DEAD      {lane}: the claim says `live` but its session "
          f"({claim_sessions[lane]}) has ENDED — the lane died or handed "
          f"its turn back; re-dispatch it or close the claim")
for sid in unrecorded:
    print(f"  UNRECORDED {sid}: a running session with NO `live` claim "
          f"— {live.get(sid,'')}")

if phantom or dead or unrecorded:
    print("pool_lanes: MISMATCH — the ledger and opencode disagree")
    sys.exit(3)
print("pool_lanes: the ledger and opencode AGREE")
PY
