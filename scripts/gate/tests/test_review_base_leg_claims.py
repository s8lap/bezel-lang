"""Tests for scripts/check_review_base_leg_claims.py (issue #10384).

`scripts/review_base_leg.py`'s `git()` docstring makes claims that no test
row can check -- a prose change cannot turn a test row red -- so the claims
are checked by a SEMANTIC checker that MEASURES what the docstring talks
about and compares the measurement with the text.  These rows are that
checker's own control: they prove the checker is not vacuous.

What is asserted here:

  * the SHIPPED docstring satisfies every claim the checker makes;
  * the DISCRIMINATING PAIR of issue #10384's N-2 is rejected: the category
    phrasing that KEEPS the word "path-like" (`B1`) and the one that does not
    (`B2`) are BOTH rejected.  A fix that only caught `B1` would leave the
    instrument blind in the same way; a fix that broke `B2` would be a
    regression;
  * the SCOPE injection of issue #10384's N-3 is reported: with `td` rebound
    to a non-`str`, the checker reports the affected argument positions as
    UNPROVEN instead of passing the file;
  * EVERY mutant direction the checker knows is rejected -- a checker that
    would have passed a defect is not a checker.

The checker is run with `PYTHONDONTWRITEBYTECODE=1` and sets
`sys.dont_write_bytecode` before it loads anything, so no `__pycache__`
entry is written beside the scripts.
"""

import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = os.path.dirname(os.path.dirname(HERE))
CHECKER = os.path.join(SCRIPTS, 'check_review_base_leg_claims.py')
TARGET = os.path.join(SCRIPTS, 'review_base_leg.py')


def load_checker():
    """Load the checker BY PATH, so no __pycache__ entry can shadow it."""
    spec = importlib.util.spec_from_file_location('rbl_claims', CHECKER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def run_checker(*args):
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE='1')
    return subprocess.run([sys.executable, CHECKER] + list(args),
                          capture_output=True, text=True, env=env)


def mutant_source(checker, name, source):
    """-> the file's text with the named mutant applied, or None."""
    for mname, old, new, _defect in checker.MUTANTS:
        if mname == name:
            if old not in source:
                return None
            return source.replace(old, new, 1)
    return None


class SemanticClaimChecker(unittest.TestCase):

    def setUp(self):
        self.checker = load_checker()
        self.probe = self.checker.load_probe()
        with open(TARGET) as fh:
            self.source = fh.read()

    def failures_for(self, name):
        """-> the failures the checker reports for the named mutant."""
        mutant = mutant_source(self.checker, name, self.source)
        self.assertIsNotNone(mutant, 'the mutant %s is not in the file' % name)
        with tempfile.TemporaryDirectory(prefix='rbl-test-') as td:
            path = os.path.join(td, 'mutant.py')
            with open(path, 'w') as f:
                f.write(mutant)
            failures, _report = self.checker.run_checks(path, self.probe)
        return failures

    def test_the_shipped_docstring_satisfies_every_claim(self):
        p = run_checker(TARGET)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn('RESULT: PASS', p.stdout)

    def test_the_category_phrasing_that_keeps_path_like_is_rejected(self):
        for name in ('B1_category_path_like', 'B2_category_not_a_path'):
            failures = self.failures_for(name)
            self.assertTrue(failures, '%s was NOT rejected' % name)
            self.assertTrue(any(f.startswith('C3') for f in failures),
                            '%s was not rejected by C3: %r' % (name, failures))

    def test_the_scope_injection_is_reported_unproven(self):
        failures = self.failures_for('R1_scope_injection')
        self.assertTrue(failures, 'the scope injection was NOT reported')
        self.assertTrue(any(f.startswith('C6') for f in failures),
                        'the scope injection was not reported by C6: %r'
                        % (failures,))

    def test_every_mutant_direction_is_rejected(self):
        p = run_checker('--mutants', TARGET)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn('CONTROL HOLDS', p.stdout)


if __name__ == '__main__':
    unittest.main()
