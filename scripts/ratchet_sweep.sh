#!/usr/bin/env bash
# ratchet_sweep.sh — run every build-free ratchet the gate runs, and fail closed.
#
# WHY THIS EXISTS. The pre-gate sweep used to be a shell loop pasted into
# CLAUDE.md with the check names spelled out. That list drifted: a lane working
# from a worktree branched before the list was last corrected reported "all
# seven ratchets PASS" while the gate ran thirteen, and the one it had not been
# told about (check_toolchain_skip_surface) was RED — a ~50 min cycle would have
# burned on a known-fail. A hardcoded list is a second copy of a question the
# gate already answers, which is the drift this project's bug-fixing plan calls
# its dominant defect generator. So: never enumerate the checks. DERIVE them
# from the gate, which is the single authority for what a cycle runs.
#
# Usage:  scripts/ratchet_sweep.sh          # print a verdict table
#         scripts/ratchet_sweep.sh --quiet  # only print failures
#         scripts/ratchet_sweep.sh --fresh  # never reuse a stored result
#
# Exit 0 = every ratchet PASS. Exit 1 = at least one RED (do NOT launch a gate).
# Build-free, but not cheap: about 1000 CPU seconds, 14 minutes on a machine
# full of lanes. Safe to run while lanes are building.
#
# WHAT COUNTS AS A RED (#10365).  Two, and both are REDs the sweep already
# had a way to say:
#   * the checker exited non-zero (a finding, or a refusal — the sweep counts
#     every non-zero as a RED, which scripts/handback_check.sh then classifies);
#   * the checker exited ZERO but printed NO ratchet identity, so its verdict
#     names no tree and cannot be traced to one.  A checker that silently
#     drops the identity is a drift this family keeps paying for: two
#     checkers had landed without one and nothing noticed, because nothing
#     asked.  So the sweep asks, on the bytes the checker just printed.
#
# REUSE. A sweep that was all PASS on a clean tree is stored, and a later sweep
# of the SAME state prints that table and marks its summary line "reused".
# scripts/ratchet_sweep_store.py holds the key and the rules; whenever it is in
# doubt the sweep runs. A RED is never stored, and a finding bars its state from
# the store; a checker that did not measure (timeout, refusal) does not. Two sweeps of one state do not run
# side by side: the second waits for the first. scripts/pregate.sh passes
# --fresh, and so must anything else that decides whether a gate may start.
set -uo pipefail

# Repo-relative, never an absolute checkout path: this script must work in any
# worktree, and a hardcoded path is what ratchet #3413 fails a cycle for.
REPO="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO" || exit 1

GATE="scripts/gate_full_cycle.sh"
[ -r "$GATE" ] || { echo "ratchet_sweep: cannot read $GATE" >&2; exit 1; }

QUIET=0
FRESH=0
for arg in "$@"; do
  case "$arg" in
    --quiet) QUIET=1 ;;
    --fresh) FRESH=1 ;;
    *) echo "ratchet_sweep: unknown argument '$arg'" >&2; exit 2 ;;
  esac
done

mapfile -t CHECKS < <(grep -oE 'scripts/check_[a-z_]+\.py' "$GATE" | sort -u)
if [ "${#CHECKS[@]}" -eq 0 ]; then
  # Fail closed: a sweep that found nothing to run must never look green.
  echo "ratchet_sweep: derived ZERO checks from $GATE — refusing to report green" >&2
  exit 1
fi

# Creating a __pycache__ would look like a change to the tree during the sweep.
export PYTHONDONTWRITEBYTECODE=1
STORE=scripts/ratchet_sweep_store.py
# Longer than a sweep takes on a loaded machine (838 s measured): a waiter that
# gave up earlier would repeat the work it waited for.
LOCK_WAIT_S=1800
KEY=""
LOCK=""
if [ -r "$STORE" ]; then
  # Two lines, or nothing plus the reason on stderr.
  { read -r KEY; read -r LOCK; } < <(python3 "$STORE" key "$REPO")
  [ -n "$LOCK" ] || KEY=""
fi
REUSED=""
if [ -n "$KEY" ] && [ "$FRESH" -eq 0 ]; then
  # The lock lives on this shell's descriptor, so it dies with this shell. The
  # checkers must not inherit it (9>&- below): one that outlives a killed sweep
  # would keep every later sweep of this state waiting.
  if exec 9>"$LOCK"; then
    flock -n 9 || {
      echo "ratchet_sweep: another sweep of this state is running; waiting for it" >&2
      flock -w "$LOCK_WAIT_S" 9 || echo "ratchet_sweep: waited ${LOCK_WAIT_S}s; running without it" >&2
    }
  fi
fi
# Taken before the last look at the state, so an edit after that look is seen.
START_NS="$(date +%s%N)"
if [ -n "$KEY" ] && [ "$FRESH" -eq 0 ]; then
  rc=0
  stored="$(python3 "$STORE" get "$REPO" "$KEY" "${CHECKS[@]}" 9>&-)" || rc=$?
  case "$rc" in
    0) REUSED="${stored%%$'\n'*}" ;;
    1) ;;
    *) KEY="" ;;
  esac
fi
if [ -n "$REUSED" ]; then
  [ "$QUIET" -eq 1 ] || printf '%s\n' "$stored" | tail -n +2 | while IFS= read -r s; do
    printf '%-42s PASS\n' "$(basename "$s" .py)"
  done
  CHECKS_TO_RUN=()
else
  CHECKS_TO_RUN=("${CHECKS[@]}")
  # Before the run: a RED that cannot be written later must not leave a PASS.
  [ -z "$KEY" ] || python3 "$STORE" drop "$KEY" 9>&-
fi

red=0
findings=0
for s in "${CHECKS_TO_RUN[@]}"; do
  name="$(basename "$s" .py)"
  rc=0
  out="$(exec 9>&-; timeout 300 python3 "$s" --strict 2>&1)" || rc=$?
  if [ "$rc" -ne 0 ]; then
    printf '%-42s FAIL\n' "$name"
    printf '%s\n' "$out" | tail -6 | sed 's/^/      | /'
    red=$((red + 1))
    # 124 and 137: the time limit or a kill. 2: this repository's "refused to
    # measure". RED all the same, but no finding about this state.
    case "$rc" in 124|137|2) ;; *) findings=$((findings + 1)) ;; esac
    continue
  fi
  # #10365: a verdict line that names NO tree cannot be traced to one, and a
  # ratchet that silently drops its identity is the drift this family keeps
  # paying for: two checkers had landed without one and NOTHING noticed,
  # because nothing asked.  So the sweep asks, on the bytes the checker just
  # printed: a checker that printed no identity is a FAIL, not a PASS.  The
  # shape is the module's own (`[tree=... @ ... checker=... dirty=...]`), and
  # the fail-soft fallback -- `tree=unknown`, used when the module could not
  # be imported -- does NOT match it, so a checker running without its
  # neighbours is caught too.
  #
  # This is the ENFORCEMENT MECHANISM for the identity's coverage: the sweep
  # already runs every checker the gate runs, so a checker that opts out of
  # the identity is RED here -- at every pre-gate sweep and at every review's
  # check-12 sweep -- instead of passing quietly.  The per-check row keeps
  # its shape (NAME then FAIL), so scripts/handback_check.sh's END-ANCHORED
  # RED match still finds it.
  # The identity is asked with a HERE-STRING, never with a pipe.  `grep -q`
  # exits at the FIRST match and closes the read end, so a producer that still
  # has bytes to write dies of SIGPIPE -- and `set -o pipefail` then hands the
  # PIPELINE's status (141) to the caller, which reads "no identity" for a
  # checker that printed one.  MEASURED on this tree: a checker whose output is
  # 1115 bytes (check_seam_accessor_conformance) missed its identity 1 time in
  # 1500 runs, and one of 829 KB missed it in EVERY run; with the here-string,
  # 0 misses in 30 000 runs.  A false miss HERE is a FALSE RED: a green ratchet
  # reported as "printed NO ratchet identity", which is the verdict that says
  # "do NOT launch a gate" -- so the sweep refused to certify a green tree.
  if ! grep -qE '\[tree=[^]]+ @ [^]]+ checker=[^]]+ dirty=(yes|no|unknown)\]' <<<"$out"; then
    printf '%-42s FAIL\n' "$name"
    printf '      | %s printed NO ratchet identity: its verdict names no tree,\n' "$name"
    printf '      | so it cannot be traced to one (#10365). Give it the identity.\n'
    red=$((red + 1))
    findings=$((findings + 1))
    continue
  fi
  # #11332: A TREE WHOSE STATE WAS NOT MEASURED is not a clean tree.  The
  # identity says `dirty=unknown` when `git status` gave no answer (the call
  # was killed at the module's 30 s limit, or failed), and a ratchet that
  # certifies a tree whose state it does not know certifies nothing.  So the
  # third value is a FAIL here, and it is a FAIL with its OWN message: the
  # checker DID print an identity, so the row above does not apply.
  if grep -qE '\[tree=[^]]+ @ [^]]+ checker=[^]]+ dirty=unknown\]' <<<"$out"; then
    printf '%-42s FAIL\n' "$name"
    printf '      | %s printed dirty=unknown: the tree state was NOT MEASURED\n' "$name"
    printf '      | (git status gave no answer), so its verdict names no state (#11332).\n'
    red=$((red + 1))
    findings=$((findings + 1))
    continue
  fi
  [ "$QUIET" -eq 1 ] || printf '%-42s PASS\n' "$name"
done

echo "----"
# #10334: the summary line NAMES THE TREE AND THE SWEEP that measured it, so a
# number quoted from the wrong checkout cannot be mistaken for a number about
# the tree the reader meant (the stale main checkout is a self-consistent
# measurement: its checkers and its baselines are the same old pair).  This is
# an APPEND: scripts/handback_check.sh greps '^ratchet_sweep: ' and
# scripts/pregate.sh takes `tail -1` of this log, so the line keeps its first
# token and stays the last line.  The per-check rows above are deliberately NOT
# touched: handback_check.sh matches them END-ANCHORED
# ('^[A-Za-z0-9_.-]+[[:space:]]+FAIL$'), so appending there would break it.
# No verdict, count or exit code changes here.
#
# $REPO is passed explicitly: this sweep `cd`s into it and runs every checker
# there, so it is the tree that was measured.  (scripts/gate/tests/
# test_handback_check_ratchet_row.py copies this script into a synthetic tree
# with NO ratchet_identity.py, so the identity is allowed to be absent and the
# fallback SAYS so rather than dropping it.)  The module canonicalises the
# path it is given, so the sweep's summary and the checkers in the SAME sweep
# name the same tree even when the sweep was entered through a SYMLINK: one
# tree had two spellings reachable, and an identity that can spell one tree
# two ways cannot be compared across checkers (#10365).
RATCHET_IDENT="$(python3 scripts/ratchet_identity.py "$REPO" scripts/ratchet_sweep.sh 2>/dev/null || true)"
[ -n "$RATCHET_IDENT" ] || RATCHET_IDENT=' [tree=unknown checker=unknown dirty=unknown]'
if [ "$red" -eq 0 ]; then
  if [ -z "$REUSED" ] && [ -n "$KEY" ]; then
    # A state that cannot be stored says why on stderr; the PASS stands.
    python3 "$STORE" put "$REPO" "$KEY" "$START_NS" \
      $(( ($(date +%s%N) - START_NS) / 1000000000 )) "${CHECKS[@]}" 9>&-
  fi
  echo "ratchet_sweep: ${#CHECKS[@]}/${#CHECKS[@]} PASS$RATCHET_IDENT${REUSED:+ reused: $REUSED}"
else
  [ -z "$KEY" ] || [ "$findings" -eq 0 ] || python3 "$STORE" red "$KEY" 9>&-
  echo "ratchet_sweep: $red of ${#CHECKS[@]} RED — do NOT launch a gate$RATCHET_IDENT"
fi
exit $(( red == 0 ? 0 : 1 ))
