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
# Usage:  scripts/ratchet_sweep.sh          # run them all, print a verdict table
#         scripts/ratchet_sweep.sh --quiet  # only print failures
#
# Exit 0 = every ratchet PASS. Exit 1 = at least one RED (do NOT launch a gate).
# Build-free; takes ~70s. Safe to run while lanes are building.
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
set -uo pipefail

# Repo-relative, never an absolute checkout path: this script must work in any
# worktree, and a hardcoded path is what ratchet #3413 fails a cycle for.
REPO="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO" || exit 1

GATE="scripts/gate_full_cycle.sh"
[ -r "$GATE" ] || { echo "ratchet_sweep: cannot read $GATE" >&2; exit 1; }

QUIET=0
[ "${1:-}" = "--quiet" ] && QUIET=1

mapfile -t CHECKS < <(grep -oE 'scripts/check_[a-z_]+\.py' "$GATE" | sort -u)
if [ "${#CHECKS[@]}" -eq 0 ]; then
  # Fail closed: a sweep that found nothing to run must never look green.
  echo "ratchet_sweep: derived ZERO checks from $GATE — refusing to report green" >&2
  exit 1
fi

red=0
for s in "${CHECKS[@]}"; do
  name="$(basename "$s" .py)"
  rc=0
  out="$(timeout 300 python3 "$s" --strict 2>&1)" || rc=$?
  if [ "$rc" -ne 0 ]; then
    printf '%-42s FAIL\n' "$name"
    printf '%s\n' "$out" | tail -6 | sed 's/^/      | /'
    red=$((red + 1))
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
  if ! printf '%s\n' "$out" | grep -qE '\[tree=[^]]+ @ [^]]+ checker=[^]]+ dirty=(yes|no)\]'; then
    printf '%-42s FAIL\n' "$name"
    printf '      | %s printed NO ratchet identity: its verdict names no tree,\n' "$name"
    printf '      | so it cannot be traced to one (#10365). Give it the identity.\n'
    red=$((red + 1))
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
  echo "ratchet_sweep: ${#CHECKS[@]}/${#CHECKS[@]} PASS$RATCHET_IDENT"
else
  echo "ratchet_sweep: $red of ${#CHECKS[@]} RED — do NOT launch a gate$RATCHET_IDENT"
fi
exit $(( red == 0 ? 0 : 1 ))
