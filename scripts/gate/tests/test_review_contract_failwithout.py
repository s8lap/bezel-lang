"""Tests for `scripts/check_review_contract_failwithout.py` (issue #10405).

`docs/ops/review-contract.md`'s fail-without procedure is PROSE, so a prose
change cannot turn a test row red: the defect this checker exists for --
check 2 teaching the `git checkout <base> -- <files>` spelling that the SAME
document's check 12 forbids -- can only be pinned by an instrument that
MEASURES what the document's procedure does and compares the measurement with
the document's claims.

These rows are that instrument's own control.  They prove the checker is not
vacuous: a checker that would have passed the defect is not a checker.

What is asserted here:

  * the SHIPPED `docs/ops/review-contract.md` passes the checker;
  * the BASE tree's check 2 -- VERBATIM, the issue's actual repro -- is
    REJECTED by the checker, and it is rejected by the MEASUREMENT (the
    spelling does not LAND on a fix that ADDED a file), not by a phrase
    match: the `unsafe-checkout-modified` arm carries no offending phrase at
    all and is still rejected, because it lands but leaves the ADDED file in
    the tree;
  * every other fixture arm comes out as declared, in BOTH directions -- the
    `safe-revert-n` arm is ACCEPTED and every unsafe arm is REJECTED -- so a
    fix that only caught one direction would be caught here;
  * the `no-base-leg-spelling` and `check-12-forbids-nothing` arms are
    REJECTED, so the checker cannot go green by the text disappearing;
  * and the checker's own `--self-test` exits 0.

No `assert` STATEMENT is used anywhere in this file: the rows use unittest's
own assertion methods, which are not stripped under `PYTHONOPTIMIZE=1`.  The
file sets `sys.dont_write_bytecode` before it loads anything, and runs the
checker in a subprocess with `PYTHONDONTWRITEBYTECODE=1`, so no `__pycache__`
entry is written beside the scripts.
"""

import importlib.util
import os
import pathlib
import subprocess
import sys
import unittest

sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent.parent
CHECKER = ROOT / 'scripts' / 'check_review_contract_failwithout.py'
DOC = ROOT / 'docs' / 'ops' / 'review-contract.md'


def load_checker():
    """Load the checker BY PATH, so no `__pycache__` entry can shadow it."""
    spec = importlib.util.spec_from_file_location('rcf_checker', str(CHECKER))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class ReviewContractFailWithoutTest(unittest.TestCase):

    def setUp(self):
        self.checker = load_checker()
        self.doc = DOC.read_text(encoding='utf-8')

    def test_shipped_document_passes(self):
        findings = self.checker.judge(self.doc)
        self.assertEqual(findings, [],
                         'the shipped review contract must satisfy every check')

    def test_every_fixture_arm_comes_out_as_declared(self):
        for name, text, expect_rejected in self.checker.fixtures():
            with self.subTest(arm=name):
                findings = self.checker.judge(text)
                self.assertEqual(bool(findings), expect_rejected,
                                 'arm %r: findings=%r' % (name, findings))

    def test_the_base_check_2_is_rejected(self):
        """The issue's actual repro, verbatim, must be rejected."""
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        text = arms['base-check-2-verbatim']
        base = self.checker.BASE_CHECK2_VERBATIM
        self.assertIn(base.strip(), text,
                      'the base-check-2 arm must carry the BASE tree\'s check 2 '
                      'verbatim')
        findings = self.checker.judge(text)
        self.assertNotEqual(findings, [],
                            'the BASE tree\'s check 2 must be rejected')
        joined = ' '.join(findings)
        self.assertIn('does not LAND', joined,
                      'the base check 2 must be rejected by the MEASUREMENT: %r'
                      % joined)

    def test_a_phrase_grep_would_not_have_caught_the_modified_arm(self):
        """The trap: a checker that greps for the offending PHRASE.

        The `unsafe-checkout-modified` arm carries NO offending phrase -- it
        teaches a spelling that reads as the careful one -- and it is still
        rejected, because the spelling LANDS but leaves the ADDED file in the
        tree.  A phrase-grep checker would have PASSED this arm.
        """
        arm = dict((n, t) for n, t, _ in self.checker.fixtures())
        text = arm['unsafe-checkout-modified']
        self.assertNotIn('git checkout <base> -- <those src files>', text,
                         'this arm must not carry the offending phrase')
        findings = self.checker.judge(text)
        self.assertNotEqual(findings, [],
                            'the arm must still be rejected')

    def test_checker_self_test_exits_zero(self):
        env = dict(os.environ)
        env['PYTHONDONTWRITEBYTECODE'] = '1'
        proc = subprocess.run([sys.executable, str(CHECKER), '--self-test'],
                              cwd=str(ROOT), env=env, capture_output=True,
                              text=True, timeout=300)
        self.assertEqual(proc.returncode, 0,
                         'self-test failed:\n%s\n%s' % (proc.stdout, proc.stderr))


if __name__ == '__main__':
    unittest.main()
