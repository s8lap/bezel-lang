"""Tests for `scripts/check_lane_contract_failwithout.py` (issue #10331).

`docs/ops/lane-contract.md` item 7's fail-without leg is PROSE, so a prose
change cannot turn a test row red: the defect this checker exists for --
item 7 requiring no fact that rejects a leg which is not a proof -- can only
be pinned by an instrument that MEASURES what the document's procedure does
and compares the measurement with the document's claims.

These rows are that instrument's own control.  They prove the checker is not
vacuous: a checker that would have passed the defect is not a checker.

What is asserted here:

  * the SHIPPED `docs/ops/lane-contract.md` passes the checker;
  * the BASE tree's item 7 -- VERBATIM, the issue's actual repro -- is
    REJECTED by the checker, and it is rejected by a MEASUREMENT: the
    `no-facts` arm carries no offending phrase at all and is still rejected,
    because the legs it does not reject are BUILT and RUN;
  * every other fixture arm comes out as declared, in BOTH directions -- the
    `safe-revert-n` arm is ACCEPTED and every wrong-leg arm is REJECTED --
    so a fix that only caught one direction would be caught here;
  * the WRONG LEGS (#10412's D1, D2, D3 and the range whose left endpoint is
    not the base) are REJECTED, and each is rejected by MEASURING THE
    DOCUMENT'S OWN SPELLING, not a canonical representative of it;
  * the `no-facts` and `words-but-no-commands` arms are REJECTED, so the
    checker cannot go green by the text disappearing or by two incidental
    words;
  * and the checker's own `--self-test` exits 0 under the default interpreter
    AND under `PYTHONOPTIMIZE=1` (an `assert` would be stripped under -O and
    a check built on one would pass vacuously -- #10379).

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
CHECKER = ROOT / 'scripts' / 'check_lane_contract_failwithout.py'
DOC = ROOT / 'docs' / 'ops' / 'lane-contract.md'


def load_checker():
    """Load the checker BY PATH, so no `__pycache__` entry can shadow it."""
    spec = importlib.util.spec_from_file_location('lcf_checker', str(CHECKER))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class LaneContractFailWithoutTest(unittest.TestCase):

    def setUp(self):
        self.checker = load_checker()
        self.doc = DOC.read_text(encoding='utf-8')

    def test_shipped_document_passes(self):
        findings = self.checker.judge(self.doc)
        self.assertEqual(findings, [],
                         'the shipped lane contract must satisfy every check')

    def test_every_fixture_arm_comes_out_as_declared(self):
        for name, text, expect_rejected in self.checker.fixtures():
            with self.subTest(arm=name):
                findings = self.checker.judge(text)
                self.assertEqual(bool(findings), expect_rejected,
                                 'arm %r: findings=%r' % (name, findings))

    def test_the_base_item_7_is_rejected(self):
        """The issue's actual repro, verbatim, must be rejected."""
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        text = arms['base-item-7-verbatim']
        base = self.checker.BASE_ITEM7_VERBATIM
        self.assertIn(base.strip(), text,
                      'the base-item-7 arm must carry the BASE tree\'s item 7 '
                      'verbatim')
        findings = self.checker.judge(text)
        self.assertNotEqual(findings, [],
                            'the BASE tree\'s item 7 must be rejected')
        joined = ' '.join(findings)
        self.assertIn('does not reject', joined,
                      'the base item 7 must be rejected by the MEASUREMENT: %r'
                      % joined)

    def test_a_phrase_grep_would_not_have_caught_the_no_facts_arm(self):
        """The trap: a checker that greps for an offending phrase.

        The `no-facts` arm teaches the SAFE spelling and carries NO offending
        phrase -- it simply leaves out the three facts -- and it is still
        rejected, because the legs those facts reject are BUILT and RUN and
        the arm's own commands do not reject them.  A phrase-grep checker
        would have PASSED this arm.
        """
        arm = dict((n, t) for n, t, _ in self.checker.fixtures())
        text = arm['no-facts']
        self.assertNotIn('git diff --quiet` (no pathspec)', text,
                         'this arm must not carry the offending phrase')
        findings = self.checker.judge(text)
        self.assertNotEqual(findings, [],
                            'the arm must still be rejected')

    def test_two_incidental_words_do_not_decide_the_verdict(self):
        """The trap #10412 measured: a bare word PAIR deciding the verdict."""
        arm = dict((n, t) for n, t, _ in self.checker.fixtures())
        text = arm['words-but-no-commands']
        self.assertIn('untracked', text, 'the arm must carry the word')
        findings = self.checker.judge(text)
        self.assertNotEqual(findings, [],
                            'a word must not arm a condition')

    def test_every_wrong_leg_is_rejected(self):
        """The wrong legs must be rejected by MEASURING the taught spelling.

        #10412 measured that the reviewer-side instrument accepted eight
        wrong procedures carrying no offending phrase, because it classified a
        taught spelling into a shape and then measured a CANONICAL
        REPRESENTATIVE of that shape.  Here the document's OWN spelling is
        what runs, so each wrong leg is measured on its own terms.
        """
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        for arm in ('wrong-leg-base', 'wrong-leg-parent',
                    'wrong-leg-fix-and-base', 'wrong-leg-range'):
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertNotEqual(findings, [],
                                    'arm %r must be rejected' % arm)
                joined = ' '.join(findings)
                self.assertIn('does not certify', joined,
                              'the wrong leg must be rejected by the '
                              'MEASUREMENT: %r' % joined)

    def test_the_right_spelling_is_accepted(self):
        """The other direction: the safe spelling must NOT be rejected."""
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        for arm in ('safe-revert-n', 'safe-range', 'safe-checkout-modified'):
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertEqual(findings, [],
                                 'arm %r must be accepted' % arm)

    def test_checker_self_test_exits_zero(self):
        for optimize in ('', '1'):
            with self.subTest(pythonoptimize=optimize):
                env = dict(os.environ)
                env['PYTHONDONTWRITEBYTECODE'] = '1'
                if optimize:
                    env['PYTHONOPTIMIZE'] = optimize
                else:
                    env.pop('PYTHONOPTIMIZE', None)
                proc = subprocess.run([sys.executable, str(CHECKER),
                                       '--self-test'],
                                      cwd=str(ROOT), env=env,
                                      capture_output=True, text=True,
                                      timeout=900)
                self.assertEqual(proc.returncode, 0,
                                 'self-test failed:\n%s\n%s'
                                 % (proc.stdout, proc.stderr))


if __name__ == '__main__':
    unittest.main()
