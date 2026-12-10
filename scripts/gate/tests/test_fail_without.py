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
red=0
green=0
while read -r name needs file; do
  [ -n "$name" ] || continue
  case "$name" in
    *"$filter"*) ;;
    *) continue ;;
  esac
  [ -f "$file" ] || continue
  echo "[ RUN  ] $name"
  if [ "$needs" = "fix" ] && ! grep -q '^FIXED$' fix.txt 2>/dev/null; then
    echo "[ FAIL ] $name"
    red=$((red + 1))
  else
    echo "[  OK  ] $name"
    green=$((green + 1))
  fi
done < rows.txt
echo "$green passed, $red failed"
if [ "$red" -gt 0 ]; then exit 1; fi
exit 0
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
    r'if \[ "\$b_n" -eq 0 \]; then.*?\nfi\n',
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

    # -- the mutation legs --------------------------------------------------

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
