"""scripts/handback_check.sh's `ratchet-sweep` row (#10295).

The row runs scripts/ratchet_sweep.sh on the TREE UNDER REVIEW -- the
worktree that has the branch checked out -- so a RED ratchet is visible
before a reviewer is dispatched.  Three outcomes, and they must stay
distinct:

  PASS  the sweep is green on the tree under review.
  FAIL  a ratchet is RED there (a finding, not a note).
  WARN  the sweep COULD NOT MEASURE: a ratchet that cannot run refuses to
        report green -- check_internal_residual exits 2 when the tree's
        build/bezelc is stale or missing (#5011), and check_dangling_capture
        exits 2 when there is no compile database.  The sweep counts every
        non-zero exit as a RED, so a naive "FAIL on non-zero" would
        manufacture a false red out of a stale binary.  A refusal is
        neither PASS nor FAIL.

The sweep and the checkers the row re-runs to classify a RED are STUBS
here: the row must be exercised without a Bezel checkout and without a
70 s sweep.  What is under test is the row's own decision, not the
ratchets.
"""
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env, run

# The stub sweep: the table ratchet_sweep.sh prints, and its summary line.
SWEEP_GREEN = """#!/usr/bin/env bash
echo "check_ambiguous_ran_false                  PASS"
echo "check_internal_residual                    PASS"
echo "----"
echo "ratchet_sweep: 2/2 PASS"
"""

SWEEP_RED = """#!/usr/bin/env bash
echo "check_ambiguous_ran_false                  FAIL"
echo "      | ROSE: baseline 38, tree has 39 (+1)."
echo "check_internal_residual                    PASS"
echo "----"
echo "ratchet_sweep: 1 of 2 RED - do NOT launch a gate"
exit 1
"""

SWEEP_STALE = """#!/usr/bin/env bash
echo "check_ambiguous_ran_false                  PASS"
echo "check_internal_residual                    FAIL"
echo "      | check_internal_residual: build/bezelc is STALE (10 s older than src/x.cpp)."
echo "----"
echo "ratchet_sweep: 1 of 2 RED - do NOT launch a gate"
exit 1
"""

SWEEP_MIXED = """#!/usr/bin/env bash
echo "check_ambiguous_ran_false                  FAIL"
echo "      | ROSE: baseline 38, tree has 39 (+1)."
echo "check_internal_residual                    FAIL"
echo "      | check_internal_residual: build/bezelc is STALE (10 s older than src/x.cpp)."
echo "----"
echo "ratchet_sweep: 2 of 2 RED - do NOT launch a gate"
exit 1
"""

SWEEP_BROKEN = """#!/usr/bin/env bash
echo "ratchet_sweep: derived ZERO checks from scripts/gate_full_cycle.sh - refusing to report green" >&2
exit 1
"""

# The stub checkers.  A violation exits 1; a ratchet that cannot run refuses
# to report green and exits 2.
CHECK_VIOLATION = """#!/usr/bin/env python3
import sys
sys.stderr.write("check_ambiguous_ran_false: ROSE: baseline 38, tree has 39 (+1).\\n")
sys.exit(1)
"""

CHECK_STALE = """#!/usr/bin/env python3
import sys
sys.stderr.write("check_internal_residual: build/bezelc is STALE "
                 "(10 s older than src/x.cpp).\\n")
sys.exit(2)
"""

# The stub checker for the case where the sweep's RED is not a violation at
# all: a direct re-run is green, so the sweep's own 300 s per-check timeout
# (or a flake) is the only thing that produced it.
CHECK_GREEN = """#!/usr/bin/env python3
print("check_internal_residual: OK (total_internal_lines=0)")
"""


class HandbackCheckRatchetRowTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="handback-ratchet-")
        self.env = git_env(self._tmp.name)
        self.repo = Repo(self._tmp.name + "/repo", self.env)
        self.wt = self._tmp.name + "/lane-wt"

    def tearDown(self):
        self._tmp.cleanup()

    def _write(self, rel, text, mode=0o644):
        p = self.repo.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
        p.chmod(mode)

    def _lane(self, sweep, checkers=None):
        """A lane branch whose worktree holds the stub sweep (and checkers)."""
        self.repo.git("switch", "-q", "-c", "lane")
        self._write("scripts/ratchet_sweep.sh", sweep, 0o755)
        paths = ["scripts/ratchet_sweep.sh"]
        for name, text in (checkers or {}).items():
            self._write("scripts/%s.py" % name, text, 0o755)
            paths.append("scripts/%s.py" % name)
        self._write("src/sema/a.cpp", "int a;\n")
        paths.append("src/sema/a.cpp")
        self.repo.commit("fix #10295: the handback check runs the ratchet sweep\n\n"
                         + WANT, paths)
        tip = self.repo.out("rev-parse", "HEAD")
        # The branch must be checked out in its own worktree, and that
        # worktree must be CLEAN: the row measures the tip's tree.
        self.repo.git("switch", "-q", "main")
        self.repo.git("worktree", "add", "-q", self.wt, "lane")
        return tip

    def check(self, *args):
        return run("handback_check.sh", "lane", "--base", "main",
                   "--repo", str(self.repo.root), *args,
                   cwd=self.repo.root, env=self.env)

    def row(self, out):
        m = re.search(r"^(PASS|WARN|FAIL|SKIP)\s+ratchet-sweep\b.*$", out, re.M)
        self.assertIsNotNone(m, "no ratchet-sweep row in:\n%s" % out)
        return m.group(0)

    def test_green_sweep_passes(self):
        self._lane(SWEEP_GREEN)
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("PASS"), row)
        self.assertIn("2/2 PASS", row)

    def test_real_red_fails_and_names_the_ratchet(self):
        self._lane(SWEEP_RED, {"check_ambiguous_ran_false": CHECK_VIOLATION})
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("check_ambiguous_ran_false", row)
        self.assertIn("VIOLATION (exit 1)", r.stdout)
        self.assertIn("VERDICT: FAIL", r.stdout)

    def test_stale_bezelc_is_neither_pass_nor_fail(self):
        # The refusal must not manufacture a red: the tree is not certified,
        # but nothing was violated either.
        self._lane(SWEEP_STALE, {"check_internal_residual": CHECK_STALE})
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("could NOT measure", row)
        self.assertIn("check_internal_residual", r.stdout)
        self.assertNotIn("VERDICT: PASS\n", r.stdout)

    def test_unreproducible_red_is_not_manufactured_into_a_red(self):
        # The sweep's RED on check_internal_residual is not a violation: a
        # direct re-run is green, so the sweep's own 300 s per-check timeout
        # (or a flake) is all that produced it. That ratchet is not certified
        # -- but nothing was violated, so it is not a red either.
        self._lane(SWEEP_STALE, {"check_internal_residual": CHECK_GREEN})
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("could NOT measure", row)
        self.assertIn("did not reproduce", r.stdout)

    def test_a_red_and_a_refusal_are_reported_apart(self):
        # One real violation plus one refusal: the violation must still be a
        # FAIL, and the refusal must not be counted as a second red.
        self._lane(SWEEP_MIXED, {"check_ambiguous_ran_false": CHECK_VIOLATION,
                                 "check_internal_residual": CHECK_STALE})
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("1 RED on the tree under review: check_ambiguous_ran_false",
                      row)
        self.assertIn("check_internal_residual: refused to measure (exit 2)",
                      r.stdout)

    def test_a_sweep_that_measured_nothing_fails_closed(self):
        # A sweep that derived no checks measured nothing. It must never look
        # green.
        self._lane(SWEEP_BROKEN)
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("did not run", row)

    def test_no_worktree_cannot_measure(self):
        # No worktree has the branch checked out: there is no tree under
        # review to sweep, which is a state of its own, not a green.
        self.repo.git("switch", "-q", "-c", "lane")
        self._write("src/sema/a.cpp", "int a;\n")
        self.repo.commit("fix #10295: the handback check runs the ratchet sweep\n\n"
                         + WANT, ["src/sema/a.cpp"])
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("could not be swept", row)

    def test_a_branch_checked_out_nowhere_cannot_measure(self):
        # The branch exists but NO worktree has it checked out: there is no
        # tree under review at all, which is a state of its own, not a green.
        # (The pre-existing test_no_worktree_cannot_measure actually trips the
        # NEXT guard -- the repo root is itself a worktree, so the row finds
        # it and complains that the sweep script is not there -- so this arm
        # of the row had no test at all: rev-n29's note N2.)
        self.repo.git("switch", "-q", "-c", "lane")
        self._write("src/sema/a.cpp", "int a;\n")
        self.repo.commit("fix #10295: the handback check runs the ratchet sweep\n\n"
                         + WANT, ["src/sema/a.cpp"])
        self.repo.git("switch", "-q", "main")
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("no worktree has lane checked out", row)

    def test_dirty_worktree_cannot_measure(self):
        # A worktree with uncommitted changes is a DIFFERENT tree; measuring
        # it would be the wrong-tree measurement (runbook, Gate protocol 4).
        self._lane(SWEEP_GREEN)
        (pathlib.Path(self.wt) / "src" / "sema" / "a.cpp").write_text("int b;\n")
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("uncommitted changes", row)

    def test_the_row_does_not_touch_the_tree(self):
        # READ-ONLY: the row runs the sweep in the worktree, and the sweep
        # must not leave a mark on it.
        self._lane(SWEEP_GREEN)
        before = self.repo.out("-C", self.wt, "status", "--porcelain")
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(self.repo.out("-C", self.wt, "status", "--porcelain"),
                         before)


class RatchetSweepFailClosedTest(unittest.TestCase):
    """scripts/ratchet_sweep.sh's OWN contract: it fails closed.

    The `ratchet-sweep` row of handback_check.sh DELEGATES to the tree under
    review's own scripts/ratchet_sweep.sh, so the row's PASS is only as
    trustworthy as THAT sweep.  MEASURED by rev-n29: on a scratch branch that
    edits the sweep so an exit-2 refusal is no longer a RED, the row reported
    "PASS ratchet-sweep ratchet_sweep: 26/26 PASS" while two ratchets
    refused to measure.  That delegation is DELIBERATE -- a gate on that tree
    would do exactly the same -- but it makes the sweep's fail-closed exit
    code a contract worth PINNING, because the row cannot check it itself.

    The sweep is a GATE VERDICT PATH, so this lane must not change it (#10309
    owns that fix).  The contract is pinned here, next to the row that depends
    on it, and the sweep itself is left alone.
    """

    def test_the_sweep_fails_closed_when_a_checker_refuses_to_measure(self):
        with tempfile.TemporaryDirectory(prefix="ratchet-sweep-") as tmp:
            repo = pathlib.Path(tmp) / "repo"
            (repo / "scripts").mkdir(parents=True)
            sweep = repo / "scripts" / "ratchet_sweep.sh"
            shutil.copy2(SCRIPTS / "ratchet_sweep.sh", sweep)
            sweep.chmod(0o755)
            # The sweep DERIVES its check list from the gate, so the stub gate
            # names the one checker that will run.
            (repo / "scripts" / "gate_full_cycle.sh").write_text(
                "# stub gate: the sweep greps its check list out of this file\n"
                "python3 scripts/check_refuses_to_measure.py --strict\n")
            (repo / "scripts" / "check_refuses_to_measure.py").write_text(
                "#!/usr/bin/env python3\n"
                "import sys\n"
                "sys.stderr.write('check_refuses_to_measure: no usable bezelc "
                "found.\\n')\n"
                "sys.exit(2)\n")
            r = subprocess.run(["bash", "scripts/ratchet_sweep.sh"], cwd=repo,
                               capture_output=True, text=True, timeout=120)
            # A checker that CANNOT MEASURE must not leave the sweep green.
            self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
            self.assertIn("1 of 1 RED", r.stdout)
            self.assertNotIn("1/1 PASS", r.stdout)


if __name__ == "__main__":
    unittest.main()
