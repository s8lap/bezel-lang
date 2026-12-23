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
# THE DIRTY REFUSAL COMES FIRST.  It is a CORRECTNESS refusal (it protects
# the lane's uncommitted work), so it is the FIRST refusal the tool reports:
# before the argument errors, before the required-argument checks, before the
# repository checks and before the test-side-file checks.  A lane with
# uncommitted work must be told that its work is at risk, whatever else is
# wrong with the invocation.
# MEASURED (#10410): the banked tool reported the parse error first, so the
# correctness refusal never reached the caller.  MEASURED (#10411, rev-n131's
# table): the dirty check still sat AFTER 18 `die2` refusal sites, so 10 of
# the 13 reachable refusal paths reported their OWN error instead of the DIRTY
# refusal -- on the tip exactly as on the base.  The check is therefore MOVED
# to the first refusal path (#10411).
# The harm was BOUNDED -- the tool never mutates the tree before the dirty
# check, and the per-file manifest is byte-identical on every path, on both
# tools -- so this is a DIAGNOSTIC-ORDER defect, not a destruction defect.
# The two new options' "needs a value" arms stay DEFERRED (see
# DEFERRED_ARG_ERROR below), but no longer as a dirty-guard: they are deferred
# to keep the order the banked tool shipped.
#
# NOTHING IS AHEAD OF IT ANY MORE (#10599).  #10411 left four refusal paths
# that could still mask the DIRTY refusal: the tool's own self-copy preamble
# (it cannot find itself, mktemp failed, the copy failed) and the `--help`
# arm.  The preamble's three now ask the tree FIRST (the parent's failures
# call refuse_if_dirty before they report their own error), and the `--help`
# arm now sets DEFERRED_HELP, so the usage is printed AFTER the refusal
# instead of replacing it.  The refusal's text, its exit code and the whole
# CLEAN path are unchanged: MEASURED, 20 invocations on a clean tree are
# byte-identical to the banked tool's, and the 5 that differ are the 5 this
# issue names, all on a DIRTY tree.
#
# THE RANGE FORM.  A stack of two or more commits is reverted as a RANGE,
# not one commit at a time: `git revert -n --no-edit <base>..<tip>`.  That is
# the method docs/ops/review-contract.md check 2 prescribes, and it is the
# method the reviewer of the #10687 stack used by hand when this tool could
# not measure that stack (MEASURED: the tool reverts exactly ONE commit, so
# reverting the fix of a `fix` + `fix-forward` stack whose fix-forward
# MODIFIES the file the fix CREATED is a modify/delete conflict -- the tool
# exits 2 (UNMEASURED), correctly, but the reviewer is left with NO
# fail-without evidence from the tool).
#
# WHY A RANGE IS A DIFFERENT MEASUREMENT, NOT JUST A DIFFERENT SPELLING.
# Reverting a range is not "revert each commit in turn": the range revert
# runs the reverts in one sequencer pass, so a commit that CREATED a file
# and a LATER commit that MODIFIED it are undone TOGETHER and the file
# disappears cleanly.  Reverting them one at a time, newest first, would
# delete the file and then fail to modify it.
#
# THE BASE IS DERIVED IN BOTH FORMS -- FROM WHAT THE INVOCATION NAMES.
# The single-commit form certifies ONE thing about the base: --expect-base
# must be the fix's own parent (`git rev-parse <sha>^`), so the base leg
# measures "the tip minus the fix" and the base is DERIVED, not chosen --
# MEASURED (rev-n123), the shipped tool accepted an ancestor thousands of
# commits old and still exited 0.  The range form derives its base the SAME
# way, from the RANGE it is given: the base is the range's own LEFT END, the
# commit the range SITS ON, and the tree the base leg measures.  So a base
# that DIFFERS from the range's left end is REFUSED, exactly as a base that
# differs from the fix's parent is refused: the caller cannot name one base
# and measure another.
#
# BUT IN THE RANGE FORM THE BASE AND THE EXTENT SLIDE TOGETHER, and that is
# the hole this tool closes.  The caller names the RANGE, and the base is
# that range's left end: a caller who names an ANCESTOR as the left end
# also WIDENS the range, and the widened range is then measured -- and
# CERTIFIED.  MEASURED (rev-n131, the ancestor leg): on a stack whose real
# base is B, the invocation "base=A, range=A..C2, --expect-base=A" (A an
# ancestor of B) exited 0 with 'THE FAIL-WITHOUT PROOF HELD' -- a proof
# about A's tree, which the lane's REAL base B refuses (exit 1).  The tool
# CANNOT tell the two apart by itself: in the honest case the range's first
# commit is the lane's first reviewed commit, and in the ancestor case it is
# an unreviewed commit the caller pulled in, and the repository does not say
# which is which.  (The obvious check does NOT close it: "the range's left
# end is the parent of the range's FIRST commit" HOLDS in the ancestor case
# too, because the ancestor's own child is the range's first commit.
# MEASURED: with that check added, the ancestor leg still exited 0 with the
# proof HELD.)
#
# SO THE CALLER NAMES THE LANE'S FIRST REVIEWED COMMIT:
# --expect-first-reviewed-commit.  The tool then checks the rule
# docs/ops/review-contract.md check 12 states -- the range's LEFT endpoint
# is the FIRST reviewed commit's PARENT -- and REFUSES a range whose left
# end is not that parent.  The reviewer's own procedure already names that
# commit (the `-m 1` list form of the range revert), so the claim costs the
# caller nothing.  WITHOUT the claim the tool still MEASURES the range (the
# base leg, the tip leg and the transcript are unchanged) but it does not
# CERTIFY a proof about a range whose extent the caller chose: every other
# outcome of the range form is already fail-closed (exit 1: the proof did
# not hold; exit 2: UNMEASURED), and only the certification needs the
# claim.
#
# EVERY FAIL-CLOSED GUARD SURVIVES THE RANGE FORM, and each one is
# GENERALIZED to the range rather than weakened:
#   * the status must be NON-EMPTY;
#   * `git write-tree` must NOT equal the tip's tree;
#   * the revert must NOT have errored (the range revert can CONFLICT, and
#     a conflict is UNMEASURED, never a pass);
#   * the revert must have restored the RANGE's own files -- EVERY file ANY
#     commit in the range touched -- to their state at the BASE.  A file
#     one commit of the range CREATED and a later commit MODIFIED must end
#     up as the base has it (absent at the base => absent after the
#     revert), NOT left deleted and NOT left modified;
#   * the test-side files must be restorable from the range's TIP, and the
#     filter must match zero tests -> UNMEASURED.
# A RANGE THAT DOES NOT MEASURE IS NOT AN ACCEPTANCE: the exit codes are
# unchanged (0 = the proof held, 1 = it did not, 2 = UNMEASURED, 3 =
# MISCLAIMED), so a range that cannot be measured exits 2, like every other
# unmeasured leg.
#
# USAGE.
#   scripts/fail_without.sh <base> <sha> <filter> --expect-base <ref>
#                          --expect-failing-row <row> [--area <group>]
#                          [--test-files <path>]...
#                          [--expect-first-reviewed-commit <ref>]
#
#   <sha> is EITHER a single commit OR a RANGE "<base>..<tip>".
#
#   <base>        the ref the lane's branch is based on.  It must resolve to
#                 the SAME commit as --expect-base, and that commit must be
#                 the fix's own parent (see --expect-base).
#   <sha>         the FIX commit to revert for the base leg.  It must be in
#                 this tree (an ancestor of HEAD).
#   <filter>      the gtest filter (a suite-or-name SUBSTRING, the same
#                 thing scripts/agent_check.sh takes) to run on both legs.
#   --expect-base the base the lane EXPECTS: the commit the fix's stack sits
#                 on.  This tool measures ONE commit — it reverts exactly
#                 <sha> — so the base it can certify is that commit's own
#                 parent (`git rev-parse <sha>^`), and it REFUSES any other
#                 base: a base that is merely AN ancestor is not the base,
#                 and a proof measured against one is not this proof.
#                 (MEASURED: #10404's hole 3 — the shipped tool accepted an
#                 ancestor thousands of commits old and still exited 0.)
#   --expect-failing-row
#                 the row the lane EXPECTS to go RED when the fix is
#                 reverted: its gtest name, QUALIFIED as `Suite.test_name`.
#                 The BARE form (`test_name`) is REFUSED: it matches a row of
#                 that name in ANY suite, so a proof could be certified
#                 against a row in another suite.  (MEASURED: #10410 — the
#                 banked tool's bare form exited 0 with the lane's own row
#                 GREEN without the fix.)  The tool also REFUSES a run whose
#                 base leg was red because of some OTHER row: a filter broad
#                 enough to cover a row the fix REPAIRS lets a base-green new
#                 row through.  (MEASURED: #10404's hole 2 — the shipped
#                 tool exited 0 on exactly that input.)
#   --area        the test area group, passed straight to agent_check.sh.
#   --test-files  a test-side file that must SURVIVE the revert, restored
#                 from <sha> after the revert so the new row still EXISTS.
#                 REPEATABLE, and REQUIRED: this script fails closed when
#                 the list is empty.  Paths are relative to the REPO ROOT.
#                 (See THE TEST-FILE QUESTION below.)
#   --expect-first-reviewed-commit
#                 the lane's FIRST REVIEWED COMMIT of the stack, named
#                 explicitly.  REQUIRED to CERTIFY a proof about a RANGE of
#                 more than one commit, and REFUSED when the range's LEFT
#                 end is not that commit's PARENT -- the rule
#                 docs/ops/review-contract.md check 12 states.  MEASURED
#                 (rev-n131): without it, a range whose left end is an
#                 ANCESTOR of the lane's real base was accepted and
#                 CERTIFIED ('THE FAIL-WITHOUT PROOF HELD', exit 0), while
#                 the lane's real base refuses the same proof (exit 1).
#                 The range form is the only form that needs it: a range of
#                 ONE commit derives its own base (that commit's parent),
#                 and the single-commit form derives its base from the fix.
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
#      bad arguments — including an expected row that is not QUALIFIED as
#      `Suite.test_name` — the revert did not land, the revert errored, the
#      filter matched zero tests, the run produced no summary, a SECTION of
#      the run produced no summary, the restore failed).  An UNMEASURED leg is
#      NOT a pass and NOT a failure: it is no evidence.
#   3  MISCLAIMED: the invocation's CLAIM does not hold — the base is not the
#      fix's parent, or the expected failing row did not fail on the base
#      leg.  This is NEITHER 1 (a leg was measured and the proof is false)
#      NOR 2 (nothing could be measured): the tool measured, and what it
#      measured CONTRADICTS the claim.  It is a code of its own so that it
#      cannot be read as any of the three above.
#
# A LEG'S VERDICT IS ITS EXIT STATUS AND ITS ROWS, NEVER ONE OF THEM ALONE.
#   RED   = the run exited non-zero AND a row failed.
#   GREEN = the run exited 0 AND no row failed AND a row passed.
# A run that ends non-zero is not a green tip, whatever its rows say, and a
# run that ends 0 with a failing row is not a red base leg: a leg that is
# neither is a PROOF FAILURE (exit 1), and the transcript says which signal
# disagreed.  #11134's follow-up found the hole this closes: the tool read
# the counts and ignored the exit status, so it CERTIFIED a proof whose tip
# run had exited 1.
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
# ONE FILTER CAN MATCH IN SEVERAL BINARIES, so a leg's log carries SEVERAL
# summaries -- one per binary, each at the end of that binary's own section
# (agent_check.sh prints a "-- <binary>: N matching test(s) --" marker before
# each one).  The counts are the SUM over those sections, and a NESTED run's
# summary (a test that runs the test binary again as a CHILD) is not one of
# them.  Reading only the LAST summary of the log read only the LAST
# binary's rows: a green binary that runs after a red one hid the red one,
# and the tool refused a good proof; a binary that fails on BOTH legs hid
# the tip leg's own failure, and the tool certified a proof that is not
# there.
#
# WHY IT RE-EXECS ITSELF FROM A COPY.  The base leg REWRITES THE WORKING
# TREE, and this script LIVES IN the working tree: bash reads a script file
# lazily, so a file that changes under a running shell corrupts it.  A fix
# that touches `scripts/fail_without.sh` would rewrite this very file
# mid-run.  So the first thing the script does is copy itself out of the tree
# and exec the copy.

set -uo pipefail

PROG="fail_without"

# --- small helpers ------------------------------------------------------------
# They are defined BEFORE the self-copy preamble, because the preamble CALLS
# them: bash reads a script file LAZILY, so a function defined further down
# would not exist yet when the preamble runs.
say()  { printf '%s: %s\n' "$PROG" "$*"; }
hdr()  { printf '\n== %s: %s ==\n' "$PROG" "$*"; }
die2() { printf '%s: UNMEASURED: %s\n' "$PROG" "$*" >&2; exit 2; }
die3() { printf '%s: MISCLAIMED: %s\n' "$PROG" "$*" >&2; exit 3; }

usage() {
  cat >&2 <<EOF
usage: scripts/fail_without.sh <base> <sha> <filter> --expect-base <ref>
                               --expect-failing-row <row> [--area <group>]
                               [--test-files <path>]...
                               [--expect-first-reviewed-commit <ref>]

  <base>        the base ref the lane's branch is based on.  It must resolve
                to the SAME commit as --expect-base (and, for a RANGE, to
                the range's LEFT end).
  <sha>         the fix commit to revert for the base leg, OR a RANGE
                "<base>..<tip>" to revert a stack of two or more commits
                as a range: "git revert -n --no-edit <base>..<tip>", the
                method docs/ops/review-contract.md check 2 prescribes for a
                stack.  A range's LEFT end must be the SAME commit as
                <base> and --expect-base: the base leg then measures the
                tree the RANGE sits on.
  <filter>      the gtest filter (suite-or-name substring) to run on both legs.
  --expect-base the base the lane EXPECTS: it must be the fix's own parent
                (the range's LEFT end, for a RANGE).
  --expect-failing-row
                the row the lane EXPECTS to go RED on the base leg.  It must
                be QUALIFIED as 'Suite.test_name': the bare form matches a row
                of that name in ANY suite, so it is REFUSED (exit 2).
  --area        the test area group, passed to scripts/agent_check.sh.
  --test-files  a test-side file that must survive the revert.  Repeatable
                and REQUIRED (the script fails closed when it is empty).
                Paths are relative to the repo root.
  --expect-first-reviewed-commit
                the lane's FIRST REVIEWED COMMIT of the stack.  It is
                REQUIRED to CERTIFY a proof about a RANGE of more than one
                commit: the range's LEFT end must be that commit's PARENT,
                which is the rule docs/ops/review-contract.md check 12
                states.  Without it the range form still measures both legs
                and prints the transcript, but it refuses to certify a
                proof about a range whose EXTENT the caller chose (a range
                whose left end is an ancestor of the lane's real base would
                otherwise be measured -- and certified -- against a tree
                the lane never started from).

exit 0 = the proof held; 1 = the proof did not hold; 2 = UNMEASURED;
3 = MISCLAIMED (the invocation's claim contradicts what was measured).
EOF
}

# --- the DIRTY-TREE refusal, in ONE implementation ---------------------------
# The refusal is reported from TWO sites -- the child's own check, and the
# PARENT's three self-copy failures -- so its TEXT and its ORDER live in ONE
# place, here.  (#10599: the parent's three failures used to report their own
# error INSTEAD of this refusal, because the parent runs before the child
# that holds the check exists.)
#
# THE REPO ROOT IS RESOLVED QUIETLY HERE.  The loud resolution (and its "not
# inside a git worktree" refusal) stays where it was, further down, so a
# CLEAN-tree invocation reports exactly what it reported before: there is no
# behaviour flip on the clean path.  When there is no worktree there is no
# dirty tree, so nothing is masked.
#
# THE USAGE IS PRINTED AFTER THE REFUSAL, when the caller asked for it: the
# `--help` arm sets DEFERRED_HELP (see the parse loop), and a caller that asks
# for the usage gets it -- AFTER the refusal that tells it its work is at
# risk, never instead of it.
dirty_status() {
  # -> the repo root's `git status --short`, or nothing when there is no
  # worktree at all.  QUIET: the loud resolution is further down.
  local root
  root="$(git rev-parse --show-toplevel 2>/dev/null || true)"
  [ -n "$root" ] || return 0
  ( cd "$root" 2>/dev/null && git status --short 2>&1 )
}

refuse_if_dirty() {
  # The DIRTY-TREE refusal.  It is a CORRECTNESS refusal (step 6 of the proof
  # runs 'git reset --hard HEAD', which would DESTROY the lane's uncommitted
  # work), so it is the FIRST refusal this tool reports.
  local status
  # FAIL-CLOSED: a `git status` that itself FAILS (bad config, corrupt index)
  # prints its error text, and that non-empty text counts as DIRTY below.  The
  # exit code is deliberately ignored: only an EMPTY status proves a clean tree.
  status="$(dirty_status)" || true
  [ -n "$status" ] || return 0
  say "REFUSING to run: the working tree is DIRTY."
  say "  Step 6 of the proof runs 'git reset --hard HEAD', which would DESTROY"
  say "  the uncommitted work listed below.  Commit it (or move it aside) first."
  printf '%s\n' "$status" | sed 's/^/    /' >&2
  # The usage, when the caller asked for it -- AFTER the refusal (#10599).
  [ -n "$DEFERRED_HELP" ] && usage
  exit 2
}

# --- argument parsing ---------------------------------------------------------
# The parse loop RECORDS the first refusal it meets instead of MAKING it, for
# TWO reasons:
#
#   * the DIRTY-TREE refusal has to come FIRST (#10411), and the parse loop
#     used to run BELOW it -- so a refusal made here masked it;
#   * the `--help` arm has to be KNOWN before the DIRTY check runs, so that
#     the usage can be printed AFTER the refusal (#10599).  A pre-scan of "$@"
#     cannot do that: it cannot tell an OPTION from an option's VALUE, so
#     `--expect-failing-row --help` would be misread as a help request.  The
#     parse loop KNOWS the arity of every option, so the parse loop is what
#     answers the question -- which is why it runs BEFORE the dirty check and
#     reports its own refusal afterwards.
#
# THE ORDER IS UNCHANGED: the recorded refusal is reported exactly where the
# parse loop used to make it -- before the required-argument checks and before
# the repository checks -- and the two NEW options' parse errors stay DEFERRED
# (see DEFERRED_ARG_ERROR below).
BASE=""; SHA=""; FILTER=""; AREA=""
EXPECT_BASE=""; EXPECT_ROW=""
EXPECT_FIRST_REVIEWED=""
TEST_FILES=()
positional=0
# ORIG_ARGS is the invocation's arguments as they arrived.  The parse loop
# SHIFTS them, and the PARENT re-execs the copy with them -- so they are
# captured HERE, before the loop touches them.  (Without this the parent
# would hand the copy the arguments the loop had already consumed.)
ORIG_ARGS=("$@")
# DEFERRED_ARG_ERROR holds the FIRST argument error the two NEW options
# (#10404's) ran into.  It is NOT reported here: it is reported after the
# required-argument checks and after the repository checks, so an invocation
# that is wrong in SEVERAL ways reports the other problem first.  MEASURED
# (#10410): the banked tool reported the parse error before the dirty-tree
# refusal, so a lane with uncommitted work and a typo in a new option never
# saw the refusal that protects its work.  That is now impossible for a
# different reason: the dirty-tree refusal is the FIRST refusal this tool
# reports (#10411), so a dirty tree never reaches the recorded errors at all.
#
# The SHIPPED options' parse errors are NOT deferred: they are argument
# errors about arguments this tool has always taken, and the shipped order
# (parse errors first) is unchanged.  Only the two options #10404 added are
# deferred, which is exactly the scope #10410 asks for.
DEFERRED_ARG_ERROR=""
# DEFERRED_HELP is set when the caller asked for the usage (`-h` / `--help`).
# It is EMPTY when it was not asked for -- NOT "0": `[ -n "0" ]` is TRUE in
# bash ("0" is a non-empty string), so a "0" here would take the help arm on
# every invocation.  The usage is printed AFTER the DIRTY-TREE refusal, never
# instead of it.
DEFERRED_HELP=""
# PARSE_REFUSAL is the refusal the parse loop met, if any; it is reported
# after the dirty check.  PARSE_REFUSAL_USAGE is 1 when that refusal prints
# the usage FIRST (the unknown-option arm does; the others do not).
PARSE_REFUSAL=""
PARSE_REFUSAL_USAGE=0

# --- the RANGE form ------------------------------------------------------------
# <sha> may name a RANGE ("<base>..<tip>") instead of a single commit, so a
# stack of two or more commits is reverted in ONE sequencer pass:
#
#     git revert -n --no-edit <base>..<tip>
#
# which is the method docs/ops/review-contract.md check 2 prescribes for a
# stack.  MEASURED (the #10687 stack 1e4d4100e + 6a82409d1): reverting the
# two commits ONE AT A TIME is a modify/delete conflict -- the first commit
# CREATES the test file and the second MODIFIES it -- so the single-commit
# form of this tool could not measure that stack at all and said so (exit 2,
# UNMEASURED).  The range form measures it.
#
# The split happens INSIDE the parse loop, so a MALFORMED range is refused by
# the parse loop's own machinery -- which reports AFTER the dirty-tree
# refusal, like every other argument error (#10411, #10599).
#
# A git range is "<left>..<right>".  git also accepts the three-dot
# "<left>...<right>" (the SYMMETRIC DIFFERENCE) and the one-dot forms
# "<left>." / ".<right>", none of which this tool measures: all three are
# REFUSED rather than guessed at, because a tool that cannot measure
# something must not report it as a pass.
#
# IS_RANGE is 1 when the <sha> argument named a range and 0 otherwise.  EVERY
# range-only decision below is guarded by it, so a one-commit run is
# byte-for-byte unchanged.
IS_RANGE=0
RANGE_START=""
RANGE_TIP=""
split_range() {   # $1 = the <sha> argument -> 0 ok, 1 malformed
  local arg="$1"
  case "$arg" in
    *...*) return 1 ;;
    *..*)
      RANGE_START="${arg%%..*}"
      RANGE_TIP="${arg#*..}"
      case "$RANGE_START" in *..*) return 1 ;; esac
      case "$RANGE_TIP" in *..*) return 1 ;; esac
      [ -n "$RANGE_START" ] || return 1
      [ -n "$RANGE_TIP" ] || return 1
      IS_RANGE=1
      return 0
      ;;
  esac
  return 0
}

while [ $# -gt 0 ]; do
  case "$1" in
    --area)
      [ $# -ge 2 ] || { PARSE_REFUSAL="--area needs a value"; break; }
      AREA="$2"; shift 2 ;;
    --area=*)
      AREA="${1#--area=}"; shift ;;
    --expect-base)
      if [ $# -lt 2 ]; then
        DEFERRED_ARG_ERROR="--expect-base needs a value"; break
      fi
      EXPECT_BASE="$2"; shift 2 ;;
    --expect-base=*)
      EXPECT_BASE="${1#--expect-base=}"; shift ;;
    --expect-failing-row)
      if [ $# -lt 2 ]; then
        DEFERRED_ARG_ERROR="--expect-failing-row needs a value"; break
      fi
      EXPECT_ROW="$2"; shift 2 ;;
    --expect-failing-row=*)
      EXPECT_ROW="${1#--expect-failing-row=}"; shift ;;
    --expect-first-reviewed-commit)
      if [ $# -lt 2 ]; then
        DEFERRED_ARG_ERROR="--expect-first-reviewed-commit needs a value"; break
      fi
      EXPECT_FIRST_REVIEWED="$2"; shift 2 ;;
    --expect-first-reviewed-commit=*)
      EXPECT_FIRST_REVIEWED="${1#--expect-first-reviewed-commit=}"; shift ;;
    --test-files)
      [ $# -ge 2 ] || { PARSE_REFUSAL="--test-files needs a value"; break; }
      TEST_FILES+=("$2"); shift 2 ;;
    --test-files=*)
      TEST_FILES+=("${1#--test-files=}"); shift ;;
    -h|--help)
      DEFERRED_HELP=1; break ;;
    -*)
      PARSE_REFUSAL="unknown option '$1'"; PARSE_REFUSAL_USAGE=1; break ;;
    *)
      case "$positional" in
        0) BASE="$1" ;;
        1) SHA="$1"
           if ! split_range "$1"; then
             PARSE_REFUSAL="the sha '$1' is not a range this tool can measure: a range is written '<base>..<tip>' (the two-dot form only -- the three-dot symmetric difference and the one-dot forms are not measured)"
             PARSE_REFUSAL_USAGE=1
             break
           fi
           ;;
        2) FILTER="$1" ;;
        *) PARSE_REFUSAL="too many positional arguments ('$1'); the order is <base> <sha> <filter>"; break ;;
      esac
      positional=$((positional + 1)); shift ;;
  esac
done

# --- re-exec from a private copy OUTSIDE the tree ---------------------------
# See the note above.  The copy lives in $TMPDIR (never in the repo), and the
# child removes it on exit.
#
# THE PARENT'S THREE FAILURES ASK THE TREE FIRST (#10599).  The parent runs
# BEFORE the child that holds the DIRTY check exists, so it used to report
# "cannot find my own script", "mktemp failed" or "copy failed" INSTEAD of the
# DIRTY refusal: those three were the only refusal paths left that could
# still mask it.  Each of them now asks whether the tree is DIRTY first, so
# the CORRECTNESS refusal is what the caller is told -- exactly as on the 13
# argument paths (#10411).  On a CLEAN tree nothing changes: the parent's own
# error is still what the caller is told, with the same text and exit code.
if [ "${BEZEL_FAIL_WITHOUT_SELF:-0}" != "1" ]; then
  self="$0"
  case "$self" in /*) ;; *) self="$PWD/$self" ;; esac
  # The parent's EXIT trap, armed BEFORE the copy: it removes the copy if the
  # parent exits without exec'ing it.  It does NOT fire on the exec (an exec
  # replaces the process, so the trap goes with it -- MEASURED), and the child
  # arms its own trap for the copy.
  trap 'rc=$?; [ -n "${copy:-}" ] && rm -f -- "$copy"; exit $rc' EXIT
  if [ ! -f "$self" ]; then
    refuse_if_dirty
    echo "$PROG: cannot find my own script at '$self'" >&2
    exit 2
  fi
  # mktemp's and cp's OWN diagnostics are CAPTURED, not printed straight to the
  # terminal: the DIRTY refusal has to be the FIRST thing the caller reads, so
  # an unrelated "mktemp: failed to create file ..." may not sit above it.  On
  # a CLEAN tree the captured text is printed exactly where it was printed
  # before -- the same bytes, in the same order.
  mktemp_out="$(mktemp "${TMPDIR:-/var/tmp}/fail_without.XXXXXXXX" 2>&1)" || {
    mktemp_msg="$mktemp_out"
    refuse_if_dirty
    [ -n "$mktemp_msg" ] && printf '%s\n' "$mktemp_msg" >&2
    echo "$PROG: mktemp failed" >&2; exit 2; }
  copy="$mktemp_out"
  cp_out="$(cp -- "$self" "$copy" 2>&1)" || {
    rm -f -- "$copy"
    cp_msg="$cp_out"
    refuse_if_dirty
    [ -n "$cp_msg" ] && printf '%s\n' "$cp_msg" >&2
    echo "$PROG: copy failed" >&2; exit 2; }
  export BEZEL_FAIL_WITHOUT_SELF=1
  export BEZEL_FAIL_WITHOUT_COPY="$copy"
  exec bash "$copy" ${ORIG_ARGS[@]+"${ORIG_ARGS[@]}"}
fi

# The EXIT trap, armed BEFORE the first refusal.
#
# This script copies itself out of the tree and re-execs the copy (see the
# note above), and the copy is removed by the EXIT trap.  The trap used to
# be installed AFTER the argument checks, so every early refusal left a
# 20 KB copy of the tool in $TMPDIR (MEASURED: #10404).  This one-line trap
# covers those early exits; the fuller `cleanup` trap further down REPLACES
# it (bash keeps one trap per signal) and takes over the tree restore and
# the workdir.  `exit $rc` keeps the status the script was exiting with, so
# arming the trap cannot change any exit code.
trap 'rc=$?; [ -n "${BEZEL_FAIL_WITHOUT_COPY:-}" ] && rm -f -- "$BEZEL_FAIL_WITHOUT_COPY"; exit $rc' EXIT

# --- the DIRTY-TREE refusal comes FIRST --------------------------------------
# It is a CORRECTNESS refusal: step 6 of the proof runs 'git reset --hard
# HEAD', which would DESTROY the lane's uncommitted work.  So it is the FIRST
# refusal this tool reports -- before the argument errors, before the
# required-argument checks, before the repository checks and before the
# test-side-file checks -- so that a lane with uncommitted work is ALWAYS told
# that its work is at risk, whatever else is wrong with the invocation.
#
# MEASURED (#10411): on the banked tool the dirty check sat AFTER 18 `die2`
# refusal sites, so 10 of the 13 reachable refusal paths reported their OWN
# error instead of the DIRTY refusal.  The harm was BOUNDED -- the tool never
# mutates the tree before the dirty check, and the per-file manifest is
# byte-identical on every path -- so this is a DIAGNOSTIC-ORDER defect, not a
# destruction defect; but a lane with uncommitted work must not be told about
# an argument it can fix while the refusal that protects its work goes
# unreported.
#
# THE REPO ROOT IS RESOLVED QUIETLY HERE.  The loud resolution (and its "not
# inside a git worktree" refusal) stays where it was, further down, so a
# CLEAN-tree invocation reports exactly what it reported before: there is no
# behaviour flip on the clean path.  When there is no worktree there is no
# dirty tree, so nothing is masked.
#
# NOTHING IS AHEAD OF IT ANY MORE (#10599).  #10411 left four paths that could
# still mask the refusal -- the tool's own self-copy preamble (it cannot find
# itself, mktemp failed, the copy failed) and the `--help` arm.  The preamble's
# three now ask the tree FIRST (see the preamble above), and the `--help` arm
# now sets DEFERRED_HELP and lets the usage be printed AFTER this refusal, so
# a caller that asks for the usage gets it -- after the refusal, never instead
# of it.  The refusal itself, its text and its exit code are unchanged.
refuse_if_dirty
# (end of the DIRTY-TREE refusal)

# --- the refusal the parse loop RECORDED -------------------------------------
# Reported HERE, and not in the parse loop: the DIRTY-TREE refusal is the
# FIRST refusal this tool reports (#10411), so the recorded refusal is the
# SECOND.  It is reported in the ORDER the parse loop used to make it -- before
# the required-argument checks and before the repository checks -- so a CLEAN
# tree reports exactly what it reported before.
if [ -n "$PARSE_REFUSAL" ]; then
  [ "$PARSE_REFUSAL_USAGE" = "1" ] && usage
  die2 "$PARSE_REFUSAL"
fi
# The usage, when the caller asked for it.  On a CLEAN tree this is where the
# `--help` arm has always printed it, with the same exit code (2).
if [ -n "$DEFERRED_HELP" ]; then
  usage; exit 2
fi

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
# The range's endpoints.  sha_sha is the range's RIGHT end (the tip) in the
# range form, so the single-commit code paths that name "the fix" still name
# the commit the base leg is measured against.
range_start_sha=""
range_tip_sha=""
if [ "$IS_RANGE" = "1" ]; then
  range_start_sha="$(git rev-parse --verify --quiet "$RANGE_START^{commit}")" \
    || die2 "cannot resolve the range's LEFT end '$RANGE_START' to a commit"
  range_tip_sha="$(git rev-parse --verify --quiet "$RANGE_TIP^{commit}")" \
    || die2 "cannot resolve the range's RIGHT end '$RANGE_TIP' to a commit"
  sha_sha="$range_tip_sha"
else
  sha_sha="$(git rev-parse --verify --quiet "$SHA^{commit}")" \
    || die2 "cannot resolve sha '$SHA' to a commit"
fi

git merge-base --is-ancestor "$base_sha" "$sha_sha" \
  || die2 "base '$BASE' ($base_sha) is not an ancestor of the fix '$SHA' ($sha_sha): the fail-without leg would be measured against a tree the lane did not start from"
git merge-base --is-ancestor "$sha_sha" HEAD \
  || die2 "the fix '$SHA' ($sha_sha) is not in this tree (HEAD is $(git rev-parse HEAD)): there is nothing to revert"

# The range must name at least one commit.  An EMPTY range is refused here,
# before the tree is touched.
#
# THE RANGE'S LEFT END IS NOT CHECKED AGAINST THE BASE HERE, because in the
# range form the base IS the range's left end: the two names must agree (the
# base guard below), and a range whose left end is an ANCESTOR of the lane's
# real base is INDISTINGUISHABLE from an honest one by anything the
# repository says -- the caller names the range, and the base slides with it
# (MEASURED, rev-n131: the ancestor leg was accepted and CERTIFIED).  The
# hole is closed where it CAN be closed: at the claim check below, which
# takes the lane's FIRST REVIEWED COMMIT and checks the range's left end
# against its parent.
range_count=0
if [ "$IS_RANGE" = "1" ]; then
  range_count="$(git rev-list --count "$range_start_sha..$range_tip_sha" 2>/dev/null || echo 0)"
  if [ "$range_count" -eq 0 ]; then
    die2 "the range '$SHA' names NO commits ($range_start_sha..$range_tip_sha is empty): there is nothing to revert, so the base leg could not be measured"
  fi
fi

# --- the test-side files must be real ------------------------------------------
# Checked BEFORE the tree is touched, so a typo costs nothing.  A path that
# is not tracked, or that the fix commit does not contain, could not be
# restored in step 4 — the new row would simply not exist and the base leg
# would be measuring nothing.
#
# In the RANGE form the file must be present in the RANGE'S TIP: step 4
# restores it from there, and that is the revision the base leg must run
# against (a file one commit of the range CREATED and a later commit MODIFIED
# is present in the tip, and restoring it from any earlier commit of the
# range would restore a version the tip never had).
RESTORE_SRC="$sha_sha"
RESTORE_SRC_WHO="the fix commit $sha_sha"
if [ "$IS_RANGE" = "1" ]; then
  RESTORE_SRC="$range_tip_sha"
  RESTORE_SRC_WHO="the range's tip $range_tip_sha"
fi
for f in ${TEST_FILES[@]+"${TEST_FILES[@]}"}; do
  git ls-files --error-unmatch -- "$f" >/dev/null 2>&1 \
    || die2 "the test-side file '$f' is not tracked in this tree"
  if [ -z "$(git ls-tree --name-only "$RESTORE_SRC" -- "$f" 2>/dev/null)" ]; then
    die2 "the test-side file '$f' is not present in $RESTORE_SRC_WHO, so step 4 could not restore it"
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

# --- the DEFERRED argument errors ---------------------------------------------
# Reported HERE, and not in the parse loop, to keep the ORDER the banked tool
# shipped: the two NEW options (#10404's) parse errors come after the
# required-argument checks and after the repository checks, so an invocation
# that is wrong in SEVERAL ways reports the other problem first.
#
# They are NOT deferred to protect the dirty-tree refusal any more: that
# refusal is now the FIRST refusal this tool reports (#10411), so a dirty tree
# reaches it before the recorded parse errors are reported.  The deferral is
# KEPT because it is the shipped order, and dropping it would flip that order
# for a clean tree.
#
# The refusal here is the same exit code (2) and the same stream (stderr) as
# the banked tool's, and its text is unchanged.
if [ -n "$DEFERRED_ARG_ERROR" ]; then
  die2 "$DEFERRED_ARG_ERROR"
fi

# --- the CLAIMS the invocation makes -----------------------------------------
# These are checked AFTER the dirty-tree refusal above, and never before it: a
# dirty tree is a CORRECTNESS refusal (step 6 runs 'git reset --hard HEAD'),
# and an argument check that ran first would hide it.
#
# THE BASE MUST BE THE FIX'S OWN PARENT.  This tool reverts exactly ONE
# commit, so the tree the base leg measures is "the tip minus that commit",
# and the only commit that tree can be checked against is that commit's own
# parent.  A base that is merely AN ancestor is not the base (docs/ops/
# lane-contract.md item 7), and a proof measured against one is not this
# proof: MEASURED (rev-n123 on the banked tool), the shipped tool accepted an
# ancestor thousands of commits old and still exited 0.  The base is therefore
# CHECKED, not merely recorded.
[ -n "$EXPECT_BASE" ] || {
  usage
  if [ "$IS_RANGE" = "1" ]; then
    die3 "--expect-base is REQUIRED: the tool must know which base the lane claims.  This tool measures a RANGE, so the base it can certify is the range's LEFT end -- the commit the range sits on, and the tree the base leg measures; --expect-base must name that SAME commit.  (A range's left end that is merely AN ancestor of the lane's real base is NOT caught by that agreement alone: the caller names the range, and the base slides with it.  Name the lane's FIRST REVIEWED COMMIT with --expect-first-reviewed-commit and the tool checks the range's left end against that commit's parent.  MEASURED: rev-n131 -- the ancestor leg exited 0 and CERTIFIED the proof, while the lane's real base refused the same proof with exit 1.)"
  fi
  die3 "--expect-base is REQUIRED: the tool must know which base the lane claims.  This tool measures ONE commit, so the base it can certify is that commit's own parent (git rev-parse <sha>^); a base that is merely AN ancestor is not the base.  (MEASURED: #10404's hole 3 -- the shipped tool accepted an ancestor thousands of commits old and exited 0.)"
}
[ -n "$EXPECT_ROW" ] || {
  usage
  die3 "--expect-failing-row is REQUIRED: the tool must know WHICH row the lane expects to go RED without the fix.  A filter broad enough to cover a row the fix REPAIRS lets a base-green new row through.  (MEASURED: #10404's hole 2 -- the shipped tool exited 0 on exactly that input.)"
}
# THE EXPECTED ROW MUST BE QUALIFIED.  The harness prints a failing row as
# "[ FAIL ] Suite.test_name" (tests/test_main.cpp), so the qualified form is
# the whole thing the harness printed.  The BARE form ("test_name") matched a
# row of that name in ANY suite, so a lane could name a bare row that exists
# in another suite and be certified on that other row's redness while its OWN
# row stayed green without the fix.  MEASURED (#10410): the banked tool's bare
# form exited 0 on exactly that input.  The bare form is therefore REFUSED
# here, before any leg runs, so nothing is measured on an ambiguous claim.
case "$EXPECT_ROW" in
  *.*) ;;
  *) die2 "--expect-failing-row '$EXPECT_ROW' must be QUALIFIED as 'Suite.test_name': the bare form matches a row of that name in ANY suite, so the proof could be certified against a row in another suite.  (MEASURED: #10410 -- the banked tool's bare form exited 0 with the lane's own row green without the fix.)" ;;
esac
expect_base_sha="$(git rev-parse --verify --quiet "$EXPECT_BASE^{commit}" 2>/dev/null || true)"
if [ -z "$expect_base_sha" ]; then
  die3 "cannot resolve --expect-base '$EXPECT_BASE' to a commit, so the claim it makes cannot be checked"
fi
# THE BASE THE BASE LEG IS CHECKED AGAINST.  In the single-commit form it is
# the fix's own parent; in the range form it is the range's LEFT end, whose
# claim is checked below to be the PARENT of the range's FIRST commit.  Either
# way it is the ground truth of the tree the base leg measures.
parent_sha=""
range_first_sha=""
GROUND_REF=""
if [ "$IS_RANGE" = "1" ]; then
  range_first_sha="$(git rev-list --reverse --topo-order "$range_start_sha..$range_tip_sha" 2>/dev/null | head -1)"
  if [ -z "$range_first_sha" ]; then
    die2 "the range '$SHA' names no commits, so there is no first commit to name in the transcript"
  fi
  parent_sha="$range_start_sha"
  GROUND_REF="$base_sha"
else
  parent_sha="$(git rev-parse --verify --quiet "$sha_sha^" 2>/dev/null || true)"
  if [ -z "$parent_sha" ]; then
    die2 "the fix '$SHA' has no parent commit to compare against, so there is no base this tool can certify"
  fi
  GROUND_REF="$parent_sha"
fi
# THE BASE IS DERIVED IN BOTH FORMS -- FROM WHAT THE INVOCATION NAMES.
# In the single-commit form the base is DERIVED -- it is the fix's own
# parent -- so a base that is merely AN ancestor could not be passed
# (MEASURED, rev-n123: the banked tool accepted an ancestor thousands of
# commits old and still exited 0).
# In the range form the base is derived the same way: it is the range's
# OWN LEFT END, the commit the range SITS ON, and the tree the base leg
# measures ($parent_sha IS the range's left end in that form).  So a base
# that differs from the range's left end is refused here, exactly as a base
# that differs from the fix's parent is refused there -- the caller cannot
# name one base and measure another.
#
# WHAT THE CALLER STILL OWNS: the EXTENT of the measurement -- AND, IN THE
# RANGE FORM, THE BASE WITH IT.  In the single-commit form the extent is
# ONE commit, the tool reverts it, and the base is that commit's parent, so
# the extent and the base are pinned together by the one sha the caller
# named.  In the range form the extent is the range the caller names AND
# the base is that range's left end: the two SLIDE TOGETHER, so a caller
# who names an ancestor as the left end measures -- and would have
# CERTIFIED -- a wider range than the lane's stack (MEASURED, rev-n131: the
# ancestor leg exited 0 with 'THE FAIL-WITHOUT PROOF HELD', while the
# lane's real base refused the same proof with exit 1).  That hole is NOT
# closed by the three names agreeing, and it is NOT closed by "the range's
# left end is the parent of the range's first commit" either (that HOLDS in
# the ancestor case too).  It is closed by the FIRST REVIEWED COMMIT claim
# below.
if [ "$base_sha" != "$expect_base_sha" ]; then
  die3 "the base argument ($BASE -> $base_sha) and --expect-base ($EXPECT_BASE -> $expect_base_sha) name DIFFERENT commits; they must be the same commit, or the transcript would record two bases"
fi
if [ "$expect_base_sha" != "$parent_sha" ]; then
  if [ "$IS_RANGE" = "1" ]; then
    die3 "the expected base ($expect_base_sha) is not the range's LEFT end ($parent_sha): this tool reverts the range '$SHA', so the base leg measures 'the tip minus the whole range', and the ground truth of that tree is the range's own LEFT end -- the commit the range sits on.  A base that differs from it would make the transcript record two bases."
  fi
  die3 "the expected base ($expect_base_sha) is not the fix's parent ($parent_sha): this tool reverts exactly one commit, so the base leg measures 'the tip minus $sha_sha', and the ground truth of that tree is the commit's own parent.  A base that is merely AN ancestor is not the base."
fi

# --- the FIRST REVIEWED COMMIT (the range form) ------------------------------
# THE CLAIM THAT PINS THE RANGE'S EXTENT TO THE LANE'S STACK.
#
# In the single-commit form the extent is ONE commit and the base is that
# commit's parent, so both are DERIVED from the sha the caller named.  In
# the range form the caller names a RANGE and the base is that range's left
# end: the extent and the base slide together, so a caller who names an
# ANCESTOR as the left end gets a wider range measured -- and CERTIFIED --
# against a tree the lane never started from.  MEASURED (rev-n131, the
# ancestor leg): "base=A, range=A..C2, --expect-base=A", with A an ancestor
# of the lane's real base B, exited 0 with 'THE FAIL-WITHOUT PROOF HELD',
# while the lane's real base B refuses the same proof (exit 1).
#
# THE TOOL CANNOT SEE THE LANE'S STACK: nothing in the repository says which
# commits the lane reviewed.  So the caller NAMES it -- the lane's first
# reviewed commit -- and the tool checks the rule
# docs/ops/review-contract.md check 12 states: THE RANGE'S LEFT ENDPOINT IS
# THE FIRST REVIEWED COMMIT'S PARENT.  A range whose left end is anything
# else (an ancestor, or a commit that is not the first reviewed commit's
# parent) is REFUSED here, before the tree is touched.
#
# A RANGE OF ONE COMMIT NEEDS NO CLAIM: its left end is that commit's
# parent (the range's own left end IS the parent of the range's only
# commit), so the base is derived exactly as the single-commit form derives
# it.  A range of MORE than one commit needs the claim, and WITHOUT it the
# tool still measures both legs and prints the transcript -- but it does not
# CERTIFY: see the certification gate at the end of this script.
expect_first_sha=""
RANGE_EXTENT_UNVERIFIED=0
if [ "$IS_RANGE" != "1" ] && [ -n "$EXPECT_FIRST_REVIEWED" ]; then
  # A claim the tool cannot check must not be silently DROPPED: the
  # single-commit form derives its base from the fix, so there is no range
  # whose extent this claim could pin.  (MEASURED, rev-n131, hole 2's
  # class: a claim that is accepted and not honoured is worse than one that
  # is refused.)
  die2 "--expect-first-reviewed-commit is only meaningful in the RANGE form: this invocation reverts ONE commit ('$SHA'), whose base is that commit's own parent, so there is no range whose extent the claim could pin.  It is REFUSED rather than ignored, because a claim the tool does not check is not a claim."
fi
if [ "$IS_RANGE" = "1" ]; then
  if [ -n "$EXPECT_FIRST_REVIEWED" ]; then
    expect_first_sha="$(git rev-parse --verify --quiet "$EXPECT_FIRST_REVIEWED^{commit}" 2>/dev/null || true)"
    if [ -z "$expect_first_sha" ]; then
      die3 "cannot resolve --expect-first-reviewed-commit '$EXPECT_FIRST_REVIEWED' to a commit, so the claim it makes cannot be checked"
    fi
    first_parent_sha="$(git rev-parse --verify --quiet "$expect_first_sha^" 2>/dev/null || true)"
    if [ -z "$first_parent_sha" ]; then
      die3 "the first reviewed commit '$EXPECT_FIRST_REVIEWED' ($expect_first_sha) has no parent commit, so there is no base it can sit on"
    fi
    if [ "$first_parent_sha" != "$range_start_sha" ]; then
      die3 "the range's LEFT end ($range_start_sha) is not the PARENT of the first reviewed commit ($expect_first_sha, whose parent is $first_parent_sha): the rule docs/ops/review-contract.md check 12 states is that a range's left endpoint is the FIRST reviewed commit's parent, so the base leg measures the tree the lane's stack sits on.  A range whose left end is an ANCESTOR of that parent reverts commits the lane never reviewed, and the proof certified against that tree is not the lane's proof.  (MEASURED: rev-n131 -- the shipped tool accepted such a range and exited 0 and CERTIFIED the proof, while the lane's real base refused the same proof with exit 1.)"
    fi
    if ! git merge-base --is-ancestor "$expect_first_sha" "$range_tip_sha"; then
      die3 "the first reviewed commit ($expect_first_sha) is not in the range '$SHA': it is not an ancestor of the range's tip ($range_tip_sha), so the range does not cover the stack the lane claims"
    fi
  elif [ "$range_count" -gt 1 ]; then
    RANGE_EXTENT_UNVERIFIED=1
  fi
fi

tip_sha="$(git rev-parse HEAD)"
tip_tree="$(git rev-parse HEAD^{tree})"

# --- the transcript -----------------------------------------------------------
# The range-only lines are ADDED, never SUBSTITUTED: the single-commit
# transcript is byte-for-byte what it was, and the range form names the
# range where the single-commit form names the fix.
if [ "$IS_RANGE" = "1" ]; then
  SUBJ_HDR="fail-without proof for the RANGE $SHA ($range_start_sha..$range_tip_sha) against base $BASE ($base_sha)"
  SUBJ_LINE="fix range:      $range_start_sha..$range_tip_sha ($range_count commit(s); the first is $range_first_sha)"
  BASE_ROLE="the range's LEFT end, the commit the range sits on: $range_start_sha"
  REVERT_ARG="$range_start_sha..$range_tip_sha"
  REVERT_HDR="step 2 — revert the range (git revert -n --no-edit $range_start_sha..$range_tip_sha)"
else
  SUBJ_HDR="fail-without proof for $SHA ($sha_sha) against base $BASE ($base_sha)"
  SUBJ_LINE="fix commit:     $sha_sha (parent $(git rev-parse --verify --quiet "$sha_sha^" 2>/dev/null || echo '?'))"
  BASE_ROLE="the fix's own parent: $parent_sha"
  REVERT_ARG="$sha_sha"
  REVERT_HDR="step 2 — revert the fix (git revert -n --no-edit $sha_sha)"
fi
hdr "$SUBJ_HDR"
say "repo root:      $ROOT"
say "tip commit:     $tip_sha"
say "tip tree:       $tip_tree"
say "$SUBJ_LINE"
say "base:           $BASE ($base_sha)"
say "expected base:  $EXPECT_BASE ($expect_base_sha) -- $BASE_ROLE"
say "filter:         $FILTER"
say "expected row:   $EXPECT_ROW"
say "area:           ${AREA:-<the runner default>}"
say "test files:     ${TEST_FILES[*]}"
# The range-only lines, ADDED and never SUBSTITUTED: the single-commit
# transcript is byte-for-byte what it was.
if [ "$IS_RANGE" = "1" ]; then
  if [ -n "$expect_first_sha" ]; then
    say "first reviewed: $expect_first_sha -- the range's LEFT end is its parent: $range_start_sha"
  elif [ "$RANGE_EXTENT_UNVERIFIED" = "1" ]; then
    say "first reviewed: (NOT NAMED) -- this range names $range_count commits, and the"
    say "                lane's first reviewed commit was not named, so the EXTENT of"
    say "                this measurement is the caller's alone.  The legs below are"
    say "                measured and printed, but this tool will not CERTIFY a proof"
    say "                about a range whose extent it cannot check."
  fi
fi

# --- step 2: revert the fix ----------------------------------------------------
hdr "$REVERT_HDR"
echo "\$ git revert -n --no-edit $REVERT_ARG"
# The tree is about to be mutated, so the restore must be armed FIRST: if the
# revert succeeds and something LATER fails, the trap has to put the tree
# back.
MUTATED=1
revert_out="$(git revert -n --no-edit "$REVERT_ARG" 2>&1)"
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
#
# IN THE RANGE FORM THE FILE SET IS THE WHOLE RANGE'S.  It is the UNION over
# every commit in the range of the paths that commit touched -- NOT the net
# diff of the range, which MISSES a file one commit of the range touched and
# a later commit of the range restored to its base content (MEASURED).  Each
# such file must equal its state at the BASE.  A file one commit of the
# range CREATED and a later commit MODIFIED is ABSENT at the base, so after
# the revert it must be absent from the index AND from the worktree -- not
# deleted-and-left-behind, and not left modified.
if [ "$IS_RANGE" = "1" ]; then
  H3B_HDR="step 3b — the revert must have restored the RANGE's own files"
  H3B_FAIL="UNMEASURED: the revert did not restore the range's own files to their base content:"
  H3B_OK1="every file the RANGE touched (other than the restored test files) equals its"
  H3B_OK2="base content: the base leg really is 'the range removed'."
  # The union over every commit in the range of the paths it touched.
  RANGE_FILE_SET="$(git rev-list "$range_start_sha..$range_tip_sha" 2>/dev/null \
    | while IFS= read -r c; do git diff-tree --no-commit-id --name-only -r "$c" 2>/dev/null; done \
    | sort -u)"
else
  H3B_HDR="step 3b — the revert must have restored the fix's own files"
  H3B_FAIL="UNMEASURED: the revert did not restore the fix's own files to their pre-fix content:"
  H3B_OK1="every file the fix touched (other than the restored test files) equals its"
  H3B_OK2="pre-fix content: the base leg really is 'the fix removed'."
  RANGE_FILE_SET="$(git diff --name-only "$parent_sha" "$sha_sha" 2>/dev/null)"
fi
hdr "$H3B_HDR"
# $GROUND_REF is the commit the base leg's tree is checked against: the fix's
# own parent in the single-commit form, the base in the range form.  It is
# resolved and CHECKED against the expected base before the tree was touched
# (see the base guard above), so this step can use it.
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
  if ! git diff --quiet "$GROUND_REF" -- "$f" 2>/dev/null; then
    unrestored="$unrestored $f"
  fi
  # A file the range CREATED is ABSENT at the base, so after the revert it
  # must be absent from the index AND from the worktree.  `git diff` cannot
  # see an untracked file, so the index membership is checked as well; this
  # is the difference between "restored to its state at the BASE" and
  # "left behind".
  if [ "$IS_RANGE" = "1" ]; then
    if ! git cat-file -e "$base_sha:$f" 2>/dev/null; then
      if git ls-files --error-unmatch -- "$f" >/dev/null 2>&1; then
        unrestored="$unrestored $f (created by the range, still in the index)"
      elif [ -e "$f" ]; then
        unrestored="$unrestored $f (created by the range, still in the worktree)"
      fi
    fi
  fi
done <<EOF
$RANGE_FILE_SET
EOF
if [ -n "$unrestored" ]; then
  say "$H3B_FAIL"
  # ONE ENTRY PER LINE.  The list is space-separated -- a file name, and for
  # a file the range CREATED a note that says which branch caught it -- so
  # the words are rejoined into entries here: a word that opens with "("
  # starts the note of the file before it, and the note ends at its ")".
  # (Printed word by word, the note was split across eight lines and the
  # reader could not see which file it belonged to.)
  entry=""
  last=""
  for word in $unrestored; do
    case "$word" in
      "("*)
        entry="$word"
        continue ;;
    esac
    if [ -n "$entry" ]; then
      entry="$entry $word"
      case "$entry" in
        *")")
          say "    $last $entry"
          entry=""; last="" ;;
      esac
      continue
    fi
    [ -z "$last" ] || say "    $last"
    last="$word"
  done
  [ -z "$last" ] || say "    $last"
  say "  The base leg would measure a tree that is neither the tip nor the base."
  restore_tree
  exit 2
fi
say "$H3B_OK1"
say "$H3B_OK2"

# --- step 4: restore the test-side files --------------------------------------
# The restore source is the fix commit in the single-commit form and the
# RANGE'S TIP in the range form: a file one commit of the range CREATED and
# a later commit MODIFIED exists only at the tip's content, and the base leg
# must run THAT row.
hdr "step 4 — restore the test-side files so the new row still EXISTS"
echo "\$ git checkout $RESTORE_SRC -- ${TEST_FILES[*]}"
restore_out="$(git checkout "$RESTORE_SRC" -- ${TEST_FILES[@]+"${TEST_FILES[@]}"} 2>&1)"
restore_rc=$?
if [ -n "$restore_out" ]; then printf '%s\n' "$restore_out" | sed 's/^/  /'; fi
say "exit status: $restore_rc"
if [ "$restore_rc" -ne 0 ]; then
  say "UNMEASURED: the test-side files could not be restored from $RESTORE_SRC —"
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
# IN THE RANGE FORM THE RESTORED FILE MUST BE THE TIP'S OWN.  A file one
# commit of the range CREATED and a later commit MODIFIED exists at several
# revisions; restoring one of the EARLIER ones would run a row the tip never
# had, so the base leg would be measuring something else.  This is checked
# only in the range form, because the single-commit form has only ONE
# revision to restore from and its behaviour is unchanged.
if [ "$IS_RANGE" = "1" ]; then
  stale=""
  for f in ${TEST_FILES[@]+"${TEST_FILES[@]}"}; do
    if ! git diff --quiet "$range_tip_sha" -- "$f" 2>/dev/null; then
      stale="$stale $f"
    fi
  done
  if [ -n "$stale" ]; then
    say "UNMEASURED: these test-side files are not the range's tip's own content:"
    for f in $stale; do say "    $f"; done
    say "  The base leg would run a row the tip never had."
    restore_tree
    exit 2
  fi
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

# The SECTIONS of a leg's log, and the counts of each.
#
# "N passed, M failed" is the contract scripts/agent_check.sh reports and
# scripts/agent_check.sh's own merged summary uses; a leg whose output carries
# NO such line ran nothing.
#
# A SECTION is one test binary's run.  scripts/agent_check.sh runs the
# binaries one after another and prints a marker before each one --
# "-- <binary>: N matching test(s) --" (scripts/agent_check.sh:889) -- so the
# marker is where one binary's section ENDS and the next one BEGINS.  A log
# with NO marker is ONE run (a plain gtest, or a runner that prints no
# marker), and it is read as ONE section.
#
# Each section's counts come from the LAST summary line of that section: the
# OUTER run of a binary prints its summary after every test and after every
# child it waited for, so a NESTED run's summary -- a test that runs the test
# binary again as a CHILD (tests/support/scratch_dir_reap_test.cpp starts two
# such children) -- comes FIRST and is not counted.  That is the defect
# #11134 found in scripts/agent_check.sh, and this tool had it too.
#
# The counts are the SUM over the sections, because a filter can match in
# SEVERAL binaries (agent_check.sh runs every binary that holds a matching
# row).  Reading only the LAST summary of the whole log read only the LAST
# binary's rows: a green binary that runs after a red one then hid the red
# one, and a binary that fails on BOTH legs hid the tip leg's own failure.
#
# The counts are read by their FIELD NAME ("failed"), not by position,
# because the line carries optional fields ("filtered", "selected", the shard
# marker) between them.
#
# A section with NO summary line is UNMEASURED: its counts are unknown, so the
# leg's counts are not the whole log's counts, and the tool must not certify a
# proof from half a log.
#
# A marker the tool does NOT recognise is UNMEASURED too: the sectioning would
# then be wrong, and a wrong sectioning reads the LAST summary of the whole
# log -- the defect this commit repairs.  So the tool fails closed on a
# runner whose marker format it does not know.
leg_sections() {   # $1 = log path -> "<passed> <failed> <sections> <without_a_summary> <unknown_markers>"
  awk '
    /^-- .*matching test\(s\) --$/ { loose++ }
    /^-- [^:]+: [0-9]+ matching test\(s\) --$/ {
      strict++
      if (!marked) { marked = 1; sec = 1; for (k in last) delete last[k] }
      else sec++
      next
    }
    /^[0-9]+ passed, [0-9]+ failed/ {
      if (marked) last[sec] = $0; else last[1] = $0
    }
    END {
      ns = (marked ? sec : 1)
      P = 0; F = 0; miss = 0
      for (s = 1; s <= ns; s++) {
        if (!(s in last)) { miss++; continue }
        p = 0; f = 0
        nf = split(last[s], w, " ")
        for (j = 1; j <= nf; j++) {
          k = w[j]; sub(/,+$/, "", k)
          v = (j > 1 ? w[j - 1] : 0); gsub(/,/, "", v)
          if (k == "passed") p = v + 0
          else if (k == "failed") f = v + 0
        }
        P += p; F += f
      }
      printf "%d %d %d %d %d\n", P, F, ns, miss, loose - strict }' "$1"
}
# The same numbers, in words, for the transcript.  The count of a leg's
# sections is printed with it: a reader who sees "the outer runs' counts" must
# be able to tell how many runs those counts are the sum of.  The numbers land
# in the globals, so the caller reads the SAME counts the transcript prints.
B_PASS=0; B_FAIL=0; B_N=0; B_MISS=0; B_UNKNOWN=0
T_PASS=0; T_FAIL=0; T_N=0; T_MISS=0; T_UNKNOWN=0
leg_read_counts() {   # $1 = leg label, $2 = exit status, $3 = log path
  local label="$1" rc="$2" log="$3" p f n miss unknown
  read -r p f n miss unknown <<EOF
$(leg_sections "$log")
EOF
  if [ "$label" = "base" ]; then
    B_PASS="$p"; B_FAIL="$f"; B_N="$n"; B_MISS="$miss"; B_UNKNOWN="$unknown"
  else
    T_PASS="$p"; T_FAIL="$f"; T_N="$n"; T_MISS="$miss"; T_UNKNOWN="$unknown"
  fi
  if [ "$n" -eq 1 ]; then
    say "$label leg: exit status $rc; 1 section in the log; the outer run's counts: $p passed, $f failed"
  else
    say "$label leg: exit status $rc; $n sections in the log; the outer runs' counts: $p passed, $f failed (the sum over the sections)"
  fi
}
leg_zero_tests() {   # $1 = log path -> 0/1
  if grep -aq "matched 0 tests" "$1"; then echo 1; else echo 0; fi
}
# The rows that FAILED on a leg.  The repo's own harness prints every failing
# row as "[ FAIL ] Suite.test_name" (tests/test_main.cpp), and a stock
# gtest prints "[  FAILED  ] Suite.test_name"; both are read, so the tool
# works with this repo's runner and with a plain gtest.
leg_failed_rows() {   # $1 = log path -> one row name per line
  sed -n -e 's/^\[ FAIL \] //p' -e 's/^\[  FAILED  \] //p' "$1" \
    | sed -e 's/ ([0-9][0-9]* ms)$//' -e 's/, where .*$//' \
    | sort -u
}
# Does a failing row MATCH the row the lane expected?  An expected row that
# carries its suite ("Suite.test_name") must match exactly; a bare test name
# ("test_name") matches that row in any suite.
#
# The BARE branch below is the MECHANISM the FORM check guards (the form is
# REFUSED above, before any leg runs, so only the qualified shape reaches
# here).  It is kept, and not deleted, on purpose: deleting it would make the
# "accept the bare form" mutation weaker than the defect it stands for --
# with it, removing the form check restores the banked tool's behaviour
# EXACTLY, which is what the mutation leg has to measure (MEASURED: #10410).
row_matches() {   # $1 = expected row, $2 = failing row name -> 0/1
  local want="$1" got="$2"
  case "$want" in
    *.*) [ "$want" = "$got" ] ;;
    *)   case "$got" in *."$want") return 0 ;; esac; return 1 ;;
  esac
}

# --- step 5: the BASE LEG (the fix reverted) must be RED ----------------------
hdr "step 5 — BASE LEG: the fix is REVERTED, the row must be RED"
base_rc=0
run_filter "$BASE_LOG" "base" || base_rc=$?
leg_read_counts "base" "$base_rc" "$BASE_LOG"
b_pass="$B_PASS"; b_fail="$B_FAIL"; b_n="$B_N"; b_miss="$B_MISS"; b_unknown="$B_UNKNOWN"
if [ "$(leg_zero_tests "$BASE_LOG")" = "1" ]; then
  say "UNMEASURED: the filter matched ZERO tests on the base leg — the row does"
  say "  not exist there, so a RED here would be an artefact, not a verdict."
  restore_tree
  exit 2
fi
if [ "$b_unknown" -gt 0 ]; then
  say "UNMEASURED: the base leg carries $b_unknown per-binary marker(s) of a shape"
  say "  this tool does not know, so the log's sections cannot be read and the"
  say "  counts would be the last summary of the whole log.  Nothing is measured."
  restore_tree
  exit 2
fi
if [ "$b_miss" -gt 0 ]; then
  if [ "$b_miss" -eq "$b_n" ]; then
    say "UNMEASURED: the base leg produced NO summary line (the build or the run"
    say "  failed).  Nothing was measured."
  else
    say "UNMEASURED: $b_miss of the $b_n section(s) of the base leg produced NO"
    say "  summary line (that binary died before its summary), so the leg's"
    say "  counts are not the whole log's counts.  Nothing was measured."
  fi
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
# The base leg's EXIT STATUS is judged at the certification gate, with the
# transcript, like the tip leg's: a RED leg is a run that FAILED with a
# failing row, and a run that ended 0 contradicts its own rows.

# --- the EXPECTED FAILING ROW must be the row that went RED --------------------
# A filter broad enough to cover a row the fix REPAIRS makes the base leg red
# for the WRONG reason: the new row is green without the fix, and the proof
# the lane hands back is about a row that does not pin the fix at all.
# MEASURED (rev-n123 on the banked tool): the shipped tool exits 0 on exactly
# that input, because it requires "at least one row failed" and not "the row
# the lane names failed".  So the row is named, and the tool refuses a run
# whose base leg was red because of another row.
base_failed_rows="$(leg_failed_rows "$BASE_LOG")"
n_failed_names="$(printf '%s\n' "$base_failed_rows" | grep -c . || true)"
say "the rows that FAILED on the base leg:"
if [ -n "$base_failed_rows" ]; then
  printf '%s\n' "$base_failed_rows" | sed 's/^/    /'
else
  say "    (NONE)"
fi
say "the harness counted $b_fail failure(s) and the leg's output carries $n_failed_names failing row name(s)."
if [ "$n_failed_names" -ne "$b_fail" ]; then
  say "  NOTE: the two numbers differ, so at least one name came from somewhere"
  say "  else (a child process that printed a line of its own).  The names are"
  say "  then not all the harness's own, and this transcript is WEAKER than one"
  say "  where they agree: a lane that PRINTS such a line itself would fool"
  say "  the check.  That is the same class of attack as a hand-written"
  say "  transcript, which no script can close."
fi
expected_row_failed=0
while IFS= read -r row; do
  [ -n "$row" ] || continue
  if row_matches "$EXPECT_ROW" "$row"; then expected_row_failed=1; break; fi
done <<EOF
$base_failed_rows
EOF
if [ "$expected_row_failed" -ne 1 ]; then
  die3 "the expected failing row '$EXPECT_ROW' did NOT fail on the base leg.  The base leg was red because of another row (or of none), so it does not measure the proof the lane claims, which is about '$EXPECT_ROW'."
fi

# --- step 6: restore the tree and run the TIP LEG (must be GREEN) --------------
hdr "step 6 — restore the tree, then the TIP LEG must be GREEN"
restore_tree
say "after 'git revert --quit; git reset --hard HEAD':"
say "  status: $(git status --short 2>&1 || true)"
say "  tree:   $(git rev-parse HEAD^{tree})"
tip_rc=0
run_filter "$TIP_LOG" "tip" || tip_rc=$?
leg_read_counts "tip" "$tip_rc" "$TIP_LOG"
t_pass="$T_PASS"; t_fail="$T_FAIL"; t_n="$T_N"; t_miss="$T_MISS"; t_unknown="$T_UNKNOWN"
if [ "$(leg_zero_tests "$TIP_LOG")" = "1" ]; then
  say "UNMEASURED: the filter matched ZERO tests on the tip leg."
  restore_tree
  exit 2
fi
if [ "$t_unknown" -gt 0 ]; then
  say "UNMEASURED: the tip leg carries $t_unknown per-binary marker(s) of a shape"
  say "  this tool does not know, so the log's sections cannot be read and the"
  say "  counts would be the last summary of the whole log.  Nothing is measured."
  restore_tree
  exit 2
fi
if [ "$t_miss" -gt 0 ]; then
  if [ "$t_miss" -eq "$t_n" ]; then
    say "UNMEASURED: the tip leg produced NO summary line (the build or the run failed)."
  else
    say "UNMEASURED: $t_miss of the $t_n section(s) of the tip leg produced NO"
    say "  summary line (that binary died before its summary), so the leg's"
    say "  counts are not the whole log's counts.  Nothing was measured."
  fi
  restore_tree
  exit 2
fi
# The tip leg's EXIT STATUS is judged at the certification gate, with the
# transcript: a leg that is not a green leg is a PROOF FAILURE (exit 1), and
# the transcript says which signal disagreed.  Only MISSING evidence (no
# summary, a section without a summary, zero tests) is UNMEASURED.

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
if [ "$base_rc" -ne 0 ] && [ "$b_fail" -gt 0 ]; then
  say "base leg:            RED ($b_fail failed of $((b_pass + b_fail)) ran)"
else
  say "base leg:            NOT RED ($b_fail failed of $((b_pass + b_fail)) ran; the run exited $base_rc)"
fi
if [ "$tip_rc" -eq 0 ] && [ "$t_fail" -eq 0 ] && [ "$t_pass" -gt 0 ]; then
  say "tip leg:             GREEN ($t_pass passed of $((t_pass + t_fail)) ran)"
else
  say "tip leg:             NOT GREEN ($t_pass passed of $((t_pass + t_fail)) ran; the run exited $tip_rc)"
fi
say "the row that went RED: $EXPECT_ROW"
say "the base-leg failures:"
if [ -n "$base_failed_rows" ]; then
  printf '%s\n' "$base_failed_rows" | sed 's/^/    /'
else
  say "    (NONE)"
fi

# WHY the proof does not hold, when it does not.  The two legs' exit
# statuses are part of the verdict: a leg is RED when the run FAILED and a
# row failed, and GREEN when the run SUCCEEDED and no row failed.  A run that
# ends non-zero is not a green tip, whatever its rows say -- that is the hole
# #11134's follow-up found: the tool certified a proof whose tip run had
# exited 1, because it read the counts and ignored the exit status.
if [ "$base_rc" -eq 0 ]; then
  say "the base leg was NOT RED: the run exited 0 although $b_fail row(s) failed."
  say "  A RED leg is a run that FAILED, and the run contradicts its own rows."
fi
if [ "$tip_rc" -ne 0 ]; then
  say "the tip leg exited $tip_rc: the tip leg is not a GREEN leg (a green leg is"
  say "  a run that SUCCEEDED), whatever its rows say."
fi
if [ "$t_fail" -gt 0 ]; then
  say "the tip leg has $t_fail failing row(s): the tip leg is RED, so the row is"
  say "  not green with the fix."
fi

if [ "$b_fail" -gt 0 ] && [ "$base_rc" -ne 0 ] && [ "$t_fail" -eq 0 ] && \
   [ "$t_pass" -gt 0 ] && [ "$tip_rc" -eq 0 ]; then
  # THE CERTIFICATION GATE.  Every OTHER outcome of this tool is already
  # fail-closed: exit 1 says the proof did NOT hold, exit 2 says nothing was
  # measured, and both of them refuse the lane's claim.  Only exit 0 hands
  # the lane a CERTIFICATE, so only exit 0 needs the one claim the tool
  # cannot check by itself: WHICH commits the lane reviewed.
  #
  # In the range form the base and the extent slide together (the caller
  # names the range and the base is that range's left end), so a range whose
  # left end is an ANCESTOR of the lane's real base measures -- and would
  # certify -- a tree the lane never started from.  MEASURED (rev-n131): that
  # invocation exited 0 with 'THE FAIL-WITHOUT PROOF HELD', while the lane's
  # real base refused the same proof with exit 1.  So the certification of a
  # range of MORE than one commit REQUIRES the lane's first reviewed commit
  # (--expect-first-reviewed-commit), and the claim is CHECKED against the
  # range's left end before the tree is touched.  Without it the measurement
  # above is real and printed, but it is not a certificate.
  if [ "$RANGE_EXTENT_UNVERIFIED" = "1" ]; then
    say "MISCLAIMED: the measurement above is real, but this tool does not CERTIFY a"
    say "  proof about a RANGE whose extent the caller chose.  The range names"
    say "  $range_count commits and the lane's FIRST REVIEWED COMMIT was not named, so"
    say "  the base leg was measured against the range's LEFT end -- a commit the"
    say "  lane may never have reviewed.  Name it with"
    say "  --expect-first-reviewed-commit <ref> (the range's LEFT end must be that"
    say "  commit's parent) and the tool certifies the range, or measures it as it"
    say "  does now and refuses to certify."
    restore_tree
    exit 3
  fi
  say "THE FAIL-WITHOUT PROOF HELD: the row is RED with the fix reverted and GREEN with it."
  exit 0
fi
say "THE FAIL-WITHOUT PROOF DID NOT HOLD."
exit 1
