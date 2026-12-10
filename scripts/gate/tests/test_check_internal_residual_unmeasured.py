"""Tests for scripts/check_internal_residual.py #10544 - the UNMEASURED path.

Pre-fix, a case whose compile hit the 15 s per-case timeout was counted
as ZERO `internal:` lines: `_compile_count` returned `(relpath, 0,
False)` and `measure()` DROPPED the worker's `ok` flag, so the measured
total fell below the EXACT baseline and the ratchet reported

    total_internal_lines DROPPED to 67 from baseline 70 (-3) - STALE
    HEADROOM. A fix landed but was not banked; re-run with --update.

- a claim about the TREE, produced by a run that could not measure. The
remedy the message names (`--update`) would have banked the lower count,
i.e. lowered the ratchet to the artefact.

Post-fix the case is retried ONCE with a longer budget; a case that
still does not finish is UNMEASURED, the checker REFUSES to report a
verdict (exit 2 - "a ratchet that cannot run must never report green",
the convention scripts/check_dangling_capture.py states) and never
reports a false STALE HEADROOM.

These rows pin the CLI contract, which the checker's own --self-test
cannot see (it drives the API in-process):

  * an incomplete measurement exits 2 - with AND without --strict, since
    a refusal is not a finding;
  * the refusal says the measurement is INCOMPLETE, names the case that
    did not answer, and NEVER says STALE HEADROOM;
  * `--update` REFUSES to bank a count measured from an incomplete run -
    the baseline file is left byte-identical.

Subprocess strategy: check_internal_residual.py's ROOT is computed at
import time as `pathlib.Path(__file__).resolve().parent.parent`, so the
fixture COPIES the script into a synthetic tree and runs it from there
- the script's ROOT is then the fixture, and the production corpus is
never probed. The copy's per-case budgets are shrunk so a test that
waits for a timeout does not wait 75 s; the rewrite is ASSERTED, so a
rename of the constants fails the test instead of silently making it
slow.
"""

import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest


SCRIPTS_DIR = pathlib.Path(__file__).resolve().parent.parent.parent
SRC_SCRIPT = SCRIPTS_DIR / 'check_internal_residual.py'


class _Fixture:
    """A minimal tree the copied checker can walk.

    Layout:
      <root>/scripts/check_internal_residual.py   copy of SRC_SCRIPT
      <root>/scripts/internal_residual.baseline   the banked count
      <root>/tests/lit/one.bzl                     one measured case
      <root>/fake_bezelc                           NEVER finishes
    """

    def __init__(self):
        self.root = pathlib.Path(tempfile.mkdtemp(prefix='cir-unmeasured-'))
        scripts_dst = self.root / 'scripts'
        scripts_dst.mkdir(parents=True, exist_ok=True)
        self.script_path = scripts_dst / 'check_internal_residual.py'
        shutil.copy2(str(SRC_SCRIPT), str(self.script_path))
        self._shrink_budgets(self.script_path)
        # One lit case: the corpus the checker measures.
        lit = self.root / 'tests' / 'lit'
        lit.mkdir(parents=True, exist_ok=True)
        (lit / 'one.bzl').write_text('module M; end M;\n')
        # The fake compiler never finishes: it is the case that did not
        # answer.
        fake = self.root / 'fake_bezelc'
        fake.write_text(
            '#!/usr/bin/env python3\n'
            'import time\n'
            'time.sleep(3600)\n')
        fake.chmod(0o755)
        self.bezelc = fake
        # The banked count. The honest total for this tree is 0 (the
        # fake never answers), so the baseline says 0 and the checker
        # must refuse rather than report a STALE HEADROOM.
        self.baseline = scripts_dst / 'internal_residual.baseline'
        self.baseline.write_text('total_internal_lines = 0\n')

    def _shrink_budgets(self, script_path):
        """Rewrite the per-case budgets in the COPY so the test is fast.

        The FIXED script names them (CASE_TIMEOUT / RETRY_TIMEOUT); the
        PRE-FIX script hardcodes `timeout=15` in the worker. BOTH are
        rewritten, so the SAME fixture drives both trees - and on the
        pre-fix tree the rows then fail on the DEFECT (the checker
        reported GREEN for a measurement it could not complete) instead
        of failing on the fixture.
        """
        text = script_path.read_text()
        applied = 0
        for name in ('CASE_TIMEOUT', 'RETRY_TIMEOUT'):
            new = re.sub(r'^%s = .*$' % name, '%s = 0.5' % name, text,
                          flags=re.M)
            if new != text:
                applied += 1
            text = new
        new = re.sub(r'timeout=15\b', 'timeout=0.5', text)
        if new != text:
            applied += 1
        text = new
        if not applied:
            raise AssertionError(
                'the fixture must shrink the per-case budget in the '
                'copied script (neither CASE_TIMEOUT/RETRY_TIMEOUT nor '
                'the pre-fix `timeout=15` was found)')
        script_path.write_text(text)

    def run(self, args, timeout=60):
        """Run the fixture's copy of the checker. Returns (rc, out, err)."""
        proc = subprocess.run(
            [sys.executable, str(self.script_path)] + list(args),
            capture_output=True, text=True, timeout=timeout,
        )
        return proc.returncode, proc.stdout, proc.stderr

    def cleanup(self):
        shutil.rmtree(self.root, ignore_errors=True)


class IncompleteMeasurementRefusesTest(unittest.TestCase):
    """The CLI refuses an incomplete measurement, and says why."""

    def setUp(self):
        self.fx = _Fixture()

    def tearDown(self):
        self.fx.cleanup()

    def test_strict_exits_2_and_says_incomplete(self):
        """--strict: exit 2, "measurement INCOMPLETE", the case named."""
        rc, _out, err = self.fx.run(['--strict', '--bezelc',
                                     str(self.fx.bezelc)])
        self.assertEqual(rc, 2,
            'an incomplete measurement must exit 2 (a refusal to '
            'measure), not 0; stderr=%r' % err)
        self.assertIn('measurement INCOMPLETE', err,
            'the refusal must say the measurement is INCOMPLETE; '
            'stderr=%r' % err)
        self.assertIn('one.bzl', err,
            'the refusal must name the case that did not answer; '
            'stderr=%r' % err)

    def test_never_reports_stale_headroom(self):
        """The refusal NEVER says STALE HEADROOM (#10544)."""
        rc, out, err = self.fx.run(['--strict', '--bezelc',
                                    str(self.fx.bezelc)])
        self.assertEqual(rc, 2, 'stderr=%r' % err)
        self.assertNotIn('STALE HEADROOM', err,
            'a run that could not measure must NEVER report STALE '
            'HEADROOM - that is the false claim about the tree this '
            'issue is about; stderr=%r' % err)
        self.assertNotIn('STALE HEADROOM', out,
            'stdout=%r' % out)

    def test_refuses_without_strict_too(self):
        """Without --strict the refusal still exits 2.

        A refusal is not a finding: `--strict` is the gate's mode, but a
        measurement that could not be completed must never report green
        in either mode.
        """
        rc, _out, err = self.fx.run(['--bezelc', str(self.fx.bezelc)])
        self.assertEqual(rc, 2,
            'an incomplete measurement must exit 2 even without '
            '--strict; stderr=%r' % err)

    def test_update_refuses_to_bank_an_incomplete_measurement(self):
        """--update must never bank a count from an incomplete run.

        The baseline file is left byte-identical: banking the lower
        count would lower the ratchet to the artefact, which is the
        half of the defect the issue names.
        """
        before = self.fx.baseline.read_text()
        rc, _out, err = self.fx.run(['--update', '--bezelc',
                                     str(self.fx.bezelc)])
        self.assertEqual(rc, 2,
            '--update must refuse an incomplete measurement; stderr=%r'
            % err)
        self.assertIn('INCOMPLETE', err,
            'the refusal must say the measurement is INCOMPLETE; '
            'stderr=%r' % err)
        self.assertEqual(self.fx.baseline.read_text(), before,
                         'the baseline must NOT be rewritten from an '
                         'incomplete measurement')


if __name__ == '__main__':
    unittest.main(verbosity=2)
