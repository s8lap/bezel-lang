"""Tests for scripts/check_review_base_leg_claims.py (issues #10384, #10386).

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
  * the CONJUNCTION residual of issue #10386's N-A is rejected: a clause
    that joins an instance and a SEPARATE category claim with "and" is two
    claims, and the category one is caught;
  * the PROVENANCE residual of issue #10386's N-B is rejected: an
    enumeration that calls a path an "argv string" is a wrong claim, and a
    naming check cannot see it;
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

    def test_the_conjoined_category_claim_is_rejected(self):
        """Issue #10386's N-A: "and" joins TWO claims.

        "`repo=None` raised TypeError and a `repo` that is not a path raises
        TypeError" names an instance and then makes a SEPARATE category
        claim.  The instance governs the first half only.
        """
        failures = self.failures_for('N1_conjoined_category_claim')
        self.assertTrue(failures, 'the conjoined category claim was NOT '
                                     'rejected')
        self.assertTrue(any(f.startswith('C3') for f in failures),
                        'the conjoined category claim was not rejected by '
                        'C3: %r' % (failures,))

    def test_the_instance_scoped_phrase_of_the_shipped_docstring_is_kept(self):
        """The GREEN positive case of the trigger check.

        The shipped docstring's only over-stated phrase is governed by a
        concrete measured call, so the conjunction rule must leave it
        alone: a rule that rejected the shipped prose would be a false
        alarm, not a check.
        """
        mod, repo_rows, _arg_rows = self.probe.measure(TARGET)
        flat = ' '.join((mod.git.__doc__ or '').split())
        nonpath = [r['label'] for r in repo_rows
                   if r['kind'] == 'returned'
                   and r.get('valtype') not in self.checker.PATH_TYPES]
        failure, _detail = self.checker.check_c3(flat, nonpath)
        self.assertIsNone(failure,
                          'the shipped instance-scoped phrase was rejected: '
                          '%r' % (failure,))

    def test_the_wrong_origin_kind_is_rejected(self):
        """Issue #10386's N-B: the wording, against the PROVENANCE.

        `repo` is bound to a PATH (`repo = os.path.abspath(args.repo)`), so
        an enumeration that calls it an "argv string" is a wrong claim --
        and the naming check (C7) cannot see it.
        """
        failures = self.failures_for('N2_wrong_origin_kind')
        self.assertTrue(failures, 'the wrong origin kind was NOT rejected')
        self.assertTrue(any(f.startswith('C8') for f in failures),
                        'the wrong origin kind was not rejected by C8: %r'
                        % (failures,))

    def test_the_shipped_enumeration_matches_the_measured_provenance(self):
        """The GREEN positive case of the provenance check.

        Every origin the shipped enumeration gives a kind to must be given
        the kind the measurement finds for it -- `repo` a path, `base_ref`
        an argv string or a git sha, `SCAN_ROOTS` a module constant.
        """
        provenance, _detail = self.probe.origin_provenance(TARGET)
        names, _unnamed = self.probe.origin_names(TARGET)
        self.assertEqual(sorted(provenance), names)
        flat = ' '.join((self.probe.load(TARGET).git.__doc__ or '').split())
        assigns = self.checker.enumeration_assignments(flat, set(names))
        self.assertTrue(assigns, 'the shipped enumeration assigns no kind')
        seen = set()
        for phrase, ids in assigns:
            kinds = self.checker.assigned_kinds(phrase)
            for n in ids:
                seen.add(n)
                self.assertTrue(set(provenance[n]) <= kinds,
                                'the shipped enumeration calls `%s` %r, but '
                                'the measurement shows %r'
                                % (n, phrase, provenance[n]))
        self.assertEqual(seen, set(names),
                         'the shipped enumeration assigns no kind to %r'
                         % (sorted(set(names) - seen),))

    def test_every_mutant_direction_is_rejected(self):
        p = run_checker('--mutants', TARGET)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn('CONTROL HOLDS', p.stdout)


if __name__ == '__main__':
    unittest.main()
