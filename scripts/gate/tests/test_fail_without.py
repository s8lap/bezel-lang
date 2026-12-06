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
  * a run leaves the worktree EXACTLY as it found it;
  * the row the lane names must be the row that goes RED (#10404's hole 2:
    a filter broad enough to cover a row the fix REPAIRS let a base-green
    new row through, and the shipped tool exited 0 on it);
  * the base must be the fix's own parent (#10404's hole 3: the shipped tool
    accepted ANY ancestor of the fix as the base and still exited 0);
  * an early exit leaves NO copy of the tool in $TMPDIR (#10404: the EXIT
    trap was armed after the early refusals, so every one of them dropped a
    20 KB copy there).

Every row that pins a guard is also run against a MUTANT of the shipped tool
in which that guard is removed, so the row is RED under a plausible wrong fix
rather than only GREEN under the shipped one.
"""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env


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


if __name__ == "__main__":
    unittest.main()
