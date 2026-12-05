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
import sys
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env, run


# The ERE a script uses to recognise a ratchet identity, EXTRACTED and never
# hard-coded: the ERE is the thing under test, so naming it here would make
# the rows assert the CURRENT text instead of the RELATION between the two
# copies.  Both scripts spell it the same way -- a single-quoted ERE handed to
# `grep -qE` -- so the extraction is anchored on that, and on the two field
# names the shape is made of.
def identity_predicate(path):
    """The ERE `path` recognises a ratchet identity by, or None."""
    text = path.read_text(encoding="utf-8", errors="replace")
    for m in re.finditer(r"grep -qE '([^']*)'", text):
        ere = m.group(1)
        if "tree=" in ere and "checker=" in ere:
            return ere
    return None


def ere_accepts(ere, text):
    """Does the REAL `grep -E` accept `text` under `ere`?  The scripts' own tool.

    The row and the sweep both ask with `grep -qE`, so the question is asked
    with `grep -qE` too: a regex dialect this file re-implemented could
    disagree with the tool the scripts actually run.
    """
    r = subprocess.run(["grep", "-qE", ere], input=text,
                       capture_output=True, text=True, timeout=60)
    return r.returncode == 0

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
#
# It prints the ratchet identity, and it MUST: #10365 made a checker that
# exits 0 without an identity a RED in the sweep, so a GREEN checker in this
# repo carries the identity -- every checker the gate runs does (see
# scripts/gate/tests/test_ratchet_identity.py).  A stub that printed a green
# verdict naming no tree was the identity-less class, not "a flake that did
# not reproduce", and the row now classifies that class as a violation
# (#10375).  The stub was written before #10365 and is corrected here.
CHECK_GREEN = """#!/usr/bin/env python3
print("check_internal_residual: OK (total_internal_lines=0) [tree=/tmp/stub @ abc1234567 checker=0123456789ab dirty=no]")
"""

# The stub checker for #10365's RED class: it exits 0 but prints NO ratchet
# identity, so its verdict names no tree.  The sweep calls that RED.
CHECK_NO_IDENTITY = """#!/usr/bin/env python3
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


class RatchetIdentityRedClassTest(unittest.TestCase):
    """#10375: the row must AGREE with the sweep about the identity-less RED.

    The sweep has TWO RED classes: the checker exited non-zero, and the
    checker exited ZERO but printed NO ratchet identity, so its verdict names
    no tree (#10365).  The second class has rc2 == 0 on a direct re-run, so a
    row that classified a RED by its exit code alone read it as "refused to
    measure" and reported a WARN -- while the SWEEP reported a RED, and
    scripts/pregate.sh judges the sweep by its exit code, so the gate refused
    to launch.  A protection that reports green-ish to a reviewer and red to
    the gate is the shape this family keeps paying for.

    These rows run the REAL sweep and the REAL row over the SAME synthetic
    tree, so what they pin is the AGREEMENT itself: a sweep RED must be a row
    FAIL and a sweep PASS must be a row PASS.  A change to the identity shape
    in one place and not the other turns them red -- which is how the row's
    copy of the sweep's predicate is kept in step with the sweep's.
    """

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="handback-ratchet-id-")
        self.env = git_env(self._tmp.name)
        self.repo = Repo(self._tmp.name + "/repo", self.env)
        self.wt = self._tmp.name + "/lane-wt"

    def tearDown(self):
        self._tmp.cleanup()

    def _lane(self, checker_text, gate_text=None, extra=None):
        """A lane branch whose worktree holds the REAL sweep and one stub checker.

        The sweep DERIVES its check list from the gate, so the stub gate names
        the one checker that will run.
        """
        scripts = self.repo.root / "scripts"
        scripts.mkdir(parents=True, exist_ok=True)
        self.repo.git("switch", "-q", "-c", "lane")
        shutil.copy2(SCRIPTS / "ratchet_sweep.sh", scripts / "ratchet_sweep.sh")
        (scripts / "ratchet_sweep.sh").chmod(0o755)
        (scripts / "gate_full_cycle.sh").write_text(
            gate_text or
            ("# stub gate: the sweep greps its check list out of this file\n"
             "python3 scripts/check_probe.py --strict\n"))
        (scripts / "check_probe.py").write_text(checker_text)
        paths = ["scripts/ratchet_sweep.sh", "scripts/gate_full_cycle.sh",
                 "scripts/check_probe.py"]
        for name, text in (extra or {}).items():
            (scripts / name).write_text(text)
            paths.append("scripts/%s" % name)
        self.repo.commit(
            "fix #10375: the row agrees with the sweep about the identity-less RED"
            "\n\n" + WANT,
            paths)
        self.repo.git("switch", "-q", "main")
        self.repo.git("worktree", "add", "-q", self.wt, "lane")

    def sweep(self):
        return subprocess.run(["bash", "scripts/ratchet_sweep.sh"], cwd=self.wt,
                              capture_output=True, text=True, timeout=300)

    def check(self):
        return run("handback_check.sh", "lane", "--base", "main",
                   "--repo", str(self.repo.root), cwd=self.repo.root, env=self.env)

    def row(self, out):
        m = re.search(r"^(PASS|WARN|FAIL|SKIP)\s+ratchet-sweep\b.*$", out, re.M)
        self.assertIsNotNone(m, "no ratchet-sweep row in:\n%s" % out)
        return m.group(0)

    def test_a_checker_that_printed_no_identity_is_a_violation_not_a_warning(self):
        self._lane("#!/usr/bin/env python3\n"
                   "print('check_probe: OK (count=0)')\n")
        # The sweep calls it RED ...
        s = self.sweep()
        self.assertEqual(s.returncode, 1, s.stdout + s.stderr)
        self.assertIn("1 of 1 RED", s.stdout)
        # ... and the row must call it a FAIL, not a WARN.
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("check_probe", row)
        self.assertIn("NO ratchet identity", r.stdout)

    def test_a_checker_that_printed_the_identity_still_passes(self):
        # The control row: the row above is not a blanket FAIL.  A checker
        # that prints the identity in the module's shape is PASS in the sweep
        # and PASS in the row -- and if the shape ever moves, the sweep REDs
        # this checker and this row goes red with it.
        self._lane("#!/usr/bin/env python3\n"
                   "print('check_probe: OK (count=0) [tree=/tmp/stub @ abc1234567"
                   " checker=0123456789ab dirty=no]')\n")
        s = self.sweep()
        self.assertEqual(s.returncode, 0, s.stdout + s.stderr)
        self.assertIn("1/1 PASS", s.stdout)
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("PASS"), row)

    def test_a_checker_whose_shape_the_sweep_rejects_is_a_violation_not_a_warning(self):
        # THE DECISIVE DIRECTION (#10381).  A checker whose verdict carries an
        # identity in a shape the SWEEP does not accept: the sweep cannot trace
        # that verdict to a tree, so it calls the checker RED, and the row must
        # call it a FAIL too.
        #
        # `dirty=maybe` is the probe ON PURPOSE: it is the ONE TOKEN past the
        # boundary of the predicate both copies hold, so it is exactly what a
        # copy loosened by one token starts to accept.  If the ROW's copy is
        # looser than the sweep's, the row says WARN where the sweep says RED
        # -- the sweep-RED / row-WARN inconsistency of #10375, back, with this
        # test GREEN -- and this row goes red.  If the SWEEP's copy is looser
        # than the row's, the sweep stops REDing this checker, the row's early
        # PASS takes over, and this row goes red as well.
        self._lane("#!/usr/bin/env python3\n"
                   "print('check_probe: OK (count=0) [tree=/tmp/stub @ abc1234567"
                   " checker=0123456789ab dirty=maybe]')\n")
        s = self.sweep()
        self.assertEqual(s.returncode, 1, s.stdout + s.stderr)
        self.assertIn("1 of 1 RED", s.stdout)
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("NO ratchet identity", r.stdout)

    def test_a_checker_that_exited_one_is_still_a_violation(self):
        # The row's EXISTING violation path, unchanged by #10375.
        self._lane("#!/usr/bin/env python3\n"
                   "import sys\n"
                   "sys.stderr.write('check_probe: ROSE: baseline 38, tree has 39 (+1).\\n')\n"
                   "sys.exit(1)\n")
        s = self.sweep()
        self.assertEqual(s.returncode, 1, s.stdout + s.stderr)
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("VIOLATION (exit 1)", r.stdout)

    def test_a_checker_that_refused_to_measure_is_still_a_warning(self):
        # The case the "else" branch exists for: a checker that cannot run
        # exits 2 and refuses to report green.  It must NOT be manufactured
        # into a red -- and it must not be re-classified by #10375 either,
        # because #10375 re-classifies ONLY an exit-0 run that printed no
        # identity.
        self._lane("#!/usr/bin/env python3\n"
                   "import sys\n"
                   "sys.stderr.write('check_probe: build/bezelc is STALE.\\n')\n"
                   "sys.exit(2)\n")
        s = self.sweep()
        self.assertEqual(s.returncode, 1, s.stdout + s.stderr)
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("refused to measure", r.stdout)

    def test_the_identity_less_red_does_not_swallow_the_refusal(self):
        # Two REDs at once: the identity-less one (which #10375 makes a
        # violation) and a refusal (which stays a refusal).  The row must
        # FAIL on the first AND still report the second as a refusal -- the
        # fix must not swallow the class the "else" branch exists for.
        self._lane("#!/usr/bin/env python3\n"
                   "print('check_probe: OK (count=0)')\n",
                   gate_text=("# stub gate: the sweep greps its check list out of "
                              "this file\n"
                              "python3 scripts/check_probe.py --strict\n"
                              "python3 scripts/check_refuses.py --strict\n"),
                   extra={"check_refuses.py":
                          "#!/usr/bin/env python3\n"
                          "import sys\n"
                          "sys.stderr.write('check_refuses: build/bezelc is STALE.\\n')\n"
                          "sys.exit(2)\n"})
        s = self.sweep()
        self.assertEqual(s.returncode, 1, s.stdout + s.stderr)
        self.assertIn("2 of 2 RED", s.stdout)
        r = self.check()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("check_probe", row)
        self.assertNotIn("check_refuses", row)
        self.assertIn("NO ratchet identity", r.stdout)
        self.assertIn("check_refuses: refused to measure (exit 2)", r.stdout)


class IdentityCopyPinTest(unittest.TestCase):
    """#10381: the row's COPY of the sweep's identity predicate must be PINNED.

    #10375 copied the sweep's identity predicate into scripts/handback_check.sh
    and said in its commit body that the copy is "PINNED, not asserted in a
    comment", because the new self-test rows run the REAL sweep and the REAL
    row over the SAME synthetic tree and require them to AGREE.

    MEASURED (rev-n95, and re-measured independently on this lane): the pin
    held in only 2 of 6 directions, and the direction that reproduces #10375
    with the suite GREEN was one of the four that did NOT hold.  So the
    mechanism that exists to make the copy safe did not catch the case it
    exists for.  The reason is structural: the row consults its copy of the
    predicate only where the sweep already had a RED, so the rows could reach
    the copy in the NEGATIVE direction ("this output has NO identity") and in
    the POSITIVE direction ("this output HAS one") -- but never in the
    direction where the two copies DISAGREE about a shape they both see.

    These two rows pin the copy in the directions the agreement rows could not
    reach:

      * the two copies must be the SAME TEXT, so ANY drift between them --
        in either direction, and on any shape -- turns a test red; and
      * the identity the module REALLY emits must be ACCEPTED by BOTH copies,
        so a change to the shape both copies encode turns a test red too.

    Together with the decisive row in RatchetIdentityRedClassTest -- which
    pins the two copies on a shape the sweep rejects, so the ROW's own verdict
    is what changes -- the copy is pinned in every direction measured, and the
    prose in scripts/handback_check.sh can say so.
    """

    def setUp(self):
        self.sweep_script = SCRIPTS / "ratchet_sweep.sh"
        self.row_script = SCRIPTS / "handback_check.sh"

    def test_the_rows_copy_of_the_identity_predicate_is_the_sweeps_own_text(self):
        """THE PIN: the two copies must not drift apart, in either direction.

        This is the row that makes "pinned, not asserted" true.  A byte-equal
        requirement catches EVERY divergence -- not only the divergence on a
        shape some test happens to probe -- so a copy that is widened, narrowed,
        or rewritten while the sweep's copy is not turns this red.
        """
        sweep = identity_predicate(self.sweep_script)
        row = identity_predicate(self.row_script)
        self.assertIsNotNone(sweep,
                             "%s has no identity predicate to compare" % self.sweep_script.name)
        self.assertIsNotNone(row,
                             "%s has no identity predicate to compare" % self.row_script.name)
        self.assertEqual(row, sweep,
                         "the row's copy of the sweep's identity predicate has "
                         "drifted from the sweep's own:\n  sweep: %s\n  row  : %s"
                         % (sweep, row))

    def test_the_real_identity_is_accepted_by_the_sweep_and_by_the_row(self):
        """The shape BOTH copies encode must be the shape the module emits.

        The two copies agree with each other; that is not enough, because the
        identity they both recognise can stop being the identity anything
        prints.  So the module's REAL output -- produced by running the real
        module on this tree -- must be accepted by the sweep's predicate AND
        by the row's copy of it.  A change to the module's emitted shape (a
        field dropped, a field added, the identity gone) turns this red.
        """
        ident = self.real_identity()
        for name, script in (("the sweep", self.sweep_script),
                             ("the row", self.row_script)):
            ere = identity_predicate(script)
            self.assertIsNotNone(ere,
                                 "%s has no identity predicate" % script.name)
            self.assertTrue(ere_accepts(ere, ident),
                            "%s's predicate does not accept the identity the "
                            "module really emits (%r): %s" % (name, ident, ere))

    def real_identity(self):
        """The identity scripts/ratchet_identity.py REALLY emits for this tree."""
        r = subprocess.run(
            [sys.executable, str(SCRIPTS / "ratchet_identity.py"),
             str(SCRIPTS.parent), str(SCRIPTS / "ratchet_identity.py")],
            capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        ident = r.stdout.strip()
        self.assertTrue(ident, "the module emitted no identity at all")
        return ident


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
