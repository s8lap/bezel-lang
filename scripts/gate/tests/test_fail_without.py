"""scripts/fail_without.sh, against throwaway repos.

The tool PERFORMS a lane's fail-without proof, so what is pinned here is not
"the script exists" but the four promises that make the proof impossible to
fake:

  * a revert that does NOT LAND is reported UNMEASURED (this is #10322's
    no-op: `git checkout <base> -- <the files the fix touched>` aborts the
    whole pathspec list when the fix ADDED a file, leaves `git status --short`
    EMPTY and changes nothing, so the row still passes);
  * a filter that matches ZERO tests is reported UNMEASURED, not RED (a leg
    with no row in it is not evidence);
  * a DIRTY tree is refused, because step 6 of the proof runs
    `git reset --hard HEAD` and would destroy the lane's uncommitted work;
  * a run leaves the worktree EXACTLY as it found it.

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
# when the fix is NOT in the worktree and GREEN when it is, and it reports the
# harness's own summary line ("N passed, M failed"), which is the contract
# scripts/fail_without.sh reads its verdict from.
FAKE_RUNNER = """#!/usr/bin/env bash
# The fake runner for scripts/fail_without.sh's tests.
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
echo "[ RUN      ] Suite.row"
if grep -q '^FIXED$' fix.txt 2>/dev/null; then
  echo "[  OK  ] Suite.row"
  echo "1 passed, 0 failed"
  exit 0
fi
echo "[  FAILED  ] Suite.row"
echo "0 passed, 1 failed"
exit 1
"""

# The two mutations.  Each removes ONE guard from the shipped tool, so the row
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


class FailWithoutTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="fail-without-")
        self.env = git_env(self._tmp.name)
        self.repo = Repo(self._tmp.name + "/repo", self.env)
        self._write_fake_runner()
        # The base commit: the test-side file the new row lives in, and the
        # marker the fake runner reads.
        self.repo.write("new_test.txt", "the new row\n")
        self.repo.write("fix.txt", "UNFIXED\n")
        self.repo.commit("base\n\n" + WANT, ["new_test.txt", "fix.txt"])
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
        added, so the fix's files cannot be reverted that way at all.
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

    # -- running the tool --------------------------------------------------

    def tool(self, base, sha, filter="Suite.row", test_files=("new_test.txt",),
             script=None, extra=()):
        s = str(SCRIPTS / "fail_without.sh") if script is None else script
        args = [s, base, sha, filter]
        for f in test_files:
            args += ["--test-files", f]
        args += list(extra)
        return subprocess.run(args, cwd=str(self.repo.root), env=self.env,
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


if __name__ == "__main__":
    unittest.main()
