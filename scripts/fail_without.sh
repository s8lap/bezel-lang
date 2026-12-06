#!/usr/bin/env bash
# fail_without.sh — PERFORM a lane's fail-without proof and PRINT THE TRANSCRIPT.
#
# WHY THIS EXISTS.  docs/ops/lane-contract.md item 7 (the producer's
# fail-without proof) and docs/ops/review-contract.md check 2 (the reviewer's)
# both describe the proof in PROSE and leave the lane to execute it with its
# own hands.  #10322 measured what happens when the prose names the wrong
# command: the obvious spelling
#
#     git checkout <base> -- <the files the fix touched>
#
# is a SILENT NO-OP for every fix that ADDED a file — git aborts the whole
# pathspec list, `git status --short` stays EMPTY, the tree is unchanged, and
# the row still passes.  The lane cannot tell.  This script PERFORMS the leg,
# so the thing a lane hands back is a transcript the tool measured, not a
# claim the lane wrote.
#
# THE SEVEN STEPS (issue #10324), in order:
#   1. snapshot the tip tree (`git rev-parse HEAD^{tree}`).
#   2. `git revert -n --no-edit <sha>`.
#   3. FAIL CLOSED if the revert did not land: the status is empty, OR
#      `git write-tree` equals the tip's tree, OR the revert errored -> the
#      leg is UNMEASURED and this script exits non-zero.
#   3b. FAIL CLOSED if the revert did not restore the fix's own files to their
#      pre-fix content: the base leg must be "the fix removed", not "some
#      other tree".
#   4. restore the test-side files (`git checkout <sha> -- <the test files>`)
#      so the new row still EXISTS, and FAIL CLOSED if the filter matches
#      zero tests.
#   5. run the filter and REQUIRE it to be RED.
#   6. `git revert --quit`; `git reset --hard HEAD`; run the filter again and
#      REQUIRE it to be GREEN.
#   7. print the whole transcript — both legs' output, the status, the two
#      trees.
#
# IT MUST NOT DESTROY WORK.  Step 6 runs `git reset --hard HEAD`, which would
# DESTROY any uncommitted work in the lane's worktree.  So this script
# REFUSES to run on a dirty tree, and it leaves the worktree EXACTLY as it
# found it (both are checked, and both are printed).
#
# USAGE.
#   scripts/fail_without.sh <base> <sha> <filter> [--area <group>]
#                          [--test-files <path>]...
#
#   <base>        the ref the lane's branch is based on.  It must resolve,
#                 and it must be an ancestor of <sha>: the fix is measured
#                 against the tree the lane claims it started from.
#   <sha>         the FIX commit to revert for the base leg.  It must be in
#                 this tree (an ancestor of HEAD).
#   <filter>      the gtest filter (a suite-or-name SUBSTRING, the same
#                 thing scripts/agent_check.sh takes) to run on both legs.
#   --area        the test area group, passed straight to agent_check.sh.
#   --test-files  a test-side file that must SURVIVE the revert, restored
#                 from <sha> after the revert so the new row still EXISTS.
#                 REPEATABLE, and REQUIRED: this script fails closed when
#                 the list is empty.  Paths are relative to the REPO ROOT.
#                 (See THE TEST-FILE QUESTION below.)
#
# THE TEST-FILE QUESTION IS STILL OPEN.  The repo has no marker for "this
# file is a test file", and issue #10324 says the answer "determines whether
# step 4 is right" and that the run "should not make [that decision]
# unilaterally".  This script takes the SIMPLEST interpretation: the test
# files are an EXPLICIT ARGUMENT, and the script fails closed when the list is
# empty, when a named path is not tracked, when a named path is not present in
# <sha>, or when the filter matches zero tests.  That is a reading, not a
# ruling: a repo-wide marker may still be the right answer.
#
# EXIT CODES.
#   0  the proof HELD: the base leg was RED and the tip leg was GREEN.
#   1  the proof did NOT hold: a leg was not what it must be (the base leg
#      was not RED, or the tip leg was not GREEN).  The transcript says which.
#   2  UNMEASURED: this script refused, or could not measure (dirty tree,
#      bad arguments, the revert did not land, the revert errored, the filter
#      matched zero tests, the run produced no summary, the restore failed).
#      An UNMEASURED leg is NOT a pass and NOT a failure: it is no evidence.
#
# THE RUNNER.  The filter is run through `<repo>/scripts/agent_check.sh` — the
# repo's ONE blessed build+test command — with `--no-results-cache`, because
# lane-contract item 3a says the fail-without and pass-with arms must
# EXECUTE and not be served from the results cache.  The runner is resolved
# from the REPO ROOT, not from this script's own directory, so that the
# base leg builds the REVERTED tree.  The verdict is read from the harness's
# own summary line ("N passed, M failed"), which is the same contract
# agent_check.sh reports; a leg whose output carries NO summary line, or whose
# filter matched zero tests, is UNMEASURED.
#
# WHY IT RE-EXECS ITSELF FROM A COPY.  The base leg REWRITES THE WORKING
# TREE, and this script LIVES IN the working tree: bash reads a script file
# lazily, so a file that changes under a running shell corrupts it.  A fix
# that touches `scripts/fail_without.sh` would rewrite this very file
# mid-run.  So the first thing the script does is copy itself out of the tree
# and exec the copy.

set -uo pipefail

PROG="fail_without"

# --- re-exec from a private copy OUTSIDE the tree ---------------------------
# See the note above.  The copy lives in $TMPDIR (never in the repo), and the
# child removes it on exit.
if [ "${BEZEL_FAIL_WITHOUT_SELF:-0}" != "1" ]; then
  self="$0"
  case "$self" in /*) ;; *) self="$PWD/$self" ;; esac
  if [ ! -f "$self" ]; then
    echo "$PROG: cannot find my own script at '$self'" >&2
    exit 2
  fi
  copy="$(mktemp "${TMPDIR:-/var/tmp}/fail_without.XXXXXXXX")" || {
    echo "$PROG: mktemp failed" >&2; exit 2; }
  cp -- "$self" "$copy" || { rm -f -- "$copy"; echo "$PROG: copy failed" >&2; exit 2; }
  export BEZEL_FAIL_WITHOUT_SELF=1
  export BEZEL_FAIL_WITHOUT_COPY="$copy"
  exec bash "$copy" "$@"
fi

# --- small helpers ------------------------------------------------------------
say()  { printf '%s: %s\n' "$PROG" "$*"; }
hdr()  { printf '\n== %s: %s ==\n' "$PROG" "$*"; }
die2() { printf '%s: UNMEASURED: %s\n' "$PROG" "$*" >&2; exit 2; }

usage() {
  cat >&2 <<EOF
usage: scripts/fail_without.sh <base> <sha> <filter> [--area <group>]
                               [--test-files <path>]...

  <base>        the base ref the lane's branch is based on (must be an
                ancestor of <sha>).
  <sha>         the fix commit to revert for the base leg.
  <filter>      the gtest filter (suite-or-name substring) to run on both legs.
  --area        the test area group, passed to scripts/agent_check.sh.
  --test-files  a test-side file that must survive the revert.  Repeatable
                and REQUIRED (the script fails closed when it is empty).
                Paths are relative to the repo root.

exit 0 = the proof held; 1 = the proof did not hold; 2 = UNMEASURED.
EOF
}

# --- argument parsing ---------------------------------------------------------
BASE=""; SHA=""; FILTER=""; AREA=""
TEST_FILES=()
positional=0
while [ $# -gt 0 ]; do
  case "$1" in
    --area)
      [ $# -ge 2 ] || die2 "--area needs a value"
      AREA="$2"; shift 2 ;;
    --area=*)
      AREA="${1#--area=}"; shift ;;
    --test-files)
      [ $# -ge 2 ] || die2 "--test-files needs a value"
      TEST_FILES+=("$2"); shift 2 ;;
    --test-files=*)
      TEST_FILES+=("${1#--test-files=}"); shift ;;
    -h|--help)
      usage; exit 2 ;;
    -*)
      usage; die2 "unknown option '$1'" ;;
    *)
      case "$positional" in
        0) BASE="$1" ;;
        1) SHA="$1" ;;
        2) FILTER="$1" ;;
        *) die2 "too many positional arguments ('$1'); the order is <base> <sha> <filter>" ;;
      esac
      positional=$((positional + 1)); shift ;;
  esac
done

[ -n "$BASE" ]   || { usage; die2 "<base> is required"; }
[ -n "$SHA" ]    || { usage; die2 "<sha> is required"; }
[ -n "$FILTER" ] || { usage; die2 "<filter> is required"; }
if [ "${#TEST_FILES[@]}" -eq 0 ]; then
  usage
  die2 "--test-files is REQUIRED: the tool must know which test-side files survive the revert (the repo has no marker for a 'test file', so the list is an explicit argument; an empty list is UNMEASURED, not a pass)"
fi

# --- the repo -----------------------------------------------------------------
ROOT="$(git rev-parse --show-toplevel 2>/dev/null)" || die2 "not inside a git worktree"
cd "$ROOT" || die2 "cannot cd to the repo root '$ROOT'"

RUNNER="$ROOT/scripts/agent_check.sh"
[ -x "$RUNNER" ] || die2 "no runner at '$RUNNER' (this script runs the filter through the repo's scripts/agent_check.sh)"

base_sha="$(git rev-parse --verify --quiet "$BASE^{commit}")" \
  || die2 "cannot resolve base '$BASE' to a commit"
sha_sha="$(git rev-parse --verify --quiet "$SHA^{commit}")" \
  || die2 "cannot resolve sha '$SHA' to a commit"

git merge-base --is-ancestor "$base_sha" "$sha_sha" \
  || die2 "base '$BASE' ($base_sha) is not an ancestor of the fix '$SHA' ($sha_sha): the fail-without leg would be measured against a tree the lane did not start from"
git merge-base --is-ancestor "$sha_sha" HEAD \
  || die2 "the fix '$SHA' ($sha_sha) is not in this tree (HEAD is $(git rev-parse HEAD)): there is nothing to revert"

# --- the test-side files must be real ------------------------------------------
# Checked BEFORE the tree is touched, so a typo costs nothing.  A path that
# is not tracked, or that the fix commit does not contain, could not be
# restored in step 4 — the new row would simply not exist and the base leg
# would be measuring nothing.
for f in ${TEST_FILES[@]+"${TEST_FILES[@]}"}; do
  git ls-files --error-unmatch -- "$f" >/dev/null 2>&1 \
    || die2 "the test-side file '$f' is not tracked in this tree"
  if [ -z "$(git ls-tree --name-only "$sha_sha" -- "$f" 2>/dev/null)" ]; then
    die2 "the test-side file '$f' is not present in the fix commit $sha_sha, so step 4 could not restore it"
  fi
done

WORKDIR=""
BASE_LOG=""
TIP_LOG=""

# The restore.  Set once the tree has been mutated, so a refusal before that
# point cannot destroy anything.
MUTATED=0
restore_tree() {
  git revert --quit >/dev/null 2>&1 || true
  git reset --hard HEAD >/dev/null 2>&1 || true
}
cleanup() {
  rc=$?
  if [ "$MUTATED" = "1" ]; then
    restore_tree
  fi
  [ -n "${BEZEL_FAIL_WITHOUT_COPY:-}" ] && rm -f -- "$BEZEL_FAIL_WITHOUT_COPY"
  [ -n "$WORKDIR" ] && rm -rf -- "$WORKDIR" 2>/dev/null
  exit "$rc"
}
trap cleanup EXIT

WORKDIR="$(mktemp -d "${TMPDIR:-/var/tmp}/fail_without.XXXXXXXX")" || die2 "mktemp -d failed"
BASE_LOG="$WORKDIR/base-leg.log"
TIP_LOG="$WORKDIR/tip-leg.log"

# --- the tree must be CLEAN: step 6 runs `git reset --hard HEAD` -------------
status_before="$(git status --short 2>&1)"
if [ -n "$status_before" ]; then
  say "REFUSING to run: the working tree is DIRTY."
  say "  Step 6 of the proof runs 'git reset --hard HEAD', which would DESTROY"
  say "  the uncommitted work listed below.  Commit it (or move it aside) first."
  printf '%s\n' "$status_before" | sed 's/^/    /' >&2
  exit 2
fi

tip_sha="$(git rev-parse HEAD)"
tip_tree="$(git rev-parse HEAD^{tree})"

# --- the transcript -----------------------------------------------------------
hdr "fail-without proof for $SHA ($sha_sha) against base $BASE ($base_sha)"
say "repo root:      $ROOT"
say "tip commit:     $tip_sha"
say "tip tree:       $tip_tree"
say "fix commit:     $sha_sha (parent $(git rev-parse --verify --quiet "$sha_sha^" 2>/dev/null || echo '?'))"
say "base:           $BASE ($base_sha)"
say "filter:         $FILTER"
say "area:           ${AREA:-<the runner default>}"
say "test files:     ${TEST_FILES[*]}"

# --- step 2: revert the fix ----------------------------------------------------
hdr "step 2 — revert the fix (git revert -n --no-edit $sha_sha)"
echo "\$ git revert -n --no-edit $sha_sha"
# The tree is about to be mutated, so the restore must be armed FIRST: if the
# revert succeeds and something LATER fails, the trap has to put the tree
# back.
MUTATED=1
revert_out="$(git revert -n --no-edit "$sha_sha" 2>&1)"
revert_rc=$?
if [ -n "$revert_out" ]; then printf '%s\n' "$revert_out" | sed 's/^/  /'; fi
say "exit status: $revert_rc"
if [ "$revert_rc" -ne 0 ]; then
  say "the revert ERRORED: the base leg is UNMEASURED (nothing was measured)."
  restore_tree
  exit 2
fi

# --- step 3: the LANDING CHECK ------------------------------------------------
# This is the cheap guard worth having on its own: it is the one that would
# have caught all three of 2026-12-06's failures.
hdr "step 3 — did the revert LAND?"
status_after="$(git status --short 2>&1)"
tree_after="$(git write-tree 2>&1)"
say "status after the revert:"
if [ -n "$status_after" ]; then printf '%s\n' "$status_after" | sed 's/^/    /'; else say "    (EMPTY)"; fi
say "tree after the revert: $tree_after"
say "tip tree:              $tip_tree"

if [ -z "$status_after" ]; then
  say "UNMEASURED: the revert did not LAND — 'git status --short' is EMPTY."
  say "  This is #10322's no-op: the base leg would measure the fix STILL IN"
  say "  PLACE, so the row would pass and the proof would be a fiction."
  restore_tree
  exit 2
fi
if [ "$tree_after" = "$tip_tree" ]; then
  say "UNMEASURED: the revert did not LAND — 'git write-tree' still equals the tip's tree."
  restore_tree
  exit 2
fi

# --- step 3b: the revert must have restored the fix's OWN files ---------------
# A non-empty status is not enough: a revert that landed but left the fix's
# files half-reverted would measure a tree that is neither the tip nor the
# base.  Every file the fix touched (other than the test files step 4
# restores on purpose) must now equal its pre-fix content.
hdr "step 3b — the revert must have restored the fix's own files"
parent_sha="$(git rev-parse --verify --quiet "$sha_sha^" 2>/dev/null || true)"
if [ -z "$parent_sha" ]; then
  say "UNMEASURED: the fix '$SHA' has no parent commit to compare against."
  restore_tree
  exit 2
fi
is_test_file() {
  local p="$1" t
  for t in ${TEST_FILES[@]+"${TEST_FILES[@]}"}; do
    [ "$p" = "$t" ] && return 0
  done
  return 1
}
unrestored=""
while IFS= read -r f; do
  [ -n "$f" ] || continue
  if is_test_file "$f"; then continue; fi
  if ! git diff --quiet "$parent_sha" -- "$f" 2>/dev/null; then
    unrestored="$unrestored $f"
  fi
done <<EOF
$(git diff --name-only "$parent_sha" "$sha_sha" 2>/dev/null)
EOF
if [ -n "$unrestored" ]; then
  say "UNMEASURED: the revert did not restore the fix's own files to their pre-fix content:"
  for f in $unrestored; do say "    $f"; done
  say "  The base leg would measure a tree that is neither the tip nor the base."
  restore_tree
  exit 2
fi
say "every file the fix touched (other than the restored test files) equals its"
say "pre-fix content: the base leg really is 'the fix removed'."

# --- step 4: restore the test-side files --------------------------------------
hdr "step 4 — restore the test-side files so the new row still EXISTS"
echo "\$ git checkout $sha_sha -- ${TEST_FILES[*]}"
restore_out="$(git checkout "$sha_sha" -- ${TEST_FILES[@]+"${TEST_FILES[@]}"} 2>&1)"
restore_rc=$?
if [ -n "$restore_out" ]; then printf '%s\n' "$restore_out" | sed 's/^/  /'; fi
say "exit status: $restore_rc"
if [ "$restore_rc" -ne 0 ]; then
  say "UNMEASURED: the test-side files could not be restored from $sha_sha —"
  say "  the new row would not exist, so the base leg could not be RED."
  restore_tree
  exit 2
fi
missing=""
for f in ${TEST_FILES[@]+"${TEST_FILES[@]}"}; do
  if [ ! -e "$f" ]; then missing="$missing $f"; fi
done
if [ -n "$missing" ]; then
  say "UNMEASURED: these test-side files are not in the worktree after the restore:"
  for f in $missing; do say "    $f"; done
  restore_tree
  exit 2
fi
status_restored="$(git status --short 2>&1)"
say "status after the restore:"
if [ -n "$status_restored" ]; then printf '%s\n' "$status_restored" | sed 's/^/    /'; else say "    (EMPTY)"; fi
if [ -z "$status_restored" ]; then
  say "UNMEASURED: the restore emptied the status — the revert itself is gone,"
  say "  so the base leg would measure the tip, not the base."
  restore_tree
  exit 2
fi
tree_restored="$(git write-tree 2>&1)"
say "tree after the restore: $tree_restored"

# --- the runner ----------------------------------------------------------------
run_filter() {   # $1 = log path, $2 = leg label
  local log="$1" label="$2"
  local -a cmd=("$RUNNER" --no-results-cache)
  [ -n "$AREA" ] && cmd+=(--area "$AREA")
  cmd+=("$FILTER")
  echo "\$ ${cmd[*]}"
  "${cmd[@]}" >"$log" 2>&1
  local rc=$?
  cat "$log"
  return $rc
}

# Read the harness's own summary line.  "N passed, M failed" is the contract
# scripts/agent_check.sh reports and scripts/agent_check.sh's own merged
# summary uses; a leg whose output carries NO such line ran nothing.
leg_counts() {   # $1 = log path -> "<passed> <failed> <summaries>"
  awk '/^[0-9]+ passed, [0-9]+ failed/ { p += $1; f += $3; n++ }
       END { printf "%d %d %d\n", p, f, n }' "$1"
}
leg_zero_tests() {   # $1 = log path -> 0/1
  if grep -aq "matched 0 tests" "$1"; then echo 1; else echo 0; fi
}

# --- step 5: the BASE LEG (the fix reverted) must be RED ----------------------
hdr "step 5 — BASE LEG: the fix is REVERTED, the row must be RED"
base_rc=0
run_filter "$BASE_LOG" "base" || base_rc=$?
read -r b_pass b_fail b_n <<EOF
$(leg_counts "$BASE_LOG")
EOF
say "base leg: exit status $base_rc; summary lines $b_n; $b_pass passed, $b_fail failed"
if [ "$(leg_zero_tests "$BASE_LOG")" = "1" ]; then
  say "UNMEASURED: the filter matched ZERO tests on the base leg — the row does"
  say "  not exist there, so a RED here would be an artefact, not a verdict."
  restore_tree
  exit 2
fi
if [ "$b_n" -eq 0 ]; then
  say "UNMEASURED: the base leg produced NO summary line (the build or the run"
  say "  failed).  Nothing was measured."
  restore_tree
  exit 2
fi
if [ "$b_fail" -le 0 ]; then
  say "the base leg was NOT RED: the row passes without the fix."
  say "  The fail-without proof does NOT hold (this is a PROOF FAILURE, not an"
  say "  unmeasured leg): the filter ran $b_pass tests and none failed."
  restore_tree
  exit 1
fi

# --- step 6: restore the tree and run the TIP LEG (must be GREEN) --------------
hdr "step 6 — restore the tree, then the TIP LEG must be GREEN"
restore_tree
say "after 'git revert --quit; git reset --hard HEAD':"
say "  status: $(git status --short 2>&1 || true)"
say "  tree:   $(git rev-parse HEAD^{tree})"
tip_rc=0
run_filter "$TIP_LOG" "tip" || tip_rc=$?
read -r t_pass t_fail t_n <<EOF
$(leg_counts "$TIP_LOG")
EOF
say "tip leg: exit status $tip_rc; summary lines $t_n; $t_pass passed, $t_fail failed"
if [ "$(leg_zero_tests "$TIP_LOG")" = "1" ]; then
  say "UNMEASURED: the filter matched ZERO tests on the tip leg."
  restore_tree
  exit 2
fi
if [ "$t_n" -eq 0 ]; then
  say "UNMEASURED: the tip leg produced NO summary line (the build or the run failed)."
  restore_tree
  exit 2
fi

# --- the worktree must be EXACTLY as we found it ------------------------------
hdr "the worktree must be exactly as it was found"
status_final="$(git status --short 2>&1)"
tree_final="$(git rev-parse HEAD^{tree})"
say "status: ${status_final:-<EMPTY>}"
say "tree:   $tree_final"
say "tip tree it must equal: $tip_tree"
if [ -n "$status_final" ] || [ "$tree_final" != "$tip_tree" ]; then
  say "UNMEASURED: the worktree was NOT restored — the restore failed."
  restore_tree
  exit 2
fi

# --- step 7: the transcript ----------------------------------------------------
hdr "step 7 — the transcript"
say "tip tree:            $tip_tree"
say "base-leg tree:       $tree_restored"
say "base-leg status:     ${status_restored:-<EMPTY>}"
say "base leg:            RED ($b_fail failed of $((b_pass + b_fail)) ran)"
say "tip leg:             GREEN ($t_pass passed of $((t_pass + t_fail)) ran)"

if [ "$b_fail" -gt 0 ] && [ "$t_fail" -eq 0 ] && [ "$t_pass" -gt 0 ]; then
  say "THE FAIL-WITHOUT PROOF HELD: the row is RED with the fix reverted and GREEN with it."
  exit 0
fi
say "THE FAIL-WITHOUT PROOF DID NOT HOLD."
exit 1
