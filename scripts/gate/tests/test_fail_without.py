"""scripts/fail_without.sh, against throwaway repos.

The tool PERFORMS a lane's fail-without proof, so what is pinned here is not
"the script exists" but the promises that make the proof impossible to
fake:

  * a revert that does NOT LAND is reported UNMEASURED (this is #10322's
    no-op: `git checkout <base> -- <the files the fix touched>` aborts the
    whole pathspec list when the fix ADDED a file, leaves `git status --short`
    EMPTY and changes nothing, so the row still passes);
  * a filter that matches ZERO tests is reported UNMEASURED, not RED (a leg
    with no row in it is not evidence);
  * a DIRTY tree is refused, because step 6 of the proof runs
    `git reset --hard HEAD` and would destroy the lane's uncommitted work;
  * the DIRTY refusal is the FIRST refusal the tool reports -- before EVERY
    reachable refusal path, not only before the new options' argument errors
    (#10410) -- so a correctness refusal is never masked by an argument error
    (#10411: the banked tool's dirty check sat AFTER 18 `die2` sites, so 10 of
    the 13 reachable refusal paths reported their own error instead);
  * the DIRTY refusal is the first refusal on the FOUR paths that were still
    ahead of it (#10599): the tool's own self-copy preamble (it cannot find
    itself, mktemp failed, the copy failed) and the `--help` arm -- the
    `--help` arm now prints the usage AFTER the refusal, so a caller that asks
    for help gets it;
  * a run leaves the worktree EXACTLY as it found it;
  * the row the lane names must be the row that goes RED (#10404's hole 2:
    a filter broad enough to cover a row the fix REPAIRS let a base-green
    new row through, and the shipped tool exited 0 on it);
  * the expected row must be QUALIFIED as `Suite.test_name` (#10410: the
    BARE form matches a row of that name in ANY suite, and the banked tool
    exited 0 on it, with the lane's own row green without the fix);
  * the base must be the fix's own parent (#10404's hole 3: the shipped tool
    accepted ANY ancestor of the fix as the base and still exited 0);
  * an early exit leaves NO copy of the tool in $TMPDIR (#10404: the EXIT
    trap was armed after the early refusals, so every one of them dropped a
    20 KB copy there);
  * the `[ FAIL ] ` row format is the REPO'S OWN format, taken from
    tests/test_main.cpp (#10410: the tool's parser and this file's fake
    runner were two copies of that convention with nothing tying either of
    them to the harness).

Every row that pins a guard is also run against a MUTANT of the shipped tool
in which that guard is removed, so the row is RED under a plausible wrong fix
rather than only GREEN under the shipped one.
"""
import hashlib
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env

REPO = SCRIPTS.parent
TEST_MAIN = REPO / "tests" / "test_main.cpp"


# The fake runner.  It stands in for scripts/agent_check.sh: it reports RED
# when the fix is NOT in the worktree and GREEN when it is, and it reports
# the harness's own summary line ("N passed, M failed"), which is the contract
# scripts/fail_without.sh reads its verdict from.
#
# The per-row lines are the REPO'S OWN harness format (tests/test_main.cpp):
# "[ RUN  ] Suite.name", "[ FAIL ] Suite.name" and "[  OK  ] Suite.name".
# That is the format scripts/fail_without.sh reads the failing row names
# from, so the fake runner must print it -- a fake that printed a stock
# gtest's "[  FAILED  ]" would have hidden a real defect: the tool's first
# version read only the stock format, and the real-gtest run caught it.
#
# The rows come from rows.txt, one per line:
#
#     <row name> <fix|none> <the file the row lives in>
#
# A row marked "fix" is RED unless the fix is in the worktree.  A row marked
# "none" is GREEN either way -- it pins nothing, which is the shape
# #10404's hole 2 is about: the fix's own new row is green without the fix
# and only an OLDER row the fix repairs is red.  A row whose file is not in
# the worktree does not run at all: the harness cannot run a row whose
# source file is gone.
FAKE_RUNNER = """#!/usr/bin/env bash
set -uo pipefail
filter=""
while [ $# -gt 0 ]; do
  case "$1" in
    --no-results-cache) shift ;;
    --area) shift 2 ;;
    --area=*) shift ;;
    *) filter="$1"; shift ;;
  esac
done
case "$filter" in
  ZeroTests)
    # What scripts/agent_check.sh really prints for a filter that matches
    # nothing: an error line and NO summary line, because no binary ran.
    echo "agent_check: ERROR filter '$filter' matched 0 tests in any of 6 test binaries - a typo. Nothing was verified; treating as FAILURE (not a false green)."
    exit 1
    ;;
esac
# The rows this filter runs, COUNTED FIRST: scripts/agent_check.sh prints a
# "-- <binary>: N matching test(s) --" marker before the binary's output, and
# that marker is what tells a reader -- and scripts/fail_without.sh -- where
# one binary's section of the log ENDS and the next one BEGINS.
want=0
while read -r name needs file; do
  [ -n "$name" ] || continue
  case "$name" in
    *"$filter"*) ;;
    *) continue ;;
  esac
  [ -f "$file" ] || continue
  want=$((want + 1))
done < rows.txt
echo "-- bezel_tests_main: $want matching test(s) --"
red=0
green=0
ran=""
while read -r name needs file; do
  [ -n "$name" ] || continue
  case "$name" in
    *"$filter"*) ;;
    *) continue ;;
  esac
  [ -f "$file" ] || continue
  ran="$ran $name"
  echo "[ RUN  ] $name"
  if [ "$needs" = "fix" ] && ! grep -q '^FIXED$' fix.txt 2>/dev/null; then
    echo "[ FAIL ] $name"
    red=$((red + 1))
  else
    echo "[  OK  ] $name"
    green=$((green + 1))
  fi
done < rows.txt
# A NESTED run's summary, as a test that runs the test binary again as a
# CHILD leaves it in the SAME log (#11134): the child runs BEFORE the outer
# binary prints its own summary, so the child's summary line comes FIRST.
# With BEZEL_TEST_NESTED_SUMMARY set, the nested run is RED when the fix is
# not in the worktree and GREEN when it is -- the shape of a row the fix
# REPAIRS (the nested run fails the SAME row the outer run runs).
if [ -n "${BEZEL_TEST_NESTED_SUMMARY:-}" ]; then
  if grep -q '^FIXED$' fix.txt 2>/dev/null; then
    echo "1 passed, 0 failed"
  else
    for r in $ran; do echo "[ FAIL ] $r"; done
    echo "0 passed, 1 failed"
  fi
fi
echo "$green passed, $red failed"
# A SECOND binary's section, as scripts/agent_check.sh prints it: the marker,
# then that binary's own rows, then that binary's own summary.  A filter can
# match in SEVERAL binaries, and each one has its own section.
#
# BEZEL_TEST_SECOND_SECTION says what the second binary does:
#   green  it always passes;
#   red    it always fails, so the RUN fails on both legs;
#   dies   it dies before its summary, so its section has NO summary line.
if [ -n "${BEZEL_TEST_SECOND_SECTION:-}" ]; then
  echo "-- bezel_tests_second: 1 matching test(s) --"
  case "$BEZEL_TEST_SECOND_SECTION" in
    green)
      echo "[ RUN  ] Other.row"
      echo "[  OK  ] Other.row"
      echo "1 passed, 0 failed"
      ;;
    red)
      echo "[ RUN  ] Other.row"
      echo "[ FAIL ] Other.row"
      echo "0 passed, 1 failed"
      ;;
    dies)
      echo "[ RUN  ] Other.row"
      echo "agent_check: bezel_tests_second printed NO summary line - the run died before its summary (crash/abort); not trustworthy."
      ;;
  esac
fi
# The run's exit status.  A failing row makes it 1, and so does a failing
# second binary or a second binary that died: that is what
# scripts/agent_check.sh does.  BEZEL_TEST_EXIT forces it, so a leg can end
# non-zero although every row passed.
rc=0
if [ "$red" -gt 0 ]; then rc=1; fi
if [ "${BEZEL_TEST_SECOND_SECTION:-}" = "red" ]; then rc=1; fi
if [ "${BEZEL_TEST_SECOND_SECTION:-}" = "dies" ]; then rc=1; fi
if [ -n "${BEZEL_TEST_EXIT:-}" ]; then rc="$BEZEL_TEST_EXIT"; fi
exit "$rc"
"""

# The rows this repo has.  "Suite.row" is the row the fix makes RED (it
# reads the fix's marker); "Suite.new_row" is the row the fix ADDS, and it
# pins nothing, so it is GREEN without the fix.
ROWS = "Suite.row fix new_test.txt\nSuite.new_row none added_by_fix.txt\n"

# The same rows PLUS a row of the SAME NAME in ANOTHER suite.  This is the
# fixture #10410's bare-form defect needs: "Suite.new_row" is the fix's own
# new row and is GREEN without the fix, while "OtherSuite.new_row" is RED
# without the fix.  The BARE form "new_row" matches "OtherSuite.new_row" in
# ANY suite, so the banked tool certified the proof on THAT row's redness
# while the lane's own row stayed green without the fix.
ROWS_WITH_ANOTHER_SUITE = (
    "Suite.row fix new_test.txt\n"
    "Suite.new_row none added_by_fix.txt\n"
    "OtherSuite.new_row fix other_test.txt\n"
)

# --- the `[ FAIL ] ` row format, and the three copies of it --------------------
#
# The repo's harness prints a failing row as "[ FAIL ] Suite.name"
# (tests/test_main.cpp).  That convention exists in THREE copies: the
# harness's own print, this file's fake runner, and the tool's parser.  Only
# the harness's is the definition; the other two are copies, and nothing tied
# them to it.  The row that uses these helpers pins all three to the
# harness's own literal.
#
# ⚠ WHAT THE DRIFT WOULD COST, MEASURED (rev-n126): a tool whose parser
# stops reading the repo's format REFUSES every legitimate invocation (the
# failing row names come back empty, the counts disagree, the tool exits
# non-zero).  So the drift is FAIL-CLOSED, not a false acceptance, and this
# is a DRIFT RISK rather than the #10322 shape.
HARNESS_FAIL_RE = re.compile(r'std::cout << "(\[\s+FAIL\s+\]) "')
FAKE_FAIL_RE = re.compile(r'echo "(\[\s+FAIL\s+\]) \$name"')
TOOL_PARSER_RE = re.compile(r"leg_failed_rows\(\) \{.*?\n\}\n", re.S)


def harness_fail_prefix(text):
    """The literal the repo's harness prints before a failing row's name."""
    m = HARNESS_FAIL_RE.search(text)
    return m.group(1) if m else None


def fake_fail_prefix(text):
    """The same literal, as this file's fake runner prints it."""
    m = FAKE_FAIL_RE.search(text)
    return m.group(1) if m else None


def sed_escaped(prefix):
    """The same literal, escaped the way the tool's sed pattern spells it."""
    return prefix.replace("[", r"\[").replace("]", r"\]")


def fail_format_mismatches(tool_src, harness_text, fake_text):
    """What does not agree between the harness, the fake runner and the tool.

    Returns a list of human-readable mismatches; EMPTY when the three agree.
    """
    problems = []
    prefix = harness_fail_prefix(harness_text)
    if prefix is None:
        return ["tests/test_main.cpp prints no '[ FAIL ] ' row line"]
    fake = fake_fail_prefix(fake_text)
    if fake != prefix:
        problems.append("the fake runner prints %r but the harness prints %r"
                        % (fake, prefix))
    m = TOOL_PARSER_RE.search(tool_src)
    if m is None:
        problems.append("the tool has no leg_failed_rows function")
    elif sed_escaped(prefix) not in m.group(0):
        problems.append("the tool's leg_failed_rows does not read %r" % prefix)
    return problems

# The mutations.  Each removes ONE guard from the shipped tool, so the row
# that pins that guard can be shown to be RED under the mutant.
#
# M1: the landing check.  A tool that computes the check and does not act on
# it is "a tool that skips the landing check".
LANDING_CHECK_MUTATION = re.compile(
    r'if \[ -z "\$status_after" \]; then.*?\nfi\n'
    r'if \[ "\$tree_after" = "\$tip_tree" \]; then.*?\nfi\n',
    re.S)

# M2: the zero-test fail-closed.  A tool that does not fail closed on a
# zero-test filter treats the leg as an ordinary (green) leg and reports a
# PROOF FAILURE where the truth is "nothing was measured".
ZERO_TEST_MUTATION = re.compile(
    r'if \[ "\$\(leg_zero_tests "\$BASE_LOG"\)" = "1" \]; then.*?\nfi\n'
    r'.*?if \[ "\$b_miss" -gt 0 \]; then.*?\nfi\n',
    re.S)

# M3: the base VALUE check.  The argument's PRESENCE is still checked (the
# tool still resolves it), but its VALUE is not: this is exactly the hole
# #10404 measured -- a guard that checks the argument is there and not that
# it says the right thing.
BASE_VALUE_MUTATION = re.compile(
    r'if \[ "\$base_sha" != "\$expect_base_sha" \]; then.*?\nfi\n'
    r'if \[ "\$expect_base_sha" != "\$parent_sha" \]; then.*?\nfi\n',
    re.S)

# M4: the expected-row VALUE check -- the same shape, for the row.
EXPECTED_ROW_MUTATION = re.compile(
    r'if \[ "\$expected_row_failed" -ne 1 \]; then.*?\nfi\n',
    re.S)

# M5: the early EXIT trap.  Removing it puts the tool back in the state
# #10404 measured: every early refusal drops a 20 KB copy of the tool into
# $TMPDIR, because the trap that removes it was armed only later.
EARLY_TRAP_MUTATION = re.compile(r"^trap 'rc=\$\?;[^\n]*\n", re.M)

# M6: the expected row's FORM check.  Removing it puts the tool back in the
# state #10410 measured: the BARE form ("new_row") matches a row of that
# name in ANY suite, so a faking input exits 0 with the lane's own row green
# without the fix.
BARE_FORM_MUTATION = re.compile(r'case "\$EXPECT_ROW" in\n.*?\nesac\n', re.S)

# M7: the DEFERRED argument errors.  Restoring the in-parse-loop refusal
# puts the tool back in the state #10410 measured: the new options' parse
# errors are reported BEFORE the dirty-tree check, so a dirty tree plus a
# malformed new option never reaches the CORRECTNESS refusal that protects
# the lane's uncommitted work.
DEFERRED_ORDER_MUTATION = re.compile(
    r'DEFERRED_ARG_ERROR="(--expect-base|--expect-failing-row) needs a value"; break')

# M8: the tool's parser reading the repo's OWN `[ FAIL ] ` format.  Removing
# that arm puts the tool back in the state its FIRST version was in: it read
# only a stock gtest's "[  FAILED  ]" form, so it could not read this repo's
# harness at all.
FAIL_FORMAT_MUTATION = re.compile(re.escape("-e 's/^\\[ FAIL \\] //p' "))

# M9: the POSITION of the DIRTY-TREE REFUSAL.  Moving the check back to where
# the banked tool had it -- after the argument checks -- puts the tool back in
# the state #10411 measured: 10 of the 13 reachable refusal paths report their
# OWN error instead of the DIRTY refusal.  The rows that pin the order must be
# RED under this mutant, or they do not discriminate.
#
# The mutant MOVES the block rather than deleting it, because "the tool has no
# dirty check at all" is not the plausible wrong fix: the plausible wrong fix
# is "leave the check where it was".
DIRTY_ORDER_MUTATION = re.compile(
    r'(# --- the DIRTY-TREE refusal comes FIRST[^\n]*\n'
    r'.*?# \(end of the DIRTY-TREE refusal\)\n)'
    r'(.*?)'
    r'(# --- the DEFERRED argument errors)',
    re.S)


def move_the_dirty_check_back(match):
    """The M9 mutation: the DIRTY-TREE refusal moves back to where the
    banked tool had it -- after the argument checks, before the DEFERRED
    argument errors."""
    early, middle, anchor = match.group(1), match.group(2), match.group(3)
    return middle + early + anchor

# M10: the PARENT's fallback DIRTY check.  The tool's self-copy preamble runs
# in the PARENT -- before the child that holds the dirty check exists -- so the
# parent's three failures ("cannot find my own script", "mktemp failed",
# "copy failed") used to report their OWN error instead of the DIRTY refusal:
# the last refusal paths that could mask it (#10599).  Removing the parent's
# three `refuse_if_dirty` calls puts the tool back in that state.  The three
# calls are INDENTED (the child's own check is not), so the mutation cannot
# reach the child's check.
PARENT_DIRTY_CHECK_MUTATION = re.compile(r"^[ ]+refuse_if_dirty\n", re.M)

# M11: the DEFERRED `--help` arm.  Restoring the in-parse-loop usage makes
# the arm print the usage and exit 2 BEFORE the dirty check runs, so on a
# dirty tree the usage REPLACES the DIRTY refusal -- the state #10599
# measures.
DEFERRED_HELP_MUTATION = re.compile(r"DEFERRED_HELP=1; break")

# M12: the RANGE form's revert.  Reverting only the range's RIGHT end --
# "the last commit is the one that carries the change" -- is the plausible
# wrong fix: it leaves the rest of the stack in place, so the base leg
# measures a tree that still has most of the stack and the proof is a
# fiction.  The row that pins the range form must be RED under it.
#
# THE MUTATION IS THE RANGE BRANCH'S OWN ASSIGNMENT, so it is
# RANGE-SPECIFIC and it models the COMMENT exactly (the range's RIGHT end
# only).  The mutation this replaces -- deleting the `revert_out=` line --
# was neither: it deleted the revert in BOTH forms, so it turned SEVEN
# pre-existing single-commit rows red and pinned nothing about the range
# form on its own (MEASURED, rev-n131).
RANGE_REVERT_MUTATION = re.compile(
    r'  REVERT_ARG="\$range_start_sha\.\.\$range_tip_sha"')
RANGE_REVERT_REPLACEMENT = '  REVERT_ARG="$range_tip_sha"'

# M13: the RANGE form's FILE SET.  The union over every commit of the
# range of the paths it touched, replaced by the NET DIFF of the range.
# The net diff MISSES a file one commit of the range touched and a later
# commit restored to its base content, so with it the guard checks less
# and a file the range left unrestored goes unnoticed (MEASURED, rev-n131).
RANGE_FILE_SET_MUTATION = re.compile(
    r'RANGE_FILE_SET="\$\(git rev-list "\$range_start_sha\.\.\$range_tip_sha" 2>/dev/null \\\n'
    r'    \| while IFS= read -r c; do git diff-tree --no-commit-id --name-only -r "\$c" 2>/dev/null; done \\\n'
    r'    \| sort -u\)"')
RANGE_FILE_SET_REPLACEMENT = (
    'RANGE_FILE_SET="$(git diff --name-only "$base_sha" "$range_tip_sha" 2>/dev/null)"')

# M14: a FIXTURE, not a guard -- the state the 'created by the range'
# branch exists for.  That branch catches a file the range CREATED that is
# still in the worktree afterwards.  A range's own revert cannot produce
# that state (it removes the file from the index AND the worktree), so the
# state is produced by a mutation that leaves an UNTRACKED copy behind:
# `git diff` does not see an untracked path, so the union guard cannot
# catch it and the branch is the only guard that can (MEASURED, rev-n131).
CREATED_LEAK_MUTATION = re.compile(
    r'  if \[ "\$IS_RANGE" = "1" \]; then\n'
    r'    if ! git cat-file -e "\$base_sha:\$f" 2>/dev/null; then\n')
CREATED_LEAK_REPLACEMENT = (
    '  if [ "$IS_RANGE" = "1" ]; then\n'
    '    if [ "$f" = "ephemeral.txt" ]; then echo LEAKED > ephemeral.txt; fi\n'
    '    if ! git cat-file -e "$base_sha:$f" 2>/dev/null; then\n')

# M14: the TIP LEG's EXIT STATUS.  The verdict is the exit status AND the
# rows; a mutant that reads the rows alone certifies a proof whose tip run
# exited 1 (#11134's follow-up).  The row that pins the exit status must be
# RED under it.
TIP_EXIT_MUTATION = re.compile(r' && \[ "\$tip_rc" -eq 0 \]; then')
TIP_EXIT_REPLACEMENT = "; then"

# M15: the BASE LEG's EXIT STATUS.  The mirror of M14: a RED leg is a run
# that FAILED, so a base leg whose run exited 0 is not a red leg.
BASE_EXIT_MUTATION = re.compile(r' && \[ "\$base_rc" -ne 0 \]')
BASE_EXIT_REPLACEMENT = ""

# M16: the SECTION SUM.  The counts are the sum over the binaries' sections,
# each by its own LAST summary (so a NESTED run's summary is not counted).
# A mutant that reads only the LAST summary of the whole log is the tool
# #11134's follow-up had: a green binary that runs after the red one hides
# the red one, and a binary that dies before its summary hides itself.
SECTION_SUM_MUTATION = re.compile(re.escape(
    '    /^-- .*matching test\\(s\\) --$/ { loose++ }\n'
    '    /^-- [^:]+: [0-9]+ matching test\\(s\\) --$/ {\n'
    '      strict++\n'
    '      if (!marked) { marked = 1; sec = 1; for (k in last) delete last[k] }\n'
    '      else sec++\n'
    '      next\n'
    '    }\n'))

# M17: the MISSING-SECTION check.  A section with NO summary line leaves the
# leg's counts incomplete, so the leg is UNMEASURED and never a proof.  The
# mutation removes the check on BOTH legs.
MISSING_SECTION_MUTATION = re.compile(
    r'if \[ "\$[bt]_miss" -gt 0 \]; then.*?\nfi\n', re.S)


# --- the refusal paths the issue lists (#10411) --------------------------------
#
# rev-n131's table, reproduced in the issue (#10411): the reachable refusal
# paths of scripts/fail_without.sh, each run on a DIRTY tree, and whether the
# caller is told the DIRTY refusal or the path's OWN error.
#
# The last column is the banked tool's behaviour: 10 of the 13 reported their
# OWN error, and only the three #10410 had already fixed reported the DIRTY
# refusal.  The three are NOT controls this issue needs -- they are rows that
# pin that the fix did not regress them, so they are green on the base too.
#
# (label, the path's OWN message, the tool kwargs that reach it, masked?)
REFUSAL_PATHS = (
    ("--expect-base needs a value", "--expect-base needs a value",
     dict(claims=False, extra=("--expect-base",)), False),
    ("--expect-failing-row needs a value", "--expect-failing-row needs a value",
     dict(claims=False, extra=("--expect-failing-row",)), False),
    ("the bare expected-row form", "must be QUALIFIED",
     dict(expect_row="new_row"), False),
    ("--area needs a value", "--area needs a value",
     dict(extra=("--area",)), True),
    ("--test-files needs a value", "--test-files needs a value",
     dict(extra=("--test-files",)), True),
    ("unknown option", "unknown option",
     dict(extra=("--no-such-option",)), True),
    ("too many positional arguments", "too many positional arguments",
     dict(extra=("one-too-many",)), True),
    ("<base> is required", "<base> is required",
     dict(base="", claims=False), True),
    ("<sha> is required", "<sha> is required",
     dict(sha="", claims=False), True),
    ("<filter> is required", "<filter> is required",
     dict(filter="", claims=False), True),
    ("--test-files is REQUIRED", "--test-files is REQUIRED",
     dict(test_files=()), True),
    ("cannot resolve base", "cannot resolve base",
     dict(base="no_such_base"), True),
    ("the test-side file is not tracked", "is not tracked in this tree",
     dict(test_files=("no_such_test.txt",)), True),
)

# The ten paths the banked tool masked: the rows that are RED without #10411.
MASKED_REFUSAL_PATHS = tuple(p for p in REFUSAL_PATHS if p[3])


class FailWithoutTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="fail-without-")
        self.env = git_env(self._tmp.name)
        self.repo = Repo(self._tmp.name + "/repo", self.env)
        self._write_fake_runner()
        # The base commit: the test-side file the new row lives in, the
        # marker the fake runner reads, and the table of rows.
        self.repo.write("new_test.txt", "the new row\n")
        self.repo.write("fix.txt", "UNFIXED\n")
        self.repo.write("rows.txt", ROWS)
        self.repo.commit("base\n\n" + WANT, ["new_test.txt", "fix.txt", "rows.txt"])
        self.base = self.repo.out("rev-parse", "HEAD")

    def tearDown(self):
        self._tmp.cleanup()

    # -- the throwaway repo ------------------------------------------------

    def _write_fake_runner(self):
        p = self.repo.root / "scripts" / "agent_check.sh"
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(FAKE_RUNNER)
        p.chmod(0o755)
        self.repo.git("add", "--", "scripts/agent_check.sh")
        self.repo.git("commit", "-q", "-m", "add the fake runner\n\n" + WANT)

    def add_fix(self, also_adds_a_file=True):
        """A fix commit that MODIFIES fix.txt and ADDS a file.

        The ADDED file is the #10322 shape: `git checkout <base> -- <the files
        the fix touched>` aborts the whole pathspec list when one of them was
        added, so the fix's files cannot be reverted that way at all.  It is
        also the file the fix's own new row lives in, so the row does not
        exist at the base and only exists once the fix has been reverted and
        step 4 has restored it.
        """
        self.repo.write("fix.txt", "FIXED\n")
        paths = ["fix.txt"]
        if also_adds_a_file:
            self.repo.write("added_by_fix.txt", "new\n")
            paths.append("added_by_fix.txt")
        self.repo.commit("fix #10324: the marker\n\n" + WANT, paths)
        return self.repo.out("rev-parse", "HEAD")

    def add_empty_fix(self):
        """A commit that changes NOTHING: reverting it lands on an empty
        status and an unchanged tree -- the shape #10322's no-op has."""
        self.repo.git("commit", "-q", "--allow-empty",
                      "-m", "fix #10324: nothing at all\n\n" + WANT)
        return self.repo.out("rev-parse", "HEAD")

    def an_older_ancestor(self):
        """A commit that is an ancestor of the fix but NOT its parent."""
        return self.repo.out("rev-parse", "HEAD~2")

    def use_rows_with_another_suite(self):
        """The fixture #10410's bare-form defect needs.

        It adds a row of the SAME NAME ("new_row") in ANOTHER suite, which is
        RED without the fix, next to the fix's own new row "Suite.new_row",
        which is GREEN without the fix.  The bare form "new_row" matches
        "OtherSuite.new_row" in ANY suite, so the banked tool certified the
        proof on THAT row's redness while the lane's own row stayed green.

        The commit becomes the new BASE, so the fix that follows is still the
        fix's own parent (the tool certifies only that base).
        """
        self.repo.write("rows.txt", ROWS_WITH_ANOTHER_SUITE)
        self.repo.write("other_test.txt", "the other row\n")
        self.repo.commit("rows for the other-suite fixture\n\n" + WANT,
                         ["rows.txt", "other_test.txt"])
        self.base = self.repo.out("rev-parse", "HEAD")

    def use_stack_rows(self):
        """The row table the STACK fixture needs.

        The row's file is CREATED by the fix, so the row does not exist at
        the base -- it exists only once the stack has been reverted and step
        4 has restored the file from the stack's tip.  The commit becomes
        the new BASE, so the stack that follows still sits directly on it.
        """
        self.repo.write("rows.txt", "Suite.row fix stack_test.txt\n")
        self.repo.commit("rows for the stack fixture\n\n" + WANT, ["rows.txt"])
        self.base = self.repo.out("rev-parse", "HEAD")

    def add_stack(self):
        """A TWO-COMMIT stack in the #10687 SHAPE.

        The fix CREATES a test-side file and the fix-forward MODIFIES that
        same file.  Reverting the fix ALONE is therefore a modify/delete
        conflict -- the file was created by the commit being reverted and
        changed by the commit after it -- so this stack cannot be measured
        one commit at a time and can only be measured as a RANGE.

        Returns (the fix's sha, the stack's tip sha).
        """
        self.repo.write("fix.txt", "FIXED\n")
        self.repo.write("stack_test.txt", "the stack row\n")
        self.repo.commit("fix: the marker\n\n" + WANT,
                         ["fix.txt", "stack_test.txt"])
        fix = self.repo.out("rev-parse", "HEAD")
        self.repo.write("stack_test.txt",
                        "# the fix-forward touched this file\n"
                        "the stack row\n")
        self.repo.commit("fix-forward: a comment in the fix's own test file\n\n"
                         + WANT, ["stack_test.txt"])
        tip = self.repo.out("rev-parse", "HEAD")
        return fix, tip

    def add_ancestor_stack(self):
        """The shape the ANCESTOR hole needs (MEASURED, rev-n131).

          A -- the ANCESTOR: fix.txt is UNFIXED, so the row is RED there
          U -- an UNREVIEWED commit that applies the marker (fix.txt FIXED)
          C1, C2 -- the lane's OWN stack, which does NOT touch the marker

        The lane's REAL base is U (C1's parent), and the honest base leg is
        GREEN there -- the unreviewed commit already applied the marker --
        so the honest measurement REFUSES the proof (exit 1).  The ancestor
        leg (base A, range A..C2) is measured against A's tree, where the
        row is RED, so a tool that only compares the three names would
        CERTIFY it (exit 0).

        Returns (the ancestor, the lane's real base, the stack's first
        commit, the stack's tip).
        """
        self.repo.write("fix.txt", "FIXED\n")
        self.repo.commit("U: an UNREVIEWED commit that applies the marker\n\n"
                         + WANT, ["fix.txt"])
        unreviewed = self.repo.out("rev-parse", "HEAD")
        self.repo.write("work.txt", "c1\n")
        self.repo.commit("C1: the lane's first reviewed commit\n\n" + WANT,
                         ["work.txt"])
        first = self.repo.out("rev-parse", "HEAD")
        self.repo.write("work.txt", "c1\nc2\n")
        self.repo.commit("C2: the lane's second reviewed commit\n\n" + WANT,
                         ["work.txt"])
        tip = self.repo.out("rev-parse", "HEAD")
        return self.base, unreviewed, first, tip

    def add_restored_file_stack(self):
        """A stack whose FIRST commit changes a file and whose SECOND
        restores it to its base content.

        The file EXISTS at the base (a commit adds it), so the net diff of
        the range MISSES it -- it reads the same at both ends -- while the
        union over the range's commits has it.  That difference is what the
        union guard exists for: with the net diff, a file the range touched
        and left unrestored is not checked at all (MEASURED, rev-n131).

        Returns (the base, the stack's first commit, the stack's tip).
        """
        self.repo.write("g.txt", "G-base\n")
        self.repo.commit("the base of the restored-file fixture\n\n" + WANT,
                         ["g.txt"])
        base = self.repo.out("rev-parse", "HEAD")
        self.repo.write("g.txt", "G-changed\n")
        self.repo.commit("C1: the lane's first commit -- changes g.txt\n\n"
                         + WANT, ["g.txt"])
        first = self.repo.out("rev-parse", "HEAD")
        self.repo.write("g.txt", "G-base\n")
        self.repo.write("fix.txt", "FIXED\n")
        self.repo.commit("C2: the lane's second commit -- restores g.txt and "
                         "applies the marker\n\n" + WANT, ["g.txt", "fix.txt"])
        tip = self.repo.out("rev-parse", "HEAD")
        return base, first, tip

    def add_created_and_deleted_stack(self):
        """A stack whose FIRST commit CREATES a file and whose SECOND
        DELETES it again.

        The file is then absent at the base AND at the tip, so the net diff
        of the range misses it and so does `git diff` (the file is not in
        the tree at all).  The 'created by the range' branch is what
        catches a copy of it left behind in the worktree (MEASURED,
        rev-n131).

        Returns (the base, the stack's first commit, the stack's tip).
        """
        self.repo.write("ephemeral.txt", "created then deleted\n")
        self.repo.commit("C1: the lane's first commit -- creates ephemeral.txt\n\n"
                         + WANT, ["ephemeral.txt"])
        first = self.repo.out("rev-parse", "HEAD")
        self.repo.git("rm", "-q", "ephemeral.txt")
        self.repo.write("fix.txt", "FIXED\n")
        self.repo.commit("C2: the lane's second commit -- deletes ephemeral.txt "
                         "and applies the marker\n\n" + WANT, ["fix.txt"])
        tip = self.repo.out("rev-parse", "HEAD")
        return self.base, first, tip

    # -- running the tool --------------------------------------------------
    def tool(self, base, sha, filter="Suite.row", test_files=("new_test.txt",),
             script=None, extra=(), expect_base=None, expect_row="Suite.row",
             claims=True, env=None):
        s = str(SCRIPTS / "fail_without.sh") if script is None else script
        args = [s, base, sha, filter]
        if claims:
            args += ["--expect-base", base if expect_base is None else expect_base]
            args += ["--expect-failing-row", expect_row]
        for f in test_files:
            args += ["--test-files", f]
        args += list(extra)
        return subprocess.run(args, cwd=str(self.repo.root), env=env or self.env,
                              capture_output=True, text=True, timeout=180)

    def out(self, r):
        return r.stdout + r.stderr

    def tool_sourced(self, base, sha, filter="Suite.row",
                     test_files=("new_test.txt",), script=None, extra=(),
                     expect_base=None, expect_row="Suite.row", claims=True,
                     env=None):
        """The tool SOURCED, so that its "$0" is the sourcing shell's name.

        That is the only way to reach the "cannot find my own script" refusal:
        the shell resolved the script, but the tool cannot stat it.  The
        sourced script's "$0" is the sourcing shell's "$0" -- "bash" here --
        and the tool resolves it against the CWD, where no file called "bash"
        exists.
        """
        s = str(SCRIPTS / "fail_without.sh") if script is None else script
        args = [base, sha, filter]
        if claims:
            args += ["--expect-base", base if expect_base is None else expect_base]
            args += ["--expect-failing-row", expect_row]
        for f in test_files:
            args += ["--test-files", f]
        args += list(extra)
        # bash -c '<cmd>' <$0> <$1> ... : "$0" is "bash", "$1" is the tool and
        # "${@:2}" are the tool's own arguments.
        cmd = ["bash", "-c", '. "$1" "${@:2}"', "bash", s] + args
        return subprocess.run(cmd, cwd=str(self.repo.root), env=env or self.env,
                              capture_output=True, text=True, timeout=180)

    def snapshot(self):
        return {
            "status": self.repo.out("status", "--short"),
            "head": self.repo.out("rev-parse", "HEAD"),
            "tree": self.repo.out("rev-parse", "HEAD^{tree}"),
            "fix": (self.repo.root / "fix.txt").read_text(),
            "added": (self.repo.root / "added_by_fix.txt").read_text()
            if (self.repo.root / "added_by_fix.txt").exists() else None,
            "test": (self.repo.root / "new_test.txt").read_text(),
        }

    def manifest(self):
        """A PER-FILE manifest of the throwaway repo: sha256 per file.

        Every file, tracked or not, so that "nothing was destroyed" is a
        statement about BYTES and not about the status line alone.
        """
        out = {}
        for p in sorted(self.repo.root.rglob("*")):
            rel = p.relative_to(self.repo.root)
            if ".git" in rel.parts or not p.is_file():
                continue
            out[rel.as_posix()] = hashlib.sha256(p.read_bytes()).hexdigest()
        return out

    def mutant(self, pattern):
        """The shipped tool with ONE guard removed, written out as a script."""
        src = (SCRIPTS / "fail_without.sh").read_text()
        mutated, n = pattern.subn("", src)
        self.assertEqual(n, 1, "the mutation did not apply: the shipped tool's "
                                "text has changed shape")
        p = pathlib.Path(self._tmp.name) / ("mutant_%d.sh" % abs(hash(pattern.pattern)))
        p.write_text(mutated)
        p.chmod(0o755)
        return str(p)

    def mutant_repl(self, pattern, repl, expect_n=1):
        """The shipped tool with ONE guard CHANGED, written out as a script.

        The same idea as mutant(), but the guard is REWRITTEN rather than
        deleted -- which is what a mutation that moves a refusal back to an
        earlier point in the script needs.
        """
        src = (SCRIPTS / "fail_without.sh").read_text()
        mutated, n = pattern.subn(repl, src)
        self.assertEqual(n, expect_n, "the mutation did not apply: the shipped "
                                      "tool's text has changed shape")
        p = pathlib.Path(self._tmp.name) / ("mutantR_%d.sh" % abs(hash(repl)))
        p.write_text(mutated)
        p.chmod(0o755)
        return str(p)

    # -- the assertions the rows share -------------------------------------

    def assert_proof_held(self, r):
        o = self.out(r)
        self.assertEqual(r.returncode, 0, o)
        self.assertIn("THE FAIL-WITHOUT PROOF HELD", o)
        self.assertRegex(o, r"base leg:\s+RED")
        self.assertRegex(o, r"tip leg:\s+GREEN")
        return o

    def assert_no_op_is_unmeasured(self, r):
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("UNMEASURED", o)
        self.assertIn("did not LAND", o)
        return o

    def assert_zero_tests_is_unmeasured(self, r):
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("UNMEASURED", o)
        self.assertIn("matched ZERO tests", o)
        return o

    def assert_misclaimed(self, r, needle):
        """The invocation's claim contradicts what was measured: exit 3."""
        o = self.out(r)
        self.assertEqual(r.returncode, 3, o)
        self.assertIn("MISCLAIMED", o)
        self.assertIn(needle, o)
        # A refusal must never read like a proof.
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)
        return o

    # -- the rows -----------------------------------------------------------

    def test_a_real_fix_is_red_without_it_and_green_with_it(self):
        fix = self.add_fix()
        before = self.snapshot()
        r = self.tool(self.base, fix)
        self.assert_proof_held(r)
        # The worktree is exactly as it was found.
        self.assertEqual(self.snapshot(), before)

    # --- the counts come from the OUTER run's own summary line (#11134) ----
    def test_the_counts_come_from_the_outer_summary_not_from_a_nested_one(self):
        """A nested run's summary must not be added to the outer run's.

        #11134 found this defect in scripts/agent_check.sh: a test that runs
        the test binary again as a CHILD puts the child's summary into the
        SAME log, and summing every summary line counts the child's rows a
        second time.  scripts/fail_without.sh had the same summing, and the
        numbers it reported were the tool's own evidence.

        The fake runner here prints the nested run's summary BEFORE its own
        (the outer binary prints its summary last), and the nested run fails
        the SAME row, so the base leg's log carries two failing summaries.
        The counts the tool reports must be the OUTER run's: one row ran, and
        it failed.
        """
        fix = self.add_fix()
        self.env["BEZEL_TEST_NESTED_SUMMARY"] = "1"
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assert_proof_held(r)
        self.assertIn("the outer run's counts: 0 passed, 1 failed", o, o)
        self.assertIn("RED (1 failed of 1 ran)", o, o)
        self.assertNotIn("2 failed of 2 ran", o, o)
        self.assertNotIn("2 passed, 2 failed", o, o)

    def test_a_base_leg_whose_outer_run_is_green_is_not_red(self):
        """A nested run's RED must not make a GREEN base leg read as RED.

        The summing added the nested run's failures to the outer run's, so a
        base leg whose OUTER run was green read as RED -- and the tool
        CERTIFIED a fail-without proof that is not there.  The expected-row
        check did not catch it: the nested run fails the SAME row the outer
        run runs, so the row's name is in the log either way.

        The tool must read the outer run's own summary: the outer run was
        green, so the base leg is NOT red, and the proof must be refused.
        """
        # The row the filter names is GREEN either way ("none"); only the
        # NESTED run of it is red without the fix.
        self.repo.write("rows.txt", "Suite.row none new_test.txt\n")
        self.repo.commit("rows for the nested-summary fixture\n\n" + WANT,
                         ["rows.txt"])
        self.base = self.repo.out("rev-parse", "HEAD")
        fix = self.add_fix()
        self.env["BEZEL_TEST_NESTED_SUMMARY"] = "1"
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertNotEqual(r.returncode, 0,
                            "the tool certified a proof the base leg does not "
                            "show:\n%s" % o)
        self.assertIn("the base leg was NOT RED", o, o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o, o)

    # --- the EXIT STATUS and the counts of EVERY binary ------------------------
    #
    # A leg's verdict is its exit status AND its rows.  A filter can match in
    # SEVERAL binaries, so a leg's log carries one summary per binary, and the
    # counts are the sum over those sections.
    def test_a_tip_leg_that_exited_non_zero_is_not_certified(self):
        """A proof whose tip run FAILED is not a proof.

        #11134's follow-up measured this hole: the tool read the ROWS and
        printed the run's EXIT STATUS and then ignored it, so a tip leg whose
        run ended with exit 1 was called GREEN and the tool CERTIFIED the
        proof.  The tip leg here passes every row and the run still ends with
        exit 1 -- the run failed for a reason the rows do not show.

        The tool must refuse, and it must not call that leg green.
        """
        fix = self.add_fix()
        self.env["BEZEL_TEST_EXIT"] = "1"
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertNotEqual(r.returncode, 0,
                            "the tool certified a proof whose tip run exited "
                            "1:\n%s" % o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o, o)
        self.assertNotRegex(o, r"tip leg:\s+GREEN")
        self.assertIn("the tip leg exited 1", o, o)

    def test_a_base_leg_that_exited_zero_is_not_a_red_leg(self):
        """A base leg whose run SUCCEEDED is not a red leg.

        The mirror of the tip leg's rule: a RED leg is a run that FAILED with
        a failing row.  A run that ends 0 although a row failed contradicts
        itself, and the tool must not certify on it.
        """
        fix = self.add_fix()
        self.env["BEZEL_TEST_EXIT"] = "0"
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertNotEqual(r.returncode, 0,
                            "the tool certified a proof whose base leg exited "
                            "0:\n%s" % o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o, o)
        self.assertIn("the base leg was NOT RED", o, o)

    def test_a_green_binary_after_the_red_one_does_not_refuse_the_proof(self):
        """A filter that matches in SEVERAL binaries: the proof must hold.

        The tool read the LAST summary of the leg's log, so a green binary
        that runs after the red one HID the red one: the base leg read as
        green and the tool REFUSED a proof that is there.

        The shape: the row's binary is red without the fix and green with it,
        and a second, green binary runs after it.  The counts are the sum over
        the binaries' sections -- and a NESTED run's summary is not one of
        them, so the numbers are the outer runs' ("1 failed of 2 ran"), not
        the sum of every summary line in the log ("2 failed of 3 ran").
        """
        fix = self.add_fix()
        self.env["BEZEL_TEST_SECOND_SECTION"] = "green"
        self.env["BEZEL_TEST_NESTED_SUMMARY"] = "1"
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assert_proof_held(r)
        self.assertIn("RED (1 failed of 2 ran)", o, o)
        self.assertNotIn("2 failed of 3 ran", o, o)

    def test_a_section_without_a_summary_leaves_the_leg_unmeasured(self):
        """A binary that dies before its summary leaves the leg UNMEASURED.

        The counts are the sum over the binaries' sections, so a section with
        NO summary line means the leg's counts are not the whole log's
        counts: the tool must not certify a proof from half a log.
        """
        fix = self.add_fix()
        self.env["BEZEL_TEST_SECOND_SECTION"] = "dies"
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("UNMEASURED", o, o)
        self.assertIn("produced NO", o, o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o, o)

    def test_the_revert_that_does_not_land_is_unmeasured(self):
        # The no-op: the revert lands on an EMPTY status and an unchanged
        # tree, so the base leg would measure the fix STILL IN PLACE.  The
        # tool must say UNMEASURED, not RED and not GREEN.
        fix = self.add_empty_fix()
        before = self.snapshot()
        r = self.tool(self.base, fix)
        self.assert_no_op_is_unmeasured(r)
        self.assertEqual(self.snapshot(), before)

    def test_a_filter_that_matches_zero_tests_is_unmeasured(self):
        fix = self.add_fix()
        before = self.snapshot()
        r = self.tool(self.base, fix, filter="ZeroTests")
        self.assert_zero_tests_is_unmeasured(r)
        self.assertEqual(self.snapshot(), before)

    def test_a_dirty_tree_is_refused_and_nothing_is_destroyed(self):
        fix = self.add_fix()
        (self.repo.root / "wip.txt").write_text("uncommitted work\n")
        before = self.snapshot()
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("REFUSING to run", o)
        self.assertIn("DIRTY", o)
        # Nothing was touched: the uncommitted work is still there.
        self.assertEqual(self.snapshot(), before)
        self.assertTrue((self.repo.root / "wip.txt").exists())

    def _three_kinds_of_uncommitted_work(self):
        """A modified tracked file, a STAGED new file and an untracked file."""
        (self.repo.root / "fix.txt").write_text("uncommitted edit\n")
        (self.repo.root / "staged.txt").write_text("staged work\n")
        self.repo.git("add", "--", "staged.txt")
        (self.repo.root / "untracked_wip.txt").write_text("untracked work\n")

    def _assert_the_three_kinds_survive(self):
        self.assertEqual((self.repo.root / "fix.txt").read_text(),
                         "uncommitted edit\n")
        self.assertEqual((self.repo.root / "staged.txt").read_text(),
                         "staged work\n")
        self.assertEqual((self.repo.root / "untracked_wip.txt").read_text(),
                         "untracked work\n")

    def test_the_dirty_guard_fails_closed_when_git_status_fails_on_bad_config(self):
        # #10599 fix-forward: `git status` exits 128 here (invalid untracked
        # files mode) while `rev-parse --show-toplevel` still works.  A guard
        # that read status's exit code as "clean" ran `git reset --hard HEAD`
        # over the lane's work.  Any inability to PROVE the tree clean refuses.
        fix = self.add_fix()
        self._three_kinds_of_uncommitted_work()
        self.repo.git("config", "status.showUntrackedFiles", "bogus")
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("REFUSING to run", o)
        self._assert_the_three_kinds_survive()

    def test_the_dirty_guard_fails_closed_when_the_index_is_corrupt(self):
        fix = self.add_fix()
        self._three_kinds_of_uncommitted_work()
        (self.repo.root / ".git" / "index").write_bytes(b"not an index\n")
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertNotEqual(r.returncode, 0, o)
        self.assertIn("REFUSING to run", o)
        self.assertEqual((self.repo.root / "fix.txt").read_text(),
                         "uncommitted edit\n")
        self.assertEqual((self.repo.root / "untracked_wip.txt").read_text(),
                         "untracked work\n")

    def test_an_empty_test_file_list_is_refused(self):
        # The repo has no marker for "this file is a test file", so the list
        # is an explicit argument -- and an empty list is UNMEASURED, never a
        # pass.
        fix = self.add_fix()
        r = self.tool(self.base, fix, test_files=())
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("--test-files is REQUIRED", o)

    def test_a_test_file_that_does_not_exist_is_refused(self):
        fix = self.add_fix()
        r = self.tool(self.base, fix, test_files=("no_such_test.txt",))
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("UNMEASURED", o)

    def test_the_worktree_is_left_exactly_as_it_was_found(self):
        fix = self.add_fix()
        before = self.snapshot()
        self.tool(self.base, fix)
        self.assertEqual(self.snapshot(), before)
        # And the transcript says so.
        r = self.tool(self.base, fix)
        o = self.out(r)
        self.assertIn("the worktree must be exactly as it was found", o)

    # -- the two claim guards (#10404) -------------------------------------

    def test_the_expected_failing_row_must_be_the_row_that_goes_red(self):
        # #10404's hole 2.  The fix REPAIRS "Suite.row" and ADDS
        # "Suite.new_row", which pins nothing and is therefore GREEN without
        # the fix; the filter "Suite." matches both.  The shipped tool
        # requires "at least one row failed" and not "the row the lane names
        # failed", so it exited 0 on exactly this input.  The tool must
        # REFUSE it.
        fix = self.add_fix()
        before = self.snapshot()
        r = self.tool(self.base, fix, filter="Suite.",
                      test_files=("new_test.txt", "added_by_fix.txt"),
                      expect_row="Suite.new_row")
        self.assert_misclaimed(r, "Suite.new_row")
        self.assertEqual(self.snapshot(), before)

    def test_a_base_that_is_not_the_fixes_parent_is_refused(self):
        # #10404's hole 3.  The shipped tool required only that the base be
        # an ANCESTOR of the fix, so a lane could name a base that is not
        # the base and the tool still exited 0.
        fix = self.add_fix()
        ancient = self.an_older_ancestor()
        before = self.snapshot()
        r = self.tool(ancient, fix, expect_base=ancient)
        self.assert_misclaimed(r, "not the fix's parent")
        self.assertEqual(self.snapshot(), before)

    def test_the_base_argument_and_the_expected_base_must_agree(self):
        # Two bases in one invocation would make the transcript record two
        # different bases, which is the #10400 shape (a body that names the
        # wrong base sha).
        fix = self.add_fix()
        ancient = self.an_older_ancestor()
        r = self.tool(ancient, fix, expect_base=self.base)
        self.assert_misclaimed(r, "DIFFERENT commits")

    def test_the_expected_row_separates_a_faking_input_from_a_real_one(self):
        # The DISCRIMINATING PAIR, from ONE baseline: the same repo, the
        # same base, the same filter -- two invocations that differ ONLY in
        # the row they expect to go red.  The one that names the row the fix
        # does NOT make red is REFUSED; the one that names the row the fix
        # repairs is accepted, and its legs go RED then GREEN.
        fix = self.add_fix()
        args = dict(filter="Suite.",
                    test_files=("new_test.txt", "added_by_fix.txt"))
        refused = self.tool(self.base, fix, expect_row="Suite.new_row", **args)
        ro = self.out(refused)
        self.assertEqual(refused.returncode, 3, ro)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", ro)
        held = self.tool(self.base, fix, expect_row="Suite.row", **args)
        self.assert_proof_held(held)

    # -- the expected row's FORM (#10410) ------------------------------------

    def test_the_bare_expected_row_form_is_refused(self):
        # #10410's defect 1.  The BARE form "new_row" matches a row of that
        # name in ANY suite.  The fixture has "OtherSuite.new_row" RED
        # without the fix and the fix's own "Suite.new_row" GREEN without
        # it, so the banked tool certified the proof (exit 0) on a row that
        # is not the lane's.  The bare form must be REFUSED, and refused
        # BEFORE any leg runs, so nothing is measured on an ambiguous claim.
        self.use_rows_with_another_suite()
        fix = self.add_fix()
        before = self.snapshot()
        r = self.tool(self.base, fix, filter="row",
                      test_files=("new_test.txt", "added_by_fix.txt"),
                      expect_row="new_row")
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("must be QUALIFIED", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)
        # Nothing was measured, so the transcript has no legs in it.
        self.assertNotIn("step 5", o)
        self.assertEqual(self.snapshot(), before)

    def test_the_bare_and_the_qualified_expected_row_are_told_apart(self):
        # The DISCRIMINATING PAIR from ONE baseline: the same repo, the same
        # base, the same filter -- two invocations that differ ONLY in the
        # expected row.  The BARE form (which names a row that exists in
        # another suite) is REFUSED; the QUALIFIED form that names the row
        # the fix repairs is accepted, and its legs go RED then GREEN.
        self.use_rows_with_another_suite()
        fix = self.add_fix()
        args = dict(filter="row",
                    test_files=("new_test.txt", "added_by_fix.txt"))
        refused = self.tool(self.base, fix, expect_row="new_row", **args)
        ro = self.out(refused)
        self.assertEqual(refused.returncode, 2, ro)
        self.assertIn("must be QUALIFIED", ro)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", ro)
        held = self.tool(self.base, fix, expect_row="Suite.row", **args)
        self.assert_proof_held(held)

    # -- the DIRTY refusal comes FIRST (#10410) -----------------------------

    def test_a_malformed_new_option_reports_the_dirty_tree_first(self):
        # #10410's defect 2.  The dirty-tree refusal is a CORRECTNESS
        # refusal: step 6 runs 'git reset --hard HEAD', which would DESTROY
        # the lane's uncommitted work.  The banked tool reported the NEW
        # options' parse errors FIRST, so a dirty tree plus a malformed new
        # option never reached the refusal that protects the work.  The
        # DIRTY refusal must come first, and the uncommitted work must
        # survive BYTE-IDENTICALLY (a per-file manifest, not the status line
        # alone).
        fix = self.add_fix()
        # (1) On a CLEAN tree the malformed option is still reported, with
        # the banked tool's exit code, stream and text.
        clean = self.tool(self.base, fix, extra=("--expect-base",))
        co = self.out(clean)
        self.assertEqual(clean.returncode, 2, co)
        self.assertIn("--expect-base needs a value", co)
        self.assertNotIn("REFUSING to run", co)
        # (2) On a DIRTY tree the CORRECTNESS refusal comes first, and the
        # parse error is not what the caller is told.
        (self.repo.root / "wip.txt").write_text("uncommitted work\n")
        before = self.manifest()
        dirty = self.tool(self.base, fix, extra=("--expect-base",))
        o = self.out(dirty)
        self.assertEqual(dirty.returncode, 2, o)
        self.assertIn("REFUSING to run", o)
        self.assertIn("DIRTY", o)
        self.assertNotIn("needs a value", o)
        # And the lane's uncommitted work is still there, byte for byte.
        self.assertEqual(self.manifest(), before)
        self.assertTrue((self.repo.root / "wip.txt").exists())

    # -- the DIRTY refusal is the FIRST refusal (#10411) ----------------------

    def refusal_args(self, fix, tool_kwargs):
        """The (base, sha, kwargs) a refusal path is reached with."""
        tk = dict(tool_kwargs or {})
        return tk.pop("base", self.base), tk.pop("sha", fix), tk

    def assert_dirty_refusal_first(self, own_message, tool_kwargs=None,
                                   fixture=None):
        """The DIRTY refusal is what the caller is told on a DIRTY tree.

        And on a CLEAN tree the path still reports its OWN error, with its
        OWN exit code: moving the dirty check does not change what a clean
        invocation is told.
        """
        if fixture == "another_suite":
            self.use_rows_with_another_suite()
        fix = self.add_fix()
        base, sha, tk = self.refusal_args(fix, tool_kwargs)
        # (1) On a CLEAN tree the path reports its OWN error.
        clean = self.tool(base, sha, **tk)
        co = self.out(clean)
        self.assertEqual(clean.returncode, 2, co)
        self.assertIn(own_message, co)
        self.assertNotIn("REFUSING to run", co)
        # (2) On a DIRTY tree the CORRECTNESS refusal comes FIRST, and the
        # path's own error is NOT what the caller is told.
        (self.repo.root / "wip.txt").write_text("uncommitted work\n")
        before = self.manifest()
        dirty = self.tool(base, sha, **tk)
        o = self.out(dirty)
        self.assertEqual(dirty.returncode, 2, o)
        self.assertIn("REFUSING to run", o)
        self.assertIn("DIRTY", o)
        self.assertNotIn(own_message, o)
        # And the lane's uncommitted work is still there, byte for byte.
        self.assertEqual(self.manifest(), before)
        self.assertTrue((self.repo.root / "wip.txt").exists())

    def test_the_dirty_tree_is_reported_first_when_the_expect_base_option_needs_a_value(self):
        # #10411's table, row 1.  #10410 already moved this one behind the
        # dirty check; the row pins that it STAYS there.
        self.assert_dirty_refusal_first(
            "--expect-base needs a value",
            dict(claims=False, extra=("--expect-base",)))

    def test_the_dirty_tree_is_reported_first_when_the_expect_failing_row_option_needs_a_value(self):
        # #10411's table, row 2.
        self.assert_dirty_refusal_first(
            "--expect-failing-row needs a value",
            dict(claims=False, extra=("--expect-failing-row",)))

    def test_the_dirty_tree_is_reported_first_for_the_bare_expected_row_form(self):
        # #10411's table, row 3.  The claim checks were already after the
        # dirty check; the row pins that they STAY there.
        self.assert_dirty_refusal_first(
            "must be QUALIFIED",
            dict(expect_row="new_row"),
            fixture="another_suite")

    def test_the_dirty_tree_is_reported_first_when_the_area_option_needs_a_value(self):
        # #10411's table, row 4.  One of the ten the banked tool MASKED: the
        # parse error was reported instead of the DIRTY refusal.
        self.assert_dirty_refusal_first(
            "--area needs a value", dict(extra=("--area",)))

    def test_the_dirty_tree_is_reported_first_when_the_test_files_option_needs_a_value(self):
        # #10411's table, row 5.
        self.assert_dirty_refusal_first(
            "--test-files needs a value", dict(extra=("--test-files",)))

    def test_the_dirty_tree_is_reported_first_for_an_unknown_option(self):
        # #10411's table, row 6.
        self.assert_dirty_refusal_first(
            "unknown option", dict(extra=("--no-such-option",)))

    def test_the_dirty_tree_is_reported_first_for_too_many_positional_arguments(self):
        # #10411's table, row 7.
        self.assert_dirty_refusal_first(
            "too many positional arguments", dict(extra=("one-too-many",)))

    def test_the_dirty_tree_is_reported_first_when_the_base_is_required(self):
        # #10411's table, row 8.
        self.assert_dirty_refusal_first(
            "<base> is required", dict(base="", claims=False))

    def test_the_dirty_tree_is_reported_first_when_the_sha_is_required(self):
        # #10411's table, row 9.
        self.assert_dirty_refusal_first(
            "<sha> is required", dict(sha="", claims=False))

    def test_the_dirty_tree_is_reported_first_when_the_filter_is_required(self):
        # #10411's table, row 10.
        self.assert_dirty_refusal_first(
            "<filter> is required", dict(filter="", claims=False))

    def test_the_dirty_tree_is_reported_first_when_the_test_files_list_is_required(self):
        # #10411's table, row 11.
        self.assert_dirty_refusal_first(
            "--test-files is REQUIRED", dict(test_files=()))

    def test_the_dirty_tree_is_reported_first_when_the_base_cannot_be_resolved(self):
        # #10411's table, row 12.  This one is a REPOSITORY check, not a
        # parse error, and it is the path a lane reaches most often with a
        # typo'd base.
        self.assert_dirty_refusal_first(
            "cannot resolve base", dict(base="no_such_base"))

    def test_the_dirty_tree_is_reported_first_when_a_test_side_file_is_not_tracked(self):
        # #10411's table, row 13.
        self.assert_dirty_refusal_first(
            "is not tracked in this tree", dict(test_files=("no_such_test.txt",)))

    def test_the_new_options_parse_errors_are_still_deferred_past_the_required_arguments(self):
        # The DEFERRED_ARG_ERROR mechanism still stands, and it still does
        # what #10410 shipped: the two NEW options' parse errors are reported
        # AFTER the required-argument checks, so an invocation that is wrong
        # in SEVERAL ways reports the other problem first.  It is no longer a
        # dirty-guard -- the dirty check is the FIRST refusal now (#10411) --
        # so this row pins the SHIPPED order it now stands for, and the row
        # beside it pins that the mechanism is still there.
        #
        # ⚠ GREEN ON THE BASE: this is the behaviour #10410 left behind.  It
        # is kept because #10411 does not ask for it to change: dropping the
        # deferral would flip the shipped clean-tree order.
        r = self.tool("", "", filter="", claims=False, extra=("--expect-base",))
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("<base> is required", o)
        self.assertNotIn("--expect-base needs a value", o)

    # -- the four paths that were still AHEAD of the DIRTY refusal (#10599) --
    #
    # #10411 moved the DIRTY-TREE refusal ahead of the 13 argument refusal
    # paths.  Four paths were still ahead of it, and #10599 names them: the
    # tool's own self-copy preamble (it cannot find itself, mktemp failed,
    # the copy failed) and the `--help` arm.
    #
    # ⚠ MEASURED, AND THE ISSUE'S TITLE IS STALE FOR `--help`: #10411 moved
    # the check above the WHOLE parse loop, so the `--help` arm already
    # FOLLOWED it -- the issue's own table says so ("`--help` | the DIRTY
    # refusal -- not the usage").  What the `--help` arm still got WRONG is
    # the other half: on a dirty tree it got the refusal INSTEAD of the
    # usage, so a caller who asked for help got no help.  The three preamble
    # exits were the residual: they are in the PARENT, which runs before the
    # child that holds the check exists.

    def assert_own_error_on_a_clean_tree(self, own_message, r):
        """On a CLEAN tree the path still reports its OWN error.

        With the bank's exit code: moving the dirty check does not change
        what a clean invocation is told.
        """
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn(own_message, o)
        self.assertNotIn("REFUSING to run", o)
        return o

    def assert_dirty_refusal(self, own_message, r):
        """On a DIRTY tree the CORRECTNESS refusal is what the caller is told.

        The path's own error is NOT what the caller is told -- exactly as on
        the 13 argument paths (#10411).
        """
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("REFUSING to run", o)
        self.assertIn("DIRTY", o)
        self.assertNotIn(own_message, o)
        return o

    def assert_dirty_refusal_first_on(self, own_message, run):
        """Both halves of one refusal path: clean tree, then dirty tree.

        `run` is called twice -- once with the tree clean and once with it
        dirty -- and must not touch the tree itself.
        """
        self.assert_own_error_on_a_clean_tree(own_message, run())
        (self.repo.root / "wip.txt").write_text("uncommitted work\n")
        before = self.manifest()
        dirty = run()
        o = self.assert_dirty_refusal(own_message, dirty)
        # And the lane's uncommitted work is still there, byte for byte.
        self.assertEqual(self.manifest(), before)
        self.assertTrue((self.repo.root / "wip.txt").exists())
        (self.repo.root / "wip.txt").unlink(missing_ok=True)
        return o

    def test_the_dirty_tree_is_reported_first_when_the_tool_cannot_make_its_copy(self):
        # #10599's path 2.  The tool copies itself out of the tree before it
        # runs, and the copy lives in $TMPDIR.  When the copy cannot be made
        # (a $TMPDIR that does not exist) the PARENT used to report "mktemp
        # failed" instead of the DIRTY refusal.  On a CLEAN tree the path
        # still reports its own error, with its own exit code.
        fix = self.add_fix()
        env = dict(self.env)
        env["TMPDIR"] = str(pathlib.Path(self._tmp.name) / "no-such-tmpdir")
        self.assert_dirty_refusal_first_on(
            "mktemp failed", lambda: self.tool(self.base, fix, env=env))

    def test_the_dirty_tree_is_reported_first_when_the_copy_fails(self):
        # #10599's path 3.  The copy itself can fail (here: a `cp` that exits
        # non-zero), and the PARENT used to report "copy failed" instead of
        # the DIRTY refusal.  On a CLEAN tree the path still reports its own
        # error, with its own exit code.
        fix = self.add_fix()
        bindir = pathlib.Path(self._tmp.name) / "shim"
        bindir.mkdir()
        (bindir / "cp").write_text("#!/bin/sh\nexit 1\n")
        (bindir / "cp").chmod(0o755)
        env = dict(self.env)
        env["PATH"] = str(bindir) + os.pathsep + env["PATH"]
        self.assert_dirty_refusal_first_on(
            "copy failed", lambda: self.tool(self.base, fix, env=env))

    def test_the_dirty_tree_is_reported_first_when_the_tool_cannot_find_itself(self):
        # #10599's path 1.  The tool cannot find its own script: the shell
        # resolved it, but the tool cannot stat it.  The PARENT used to report
        # that instead of the DIRTY refusal.  On a CLEAN tree the path still
        # reports its own error, with its own exit code.
        fix = self.add_fix()
        self.assert_dirty_refusal_first_on(
            "cannot find my own script",
            lambda: self.tool_sourced(self.base, fix))

    def assert_dirty_refusal_then_usage(self, r):
        """On a DIRTY tree the refusal comes FIRST and the usage FOLLOWS it.

        A caller that asks for the usage gets it -- after the refusal that
        tells it its work is at risk, never instead of it.
        """
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("REFUSING to run", o)
        self.assertIn("DIRTY", o)
        self.assertIn("usage: scripts/fail_without.sh", o)
        self.assertLess(o.index("REFUSING to run"),
                        o.index("usage: scripts/fail_without.sh"),
                        "the DIRTY refusal must come BEFORE the usage")
        return o

    def test_the_help_arm_reports_the_dirty_tree_and_then_the_usage(self):
        # #10599's path 4.  `--help` asks for the usage and exits 2.  It used
        # to sit in the parse loop, so on a DIRTY tree the usage REPLACED the
        # DIRTY refusal: a caller who asked for help got no help, and the
        # refusal that protects its work went unreported.  The arm now sets
        # DEFERRED_HELP, so the usage is printed AFTER the refusal.
        fix = self.add_fix()
        # (1) On a CLEAN tree the usage is printed and the exit code is 2 --
        # exactly as before, and no refusal.
        clean = self.tool(self.base, fix, extra=("--help",))
        co = self.out(clean)
        self.assertEqual(clean.returncode, 2, co)
        self.assertIn("usage: scripts/fail_without.sh", co)
        self.assertNotIn("REFUSING to run", co)
        # (2) On a DIRTY tree the CORRECTNESS refusal comes FIRST and the
        # usage follows it.
        (self.repo.root / "wip.txt").write_text("uncommitted work\n")
        before = self.manifest()
        dirty = self.tool(self.base, fix, extra=("--help",))
        self.assert_dirty_refusal_then_usage(dirty)
        # And the lane's uncommitted work is still there, byte for byte.
        self.assertEqual(self.manifest(), before)
        self.assertTrue((self.repo.root / "wip.txt").exists())
        (self.repo.root / "wip.txt").unlink(missing_ok=True)

    # -- the mutation legs for the four paths (#10599) ------------------------

    def test_the_preamble_rows_are_red_when_the_parent_does_not_ask_the_tree_first(self):
        # M10: the parent's three failures report their OWN error without
        # asking the tree first -- the state #10599 measured.  Every row that
        # pins the order must be RED under it, or those rows do not
        # discriminate.
        fix = self.add_fix()
        mutant = self.mutant_repl(PARENT_DIRTY_CHECK_MUTATION, "", expect_n=3)
        bindir = pathlib.Path(self._tmp.name) / "shim"
        bindir.mkdir()
        (bindir / "cp").write_text("#!/bin/sh\nexit 1\n")
        (bindir / "cp").chmod(0o755)
        broken_tmp = dict(self.env)
        broken_tmp["TMPDIR"] = str(pathlib.Path(self._tmp.name) / "no-such-tmpdir")
        broken_cp = dict(self.env)
        broken_cp["PATH"] = str(bindir) + os.pathsep + self.env["PATH"]
        legs = (
            ("mktemp failed",
             lambda: self.tool(self.base, fix, env=broken_tmp, script=mutant)),
            ("copy failed",
             lambda: self.tool(self.base, fix, env=broken_cp, script=mutant)),
            ("cannot find my own script",
             lambda: self.tool_sourced(self.base, fix, script=mutant)),
        )
        for own, run in legs:
            with self.subTest(path=own):
                (self.repo.root / "wip.txt").write_text("uncommitted work\n")
                r = run()
                o = self.out(r)
                # The mutant reports its OWN error on a dirty tree, so the
                # row that pins the order is RED under it.
                self.assertNotIn("REFUSING to run", o)
                self.assertIn(own, o)
                (self.repo.root / "wip.txt").unlink(missing_ok=True)

    def test_the_help_row_is_red_when_the_help_arm_prints_the_usage_again(self):
        # M11: the `--help` arm prints the usage and exits 2 in the parse
        # loop -- the state #10599 measured.  The row that pins the order
        # must be RED under it.
        fix = self.add_fix()
        mutant = self.mutant_repl(DEFERRED_HELP_MUTATION, "usage; exit 2")
        (self.repo.root / "wip.txt").write_text("uncommitted work\n")
        r = self.tool(self.base, fix, extra=("--help",), script=mutant)
        with self.assertRaises(AssertionError):
            self.assert_dirty_refusal_then_usage(r)
        (self.repo.root / "wip.txt").unlink(missing_ok=True)

    # -- the `[ FAIL ] ` row format is the repo's own ------------------------

    def test_the_fail_row_format_is_the_harness_own_format(self):
        # The repo's harness prints a failing row as "[ FAIL ] Suite.name"
        # (tests/test_main.cpp).  That convention exists in THREE copies:
        # the harness's own print, this file's fake runner, and the tool's
        # parser.  Nothing tied the two copies to the harness, so the suite
        # would stay green if the harness's format drifted away from them.
        #
        # ⚠ WHAT THE DRIFT WOULD COST, MEASURED (rev-n126): a tool whose
        # parser stops reading the repo's format REFUSES every legitimate
        # invocation, so the drift is FAIL-CLOSED -- it is a drift RISK, not
        # a false-acceptance hole.
        problems = fail_format_mismatches(
            (SCRIPTS / "fail_without.sh").read_text(),
            TEST_MAIN.read_text(),
            FAKE_RUNNER)
        self.assertEqual(problems, [], "\n".join(problems))
        # NEGATIVE CONTROL: the comparison must be able to DETECT a
        # difference, or this row is vacuous.  A harness that printed a
        # stock gtest's format has to make it fail.
        drifted = TEST_MAIN.read_text().replace("[ FAIL ] ", "[  FAILED  ] ")
        self.assertNotEqual(
            fail_format_mismatches(
                (SCRIPTS / "fail_without.sh").read_text(), drifted, FAKE_RUNNER),
            [],
            "the comparison cannot see a harness that stopped printing "
            "'[ FAIL ] ', so the row above is vacuous")

    # -- the $TMPDIR hygiene ------------------------------------------------

    def test_an_early_exit_leaves_no_copy_of_the_tool_in_tmpdir(self):
        # The tool copies itself out of the tree and re-execs the copy, and
        # the copy is removed by the EXIT trap.  The trap used to be armed
        # AFTER the argument checks, so every early refusal dropped a 20 KB
        # copy into $TMPDIR (MEASURED: #10404).
        #
        # ⚠ This row must NOT look in the test's own temporary directory:
        # git_env() puts TMPDIR there and TemporaryDirectory.cleanup()
        # removes whatever landed in it, so a row that looked there would
        # pass VACUOUSLY.  The tool is therefore run with a TMPDIR this row
        # controls and inspects.
        tmpdir = pathlib.Path(self._tmp.name) / "tmpdir"
        tmpdir.mkdir()
        env = dict(self.env)
        env["TMPDIR"] = str(tmpdir)
        fix = self.add_fix()
        # An EARLY exit: the base does not resolve, so the tool refuses
        # before it touches anything.
        r = self.tool("no_such_base", fix, env=env)
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        leftovers = sorted(p.name for p in tmpdir.glob("fail_without.*"))
        self.assertEqual(leftovers, [],
                         "the tool left a copy of itself in $TMPDIR after an "
                         "early exit: %s" % leftovers)

    # -- the RANGE form ------------------------------------------------------

    def test_a_two_commit_stack_is_measured_as_a_range(self):
        # The shape the range form exists for: a fix that CREATES a test-side
        # file and a fix-forward that MODIFIES that same file (the #10687
        # stack).  Reverting the fix ALONE is a modify/delete conflict, so
        # the single-commit form cannot measure this stack -- and it must say
        # so (exit 2, UNMEASURED) rather than report a proof.
        self.use_stack_rows()
        fix, tip = self.add_stack()
        before = self.manifest()

        single = self.tool(self.base, fix, test_files=("stack_test.txt",))
        o = self.out(single)
        self.assertEqual(single.returncode, 2, o)
        self.assertIn("UNMEASURED", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)
        # A refused run must leave the worktree exactly as it was.
        self.assertEqual(self.manifest(), before)

        # The RANGE form measures it: base RED, tip GREEN.  The lane's FIRST
        # REVIEWED COMMIT is named, because a range of more than one commit
        # is only CERTIFIED when the tool can check the range's extent
        # against the stack the lane claims.
        r = self.tool(self.base, "%s..%s" % (self.base, tip),
                      test_files=("stack_test.txt",),
                      extra=("--expect-first-reviewed-commit", fix))
        o = self.assert_proof_held(r)
        self.assertIn("fix range:", o)
        # The row that went RED is reported BY NAME.
        self.assertIn("the row that went RED: Suite.row", o)
        # And the worktree is exactly as it was found.
        self.assertEqual(self.manifest(), before)

    def test_a_range_that_does_not_measure_is_unmeasured(self):
        # A range whose revert CONFLICTS -- here the stack's tip is followed
        # by a commit that touches the file the stack's fix created, so the
        # range cannot be reverted onto the tree.  The three-way exit is the
        # contract: 0 = the proof held, 1 = it did not, 2 = UNMEASURED.  A
        # range that cannot be measured is UNMEASURED, and it must not be
        # reported as a proof.
        self.use_stack_rows()
        fix, tip = self.add_stack()
        # A commit AFTER the stack's tip that modifies the file the stack's
        # fix created: the range's revert is now a modify/delete conflict.
        self.repo.write("stack_test.txt", "changed after the stack\n")
        self.repo.commit("after the stack\n\n" + WANT, ["stack_test.txt"])
        before = self.manifest()
        r = self.tool(self.base, "%s..%s" % (self.base, tip),
                      test_files=("stack_test.txt",))
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("UNMEASURED", o)
        self.assertIn("the revert ERRORED", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)
        self.assertEqual(self.manifest(), before)

    def test_a_malformed_range_is_refused(self):
        # A range this tool does not measure is REFUSED, not guessed at.
        # The three-dot form is git's SYMMETRIC DIFFERENCE and the one-dot
        # forms are not ranges at all.
        fix = self.add_fix()
        for bad in ("%s...%s" % (self.base, fix), "%s.." % self.base,
                    "..%s" % fix):
            with self.subTest(range=bad):
                r = self.tool(self.base, bad)
                o = self.out(r)
                self.assertEqual(r.returncode, 2, o)
                self.assertIn("is not a range this tool can measure", o)
                self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)

    def test_a_range_that_reaches_back_over_an_ancestor_is_misclaimed(self):
        # A range whose LEFT end is merely an ANCESTOR of the stack's first
        # commit is not the base the lane claimed: the base leg would
        # measure a tree the lane did not start from.  Here the base
        # ARGUMENT and --expect-base still name the lane's base, so the
        # range's own left end disagrees with them, and that disagreement
        # is refused.  (The shape where all THREE names agree on the
        # ancestor is the next row: nothing in the repository tells the
        # tool which commit the lane reviewed, so the lane has to name it.)
        self.use_stack_rows()
        fix, tip = self.add_stack()
        older = self.repo.out("rev-parse", "HEAD~3")
        r = self.tool(self.base, "%s..%s" % (older, tip),
                      test_files=("stack_test.txt",))
        self.assert_misclaimed(r, "not the range's LEFT end")

    def test_a_range_whose_base_is_an_ancestor_of_the_stack_is_not_certified(self):
        # The ANCESTOR hole (MEASURED, rev-n131): all THREE names agree on
        # the ancestor -- the base argument, --expect-base and the range's
        # own left end -- so the three consistency checks pass, and the
        # range that is measured and CERTIFIED is WIDER than the lane's
        # stack: it reaches back over a commit the lane never reviewed.
        #
        # The lane's REAL base refuses the same proof (the unreviewed
        # commit applied the marker, so the honest base leg is GREEN), so
        # the ancestor leg certifies a proof about a tree the lane never
        # started from.  The tool must NOT certify it.
        ancestor, real_base, first, tip = self.add_ancestor_stack()
        honest = self.tool(real_base, "%s..%s" % (real_base, tip))
        o = self.out(honest)
        self.assertEqual(honest.returncode, 1, o)
        self.assertIn("the base leg was NOT RED", o)

        r = self.tool(ancestor, "%s..%s" % (ancestor, tip))
        o = self.out(r)
        self.assertEqual(r.returncode, 3, o)
        self.assertIn("MISCLAIMED", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)

    def test_a_range_whose_base_is_an_ancestor_is_misclaimed_when_the_first_reviewed_commit_is_named(self):
        # The same ancestor hole, with the lane's FIRST REVIEWED COMMIT
        # named: the range's left end is then checked against that commit's
        # PARENT (the rule docs/ops/review-contract.md check 12 states), and
        # the ancestor is not that parent -- so it is REFUSED, by name.
        ancestor, real_base, first, tip = self.add_ancestor_stack()
        r = self.tool(ancestor, "%s..%s" % (ancestor, tip),
                      extra=("--expect-first-reviewed-commit", first))
        self.assert_misclaimed(r, "not the PARENT of the first reviewed commit")

    def test_a_range_of_more_than_one_commit_is_not_certified_without_the_first_reviewed_commit(self):
        # The tool does not certify a proof about a range whose EXTENT the
        # caller chose: the base and the extent slide together, so a range
        # that reaches back over a commit the lane never reviewed would be
        # measured -- and certified -- against a tree the lane never
        # started from (MEASURED, rev-n131).  The legs are still measured
        # and printed; only the CERTIFICATE is withheld.
        self.use_stack_rows()
        fix, tip = self.add_stack()
        r = self.tool(self.base, "%s..%s" % (self.base, tip),
                      test_files=("stack_test.txt",))
        o = self.out(r)
        self.assertEqual(r.returncode, 3, o)
        self.assertIn("MISCLAIMED", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)
        # The measurement itself is real and printed: both legs ran.
        self.assertRegex(o, r"base leg:\s+RED")
        self.assertRegex(o, r"tip leg:\s+GREEN")

    def test_the_first_reviewed_commit_claim_is_refused_in_the_single_commit_form(self):
        # A claim the tool cannot CHECK must not be silently dropped: the
        # single-commit form derives its base from the fix, so there is no
        # range whose extent the claim could pin.  It is REFUSED (exit 2),
        # not ignored.
        fix = self.add_fix()
        r = self.tool(self.base, fix,
                      extra=("--expect-first-reviewed-commit", fix))
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("only meaningful in the RANGE form", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)

    def test_the_range_row_is_red_when_the_range_is_reverted_as_one_commit(self):
        # M12: the range form that reverts only the range's RIGHT end.  That
        # leaves the rest of the stack in place, so the base leg measures a
        # tree that still has most of the stack -- and the row that pins the
        # range form must be RED under it.  The mutation is the range
        # branch's own assignment, so it is range-specific: the
        # single-commit rows stay green under it.
        self.use_stack_rows()
        fix, tip = self.add_stack()
        mutant = self.mutant_repl(RANGE_REVERT_MUTATION,
                                  RANGE_REVERT_REPLACEMENT)
        r = self.tool(self.base, "%s..%s" % (self.base, tip),
                      test_files=("stack_test.txt",), script=mutant,
                      extra=("--expect-first-reviewed-commit", fix))
        with self.assertRaises(AssertionError):
            self.assert_proof_held(r)

    def test_the_union_row_is_red_when_the_range_file_set_becomes_the_net_diff(self):
        # M13: the union over the range's commits replaced by the range's
        # NET DIFF.  g.txt is touched by the range's FIRST commit and
        # restored to its base content by its SECOND, so the net diff
        # MISSES it while the union has it.  With a PARTIAL revert (the
        # range's RIGHT end only) g.txt is left at the middle value: the
        # union guard refuses it (exit 2) and the net-diff guard does not
        # (the tool would certify), so this row is RED under the net-diff
        # mutation.
        base, fix, tip = self.add_restored_file_stack()
        mutant = self.mutant_repl(RANGE_REVERT_MUTATION,
                                  RANGE_REVERT_REPLACEMENT)
        r = self.tool(base, "%s..%s" % (base, tip), script=mutant,
                      extra=("--expect-first-reviewed-commit", fix))
        with self.assertRaises(AssertionError):
            self.assert_proof_held(r)

    def test_the_created_by_the_range_row_is_red_when_that_branch_is_dropped(self):
        # The 'created by the range' branch: a file the range CREATED must
        # be absent from the index AND the worktree after the revert.  The
        # fixture is a range that creates ephemeral.txt and then deletes it
        # again, and a mutation that leaves an UNTRACKED copy behind --
        # `git diff` does not see an untracked path, so the union guard
        # cannot catch that state and this branch is the only guard that
        # can.  The row is RED when the branch is dropped, because the tool
        # would then certify a base leg that still carried the leftover.
        base, fix, tip = self.add_created_and_deleted_stack()
        mutant = self.mutant_repl(CREATED_LEAK_MUTATION,
                                  CREATED_LEAK_REPLACEMENT)
        r = self.tool(base, "%s..%s" % (base, tip), script=mutant,
                      extra=("--expect-first-reviewed-commit", fix))
        o = self.out(r)
        self.assertEqual(r.returncode, 2, o)
        self.assertIn("created by the range", o)
        self.assertNotIn("THE FAIL-WITHOUT PROOF HELD", o)

    # -- the mutation legs --------------------------------------------------

    def test_the_tip_exit_row_is_red_when_the_exit_check_is_removed(self):
        # M14: a tool that reads the rows and ignores the run's exit status.
        fix = self.add_fix()
        env = dict(self.env)
        env["BEZEL_TEST_EXIT"] = "1"
        mutant = self.mutant_repl(TIP_EXIT_MUTATION, TIP_EXIT_REPLACEMENT)
        r = self.tool(self.base, fix, env=env, script=mutant)
        with self.assertRaises(AssertionError):
            self.assertNotEqual(r.returncode, 0)

    def test_the_base_exit_row_is_red_when_the_exit_check_is_removed(self):
        # M15: the mirror of M14, on the base leg.
        fix = self.add_fix()
        env = dict(self.env)
        env["BEZEL_TEST_EXIT"] = "0"
        mutant = self.mutant_repl(BASE_EXIT_MUTATION, BASE_EXIT_REPLACEMENT)
        r = self.tool(self.base, fix, env=env, script=mutant)
        with self.assertRaises(AssertionError):
            self.assertNotEqual(r.returncode, 0)

    def test_the_second_binary_row_is_red_when_the_section_sum_is_removed(self):
        # M16: a tool that reads only the LAST summary of the whole log, so a
        # green binary that runs after the red one hides the red one.
        fix = self.add_fix()
        env = dict(self.env)
        env["BEZEL_TEST_SECOND_SECTION"] = "green"
        env["BEZEL_TEST_NESTED_SUMMARY"] = "1"
        mutant = self.mutant(SECTION_SUM_MUTATION)
        r = self.tool(self.base, fix, env=env, script=mutant)
        with self.assertRaises(AssertionError):
            self.assert_proof_held(r)

    def test_the_missing_section_row_is_red_when_the_check_is_removed(self):
        # M17: a tool that certifies from half a log.
        fix = self.add_fix()
        env = dict(self.env)
        env["BEZEL_TEST_SECOND_SECTION"] = "dies"
        mutant = self.mutant_repl(MISSING_SECTION_MUTATION, "", expect_n=2)
        r = self.tool(self.base, fix, env=env, script=mutant)
        with self.assertRaises(AssertionError):
            self.assertEqual(r.returncode, 2, self.out(r))

    def test_the_no_op_row_is_red_when_the_landing_check_is_removed(self):
        fix = self.add_empty_fix()
        mutant = self.mutant(LANDING_CHECK_MUTATION)
        r = self.tool(self.base, fix, script=mutant)
        # The shipped tool's verdict for this leg is UNMEASURED; the mutant
        # must NOT reach it, so the row that pins it is RED under the mutant.
        with self.assertRaises(AssertionError):
            self.assert_no_op_is_unmeasured(r)

    def test_the_zero_test_row_is_red_when_the_fail_closed_is_removed(self):
        fix = self.add_fix()
        mutant = self.mutant(ZERO_TEST_MUTATION)
        r = self.tool(self.base, fix, filter="ZeroTests", script=mutant)
        with self.assertRaises(AssertionError):
            self.assert_zero_tests_is_unmeasured(r)

    def test_the_expected_row_row_is_red_when_the_value_check_is_removed(self):
        # M4: a tool that checks the expected row's PRESENCE (it is a
        # required argument) but not its VALUE.
        fix = self.add_fix()
        mutant = self.mutant(EXPECTED_ROW_MUTATION)
        r = self.tool(self.base, fix, filter="Suite.",
                      test_files=("new_test.txt", "added_by_fix.txt"),
                      expect_row="Suite.new_row", script=mutant)
        with self.assertRaises(AssertionError):
            self.assert_misclaimed(r, "Suite.new_row")

    def test_the_wrong_base_row_is_red_when_the_base_value_check_is_removed(self):
        # M3: a tool that checks the base argument's PRESENCE but not its
        # VALUE -- the exact hole #10404 measured.
        fix = self.add_fix()
        ancient = self.an_older_ancestor()
        mutant = self.mutant(BASE_VALUE_MUTATION)
        r = self.tool(ancient, fix, expect_base=ancient, script=mutant)
        with self.assertRaises(AssertionError):
            self.assert_misclaimed(r, "not the fix's parent")

    def test_the_leak_row_is_red_when_the_early_trap_is_removed(self):
        # M5: the tool without the early EXIT trap -- the state #10404
        # measured, in which every early refusal drops a copy of the tool
        # into $TMPDIR.
        tmpdir = pathlib.Path(self._tmp.name) / "tmpdir_mutant"
        tmpdir.mkdir()
        env = dict(self.env)
        env["TMPDIR"] = str(tmpdir)
        fix = self.add_fix()
        mutant = self.mutant(EARLY_TRAP_MUTATION)
        r = self.tool("no_such_base", fix, env=env, script=mutant)
        leftovers = sorted(p.name for p in tmpdir.glob("fail_without.*"))
        with self.assertRaises(AssertionError):
            self.assertEqual(leftovers, [],
                             "the mutant left no copy behind, so the row that "
                             "pins the early trap does not discriminate")

    def test_the_bare_form_row_is_red_when_the_form_check_is_removed(self):
        # M6: a tool that ACCEPTS the bare form -- the banked tool's
        # behaviour, and the defect #10410 names.  The faking input must be
        # certified by the mutant, or the row that pins the form check does
        # not discriminate.
        self.use_rows_with_another_suite()
        fix = self.add_fix()
        mutant = self.mutant(BARE_FORM_MUTATION)
        r = self.tool(self.base, fix, filter="row",
                      test_files=("new_test.txt", "added_by_fix.txt"),
                      expect_row="new_row", script=mutant)
        with self.assertRaises(AssertionError):
            self.assertEqual(r.returncode, 2, self.out(r))

    def test_the_dirty_rows_are_red_when_the_dirty_check_comes_after_the_argument_checks(self):
        # M9: the DIRTY-TREE REFUSAL moved BACK to where the banked tool had
        # it -- after the argument checks.  That is the state #10411 measured:
        # 10 of the 13 reachable refusal paths reported their OWN error
        # instead of the DIRTY refusal.  Every row that pins the order must be
        # RED under it, or those rows do not discriminate.
        #
        # ⚠ This row REPLACES the M7 row ("the parse errors come first"),
        # which no longer discriminates: the dirty check is now the FIRST
        # refusal, so restoring the in-parse-loop refusal no longer masks it.
        # The property M7 pinned is now implied by a stronger one.
        fix = self.add_fix()
        mutant = self.mutant_repl(DIRTY_ORDER_MUTATION, move_the_dirty_check_back)
        for label, own, kwargs, masked in MASKED_REFUSAL_PATHS:
            with self.subTest(path=label):
                base, sha, tk = self.refusal_args(fix, kwargs)
                (self.repo.root / "wip.txt").write_text("uncommitted work\n")
                r = self.tool(base, sha, script=mutant, **tk)
                o = self.out(r)
                self.assertNotIn("REFUSING to run", o)
                self.assertIn(own, o)
                (self.repo.root / "wip.txt").unlink(missing_ok=True)

    def test_the_deferred_order_row_is_red_when_the_parse_errors_come_first(self):
        # M7, kept for the property it still pins: the two NEW options' parse
        # errors are DEFERRED past the required-argument checks, so an
        # invocation that is wrong in several ways reports the other problem
        # first.  The mutant restores the in-parse-loop refusal, and the row
        # that pins the deferral must be RED under it.
        mutant = self.mutant_repl(DEFERRED_ORDER_MUTATION,
                                   r'die2 "\1 needs a value"', expect_n=2)
        r = self.tool("", "", filter="", claims=False, extra=("--expect-base",),
                      script=mutant)
        o = self.out(r)
        with self.assertRaises(AssertionError):
            self.assertEqual(r.returncode, 2, o)
            self.assertIn("<base> is required", o)
            self.assertNotIn("--expect-base needs a value", o)

    def test_the_fail_format_row_is_red_when_the_tool_stops_reading_the_harness_format(self):
        # M8: a tool whose parser reads only a stock gtest's format -- the
        # state the tool's FIRST version was in, and the drift the static row
        # exists to catch.
        mutant = self.mutant(FAIL_FORMAT_MUTATION)
        problems = fail_format_mismatches(
            pathlib.Path(mutant).read_text(), TEST_MAIN.read_text(), FAKE_RUNNER)
        with self.assertRaises(AssertionError):
            self.assertEqual(problems, [], "\n".join(problems))


if __name__ == "__main__":
    unittest.main()
