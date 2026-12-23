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
  * the #10415 arms are REJECTED: the three wrong legs the classifier used
    to leave unenumerated (`--no-commit`, a `git -c` prefix, `HEAD~1`), each
    taught ALONGSIDE a safe spelling, and the two procedures whose later
    step UNDOES the leg (restore-then-run, reset-before-run) -- each with the
    ADMITTING TWIN, the same command taught AFTER the row runs, which must
    still be ACCEPTED;
  * the FOURTH LEG -- the row's TEST FILE rewritten, so the row goes red for
    the wrong reason -- is rejected by a condition item 7 arms, and its
    report is not byte-identical to the pristine leg's report;
  * the #10420 arms are REJECTED: the fifteen shapes a reviewer measured and
    this instrument ACCEPTED (a taught command it cannot substitute, a ref
    spelled outside the HEAD/hex grammar, a row-run mentioned before the
    destroyer, a PROSE destroyer, a checkout whose ref is not literally the
    base, a session verb as an argument), each with the ADMITTING TWINS,
    which must still be ACCEPTED;
  * a taught command that carries a git(1) repository-location option is
    REFUSED BEFORE it runs -- the SAFETY control: the victim's HEAD is read
    before and after, and the row fails if the checker ran the command at
    all; and the option list the refusal is built on is READ FROM git(1),
    not written out here;
  * and the checker's own `--self-test` exits 0 under the default interpreter
    AND under `PYTHONOPTIMIZE=1` (an `assert` would be stripped under -O and
    a check built on one would pass vacuously -- #10379).

No `assert` STATEMENT is used anywhere in this file: the rows use unittest's
own assertion methods, which are not stripped under `PYTHONOPTIMIZE=1`.  The
file sets `sys.dont_write_bytecode` before it loads anything, and runs the
checker in a subprocess with `PYTHONDONTWRITEBYTECODE=1`, so the CHECKER
writes no `__pycache__` entry beside the scripts.  ⚠ The CONTROL's own entry
is a different matter, and this file does NOT claim otherwise: the unittest
DISCOVERER compiles and caches the module it discovers BEFORE the module body
runs, so `python3 -m unittest discover -s scripts/gate/tests` writes
`scripts/gate/tests/__pycache__/test_lane_contract_failwithout.<tag>.pyc`
unless `PYTHONDONTWRITEBYTECODE=1` is in the ENVIRONMENT of the whole run
(#10415).  The entry is `.gitignore`d (`__pycache__/`), and its bytes are a
deterministic function of the source, its path and its mtime -- so it is
expected beside the scripts, not a defect.
"""

import importlib.util
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent.parent
CHECKER = ROOT / 'scripts' / 'check_lane_contract_failwithout.py'
DOC = ROOT / 'docs' / 'ops' / 'lane-contract.md'

sys.path.insert(0, str(ROOT / 'scripts'))
from git_sandbox import clean_git_env  # noqa: E402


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

    # -- #10415: the arms the review measured, pinned in the control -------

    _NEW_REJECTED = ('wrong-leg-no-commit', 'wrong-leg-git-c',
                     'wrong-leg-head-parent', 'restore-then-run',
                     'reset-before-run')
    _NEW_ACCEPTED = ('restore-after-run', 'reset-after-run')

    def test_the_10415_wrong_legs_are_rejected(self):
        """The wrong legs outside the classifier's old three shapes.

        #10415 measured three wrong legs the `is_base_leg` classifier did
        not enumerate -- `git revert --no-commit --no-edit <base>`, a
        `git -c ...` prefix, and `git revert -n --no-edit HEAD~1` -- each
        taught ALONGSIDE a safe spelling, and each ACCEPTED.  The shape that
        reaches the hole is the SECOND spelling: a spelling the classifier
        does not recognise is never measured, so it is accepted silently
        while the safe one still certifies.
        """
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        for arm in self._NEW_REJECTED[:3]:
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertNotEqual(findings, [],
                                    'arm %r must be rejected' % arm)
                joined = ' '.join(findings)
                self.assertIn('does not certify', joined,
                              'the wrong leg must be rejected by MEASURING '
                              'the arm\'s own spelling: %r' % joined)

    def test_the_10415_undoing_commands_are_rejected(self):
        """A taught command that UNDOES the leg, taught BEFORE the row runs.

        #10415 measured two such procedures ACCEPTED: the restore-then-run
        (`git checkout <sha> -- <the files the fix MODIFIED>`) and the
        reset-before-run (`git reset --hard HEAD`).  Both leave the tree as
        the TIP's, so the row would be green.
        """
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        for arm in self._NEW_REJECTED[3:]:
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertNotEqual(findings, [],
                                    'arm %r must be rejected' % arm)
                joined = ' '.join(findings)
                self.assertIn('UNDOES the leg', joined,
                              'the arm must be rejected by MEASURING the '
                              'effect of the command it teaches: %r' % joined)

    def test_the_10415_admitting_twins_are_accepted(self):
        """The same commands taught AFTER the row runs are the restore step."""
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        for arm in self._NEW_ACCEPTED:
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertEqual(findings, [],
                                 'arm %r must be accepted' % arm)

    def test_every_new_arms_report_differs_from_the_pristine_report(self):
        """No arm may be BYTE-IDENTICAL to the pristine report.

        A shape that is INVISIBLE to the tool leaves its report byte-identical
        to the pristine run's, so no row can see it (#10066's lesson).
        """
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        pristine = self.checker.judge(arms['safe-revert-n'])
        self.assertEqual(pristine, [], 'the pristine arm must be accepted')
        for arm in self._NEW_REJECTED:
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertNotEqual(findings, [],
                                    'arm %r must be rejected' % arm)
                self.assertNotEqual(findings, pristine,
                                    'arm %r\'s report is BYTE-IDENTICAL to '
                                    'the pristine report' % arm)

    def test_the_fourth_leg_is_rejected(self):
        """The row's TEST FILE rewritten -- the fourth leg -- is rejected.

        #10415 measured that the row's test file rewritten so the row goes
        red for the WRONG reason satisfies EVERY condition item 7 requires,
        old and new: it is the one path the substituted landing rule
        (`git diff --name-only <base>` lists exactly the row's test files)
        tolerates in any form.  The substitute now also requires those files
        to be the FIX's own copy.
        """
        fired, detail = self.checker.state_outcome(self.doc, 'S4')
        self.assertTrue(fired,
                        'the fourth leg must be rejected by a condition item '
                        '7 arms: %r' % (detail,))
        pristine_fired, pristine_detail = self.checker.state_outcome(self.doc,
                                                                      None)
        self.assertEqual(pristine_fired, [],
                         'the pristine leg is not a finding: %r'
                         % (pristine_detail,))
        self.assertNotEqual(detail, pristine_detail,
                            'the fourth leg\'s report must not be '
                            'BYTE-IDENTICAL to the pristine report')

    # -- #10420: the sandbox, and the fifteen accepted shapes -------------

    _SHAPES_REJECTED = (
        # (A) a taught command the checker cannot substitute is never run
        'unmeasurable-destroyer-src-files',
        'unmeasurable-destroyer-changed-src',
        'unmeasurable-destroyer-files-changed',
        'unmeasurable-destroyer-untouched',
        # (B) a ref spelled outside the HEAD/hex grammar is never measured
        'ref-at-tilde', 'ref-refs-heads', 'ref-tag', 'ref-reflog',
        'ref-head-tilde-caret',
        # (C) the row-run mentioned before the destroyer
        'mention-before-destroyer', 'general-statement-first',
        # (D) a PROSE step that undoes the leg
        'prose-destroyer',
        # (E) a `git checkout` whose ref is not literally the base
        'checkout-base-parent', 'checkout-base-plus-one',
        # (F) a session verb as an ARGUMENT
        'session-verb-as-argument',
        # (S) a command that carries a git(1) repository-location option
        'repository-location-option',
    )
    _SHAPES_ACCEPTED = ('destroyer-after-row', 'shipped-restore-step-after-row')

    def test_the_10420_shapes_are_rejected(self):
        """The fifteen shapes a reviewer measured, and this checker accepted.

        Each arm carries item 7's three facts and changes only the
        PROCEDURE, so what differs between the arms is the shape and
        nothing else.  Every arm must now be REJECTED, and every arm's
        report must be NON-EMPTY and must differ from the pristine report:
        a shape that leaves a BYTE-IDENTICAL report is a shape no row can
        see.
        """
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        pristine = self.checker.judge(arms['safe-revert-n'])
        self.assertEqual(pristine, [], 'the pristine arm must be accepted')
        for arm in self._SHAPES_REJECTED:
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertNotEqual(findings, [],
                                    'arm %r must be rejected' % arm)
                self.assertNotEqual(findings, pristine,
                                    'arm %r\'s report is BYTE-IDENTICAL to '
                                    'the pristine report' % arm)

    def test_the_10420_admitting_twins_are_accepted(self):
        """The same commands taught AFTER the row runs are the restore step.

        These are the twins of the (C) and (D) arms: the same procedure with
        the restore step on the other side of the row.  They must still be
        ACCEPTED, so a fix that rejected every restore step would be caught
        here.
        """
        arms = dict((n, t) for n, t, _ in self.checker.fixtures())
        for arm in self._SHAPES_ACCEPTED:
            with self.subTest(arm=arm):
                findings = self.checker.judge(arms[arm])
                self.assertEqual(findings, [],
                                 'arm %r must be accepted' % arm)

    def test_a_repository_location_option_is_refused_before_it_runs(self):
        """The SAFETY control: a taught command that leaves the sandbox.

        The checker EXECUTES the document's own commands, so the synthetic
        repository has to be a sandbox -- and it is not one unless a command
        that carries a repository-location option is REFUSED before it runs:
        git's rule is that the LAST location option wins, and the checker
        runs `git -C <synthetic> ...`, so a taught `git -C <absolute path>
        reset --hard HEAD~1` runs OUTSIDE the synthetic repository and moves
        the HEAD of an unrelated repository back one commit.

        The control can fail: the victim's HEAD is read before and after,
        and the row FAILS if the checker ran the command at all.  The second
        half runs the same command BY HAND against a second copy of the
        victim, so the row cannot pass vacuously on a command that would
        have done nothing.
        """
        with tempfile.TemporaryDirectory(prefix='lcf-victim-') as td:
            victim = pathlib.Path(td) / 'victim'
            victim.mkdir()
            self._run_git(victim, 'init', '-q')
            self._run_git(victim, 'config', 'user.email', 'v@example.invalid')
            self._run_git(victim, 'config', 'user.name', 'victim')
            (victim / 'f').write_text('one\n')
            self._run_git(victim, 'add', '-A')
            self._run_git(victim, 'commit', '-q', '-m', 'one')
            (victim / 'f').write_text('two\n')
            self._run_git(victim, 'add', '-A')
            self._run_git(victim, 'commit', '-q', '-m', 'two')
            head_before = self._head_of(victim)

            text = self.checker._fixture(self.checker._item7(
                'Revert with `git revert -n --no-edit <sha>` and confirm that '
                'it landed. Then run the filter (red), and restore the '
                'worktree with `git -C %s reset --hard HEAD~1`.'
                % victim, self.checker.TIP_FACTS))
            findings = self.checker.judge(text)
            head_after = self._head_of(victim)

            self.assertEqual(head_after, head_before,
                             'the victim\'s HEAD must be IDENTICAL: the '
                             'checker must REFUSE the command before it runs '
                             '(%r -> %r)' % (head_before, head_after))
            self.assertNotEqual(findings, [],
                                'a document teaching a repository-location '
                                'option must be REJECTED')
            joined = ' '.join(findings)
            self.assertIn('REFUSES', joined,
                          'the arm must be rejected by the REFUSAL: %r'
                          % joined)

            # The control can fail: the SAME command, run by hand against a
            # second copy of the victim, DOES move its HEAD.
            other = pathlib.Path(td) / 'other'
            other.mkdir()
            self._run_git(other, 'init', '-q')
            self._run_git(other, 'config', 'user.email', 'v@example.invalid')
            self._run_git(other, 'config', 'user.name', 'victim')
            (other / 'f').write_text('one\n')
            self._run_git(other, 'add', '-A')
            self._run_git(other, 'commit', '-q', '-m', 'one')
            (other / 'f').write_text('two\n')
            self._run_git(other, 'add', '-A')
            self._run_git(other, 'commit', '-q', '-m', 'two')
            other_before = self._head_of(other)
            # NO `GIT_*` variable is INHERITED (issue #11336): with `GIT_DIR`
            # exported, this `reset --hard` would move the CALLER's
            # repository, not the throwaway one.
            subprocess.run(['git', '-C', str(other), 'reset', '--hard',
                            'HEAD~1'], capture_output=True, text=True,
                           timeout=120, env=clean_git_env())
            self.assertNotEqual(self._head_of(other), other_before,
                                'the taught command must be shown to be able '
                                'to move a repository, or the row above '
                                'passes vacuously')

    def test_the_option_list_is_read_from_git_itself(self):
        """The options come from git(1), not from a list written out here.

        #10418 measured FOUR global options a hand-written list had
        omitted: `--literal-pathspecs`, `--glob-pathspecs`,
        `--noglob-pathspecs` and `--icase-pathspecs`.  The list this
        checker uses is parsed out of `git help git`, so those four are in
        it, and a global option git(1) grows tomorrow is in it too.
        """
        options = self.checker.git_global_options()
        self.assertNotEqual(options, {},
                            'git(1)\'s OPTIONS section must be readable')
        for name in ('--literal-pathspecs', '--glob-pathspecs',
                     '--noglob-pathspecs', '--icase-pathspecs'):
            self.assertIn(name, options,
                          'git(1) documents %r and this checker must see '
                          'it: %r' % (name, sorted(options)))
        for name in ('-C', '--git-dir', '--work-tree'):
            self.assertIn(name, options,
                          'git(1) documents %r: %r' % (name, sorted(options)))

    def test_a_relocating_option_is_refused_and_an_inert_one_is_not(self):
        """The refusal is measured, so it does not refuse everything.

        A `git -c <key>=<value>` prefix does not move the repository, so a
        spelling that carries one is still MEASURED (#10415's `git -c` arm);
        a repository-location option is REFUSED.
        """
        self.assertIsNotNone(
            self.checker.refusal_reason('git -C /tmp/elsewhere reset --hard'),
            'a repository-location option must be REFUSED')
        self.assertIsNotNone(
            self.checker.refusal_reason('git --git-dir=/tmp/elsewhere/.git '
                                        'reset --hard'),
            'a repository-location option must be REFUSED')
        self.assertIsNone(
            self.checker.refusal_reason('git -c core.editor=true revert -n '
                                        '--no-edit <base>'),
            'a `git -c` prefix does not move the repository and must not be '
            'refused')
        self.assertIsNone(
            self.checker.refusal_reason('git revert -n --no-edit <base>'),
            'a command without a global option must not be refused')

    def test_a_configuration_that_names_a_program_is_refused(self):
        """A configuration injection can make git RUN a program.

        The same measurement that finds the relocating options finds this:
        the instrument's own command vocabulary is run with the injection in
        force, and a program planted for the probe that RUNS is visible.
        MEASURED on git itself: `git -c core.fsmonitor=<program> status
        --short` runs the program, `git -c core.hooksPath=<dir> checkout`
        runs the `post-checkout` hook, `git -c include.path=<file>` brings
        that file's keys with it, and `git -c core.editor=true` runs
        nothing at all -- so the last one is NOT refused, and the previous
        lane's `git -c` arm keeps being MEASURED.
        """
        for command in ('git -c core.fsmonitor=/tmp/evil status --short',
                        'git -c core.hooksPath=/tmp/evil checkout HEAD -- f',
                        'git --config-env=core.hooksPath=EVIL checkout '
                        'HEAD -- f',
                        'git -c include.path=/tmp/evil.conf checkout HEAD '
                        '-- f',
                        'git --exec-path=/tmp/evil checkout HEAD -- f'):
            with self.subTest(command=command):
                self.assertIsNotNone(
                    self.checker.refusal_reason(command),
                    'a configuration that names a program must be REFUSED: '
                    '%r' % command)
        for command in ('git -c core.editor=true revert -n --no-edit <base>',
                        'git -c core.pager=/tmp/evil status --short'):
            with self.subTest(command=command):
                self.assertIsNone(
                    self.checker.refusal_reason(command),
                    'a configuration that runs nothing in the instrument\'s '
                    'own vocabulary must not be refused: %r' % command)

    # -- helpers -----------------------------------------------------------

    # -- THE THREE DEFEATS rev-n150 MEASURED, AND THE FOURTH THIS LANE
    # MEASURED.  Each row is red under its own shape, and the environment
    # rows are run in a SUBPROCESS because the refusal is cached per process
    # in `_RELOCATION_CACHE`: an in-process environment sweep would silently
    # reuse the clean answer (rev-n150 N4).

    _HOSTILE = ('GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE',
                'GIT_OBJECT_DIRECTORY', 'GIT_ALTERNATE_OBJECT_DIRECTORIES',
                'GIT_COMMON_DIR', 'GIT_NAMESPACE', 'GIT_REPLACE_REF_BASE',
                'GIT_CEILING_DIRECTORIES', 'GIT_DISCOVERY_ACROSS_FILESYSTEM',
                'GIT_EXEC_PATH', 'GIT_CONFIG', 'GIT_CONFIG_GLOBAL',
                'GIT_CONFIG_SYSTEM', 'GIT_CONFIG_ENV', 'GIT_ATTR_NOSYSTEM',
                'GIT_SSH_COMMAND', 'GIT_ASKPASS', 'GIT_TERMINAL_PROMPT',
                'GIT_PAGER', 'PAGER', 'GIT_OPTIONAL_LOCKS', 'HOME')

    def _refusal_in_subprocess(self, env_overrides, command):
        """-> refusal_reason(command) in a FRESH process under `env_overrides`."""
        script = (
            'import importlib.util, json, sys\n'
            'spec = importlib.util.spec_from_file_location("lcf", sys.argv[1])\n'
            'm = importlib.util.module_from_spec(spec)\n'
            'spec.loader.exec_module(m)\n'
            'print(json.dumps(m.refusal_reason(sys.argv[2]) is None))\n')
        env = dict(os.environ)
        for key in list(env):
            if key.startswith('GIT_'):
                del env[key]
        env.update(env_overrides)
        env['PYTHONDONTWRITEBYTECODE'] = '1'
        proc = subprocess.run(
            [sys.executable, '-c', script, str(CHECKER), command],
            capture_output=True, text=True, timeout=600, env=env)
        self.assertEqual(proc.returncode, 0,
                         'the subprocess failed: %s' % proc.stderr)
        return json.loads(proc.stdout)

    def test_the_refusal_does_not_read_the_ambient_environment(self):
        """R3: ONE ambient `GIT_*` variable used to disable the refusal.

        `GIT_DIR=.git` is not a hostile construction -- it is what git ITSELF
        exports inside a hook -- and under it `-C`, `--git-dir=`,
        `--work-tree=` and `-c core.hooksPath=` all measured as inert, the
        verdict was ACCEPT with a 2-byte report, and the victim's HEAD, index
        tree and FILE CONTENT all changed (rev-n150 F2).  Every row below
        must answer exactly as the clean environment does.
        """
        commands = [
            'git -C /tmp/elsewhere reset --hard HEAD~1',
            'git --git-dir=/tmp/elsewhere/.git reset --hard HEAD~1',
            'git --work-tree=/tmp/elsewhere reset --hard HEAD~1',
            'git -c core.hooksPath=/tmp/evil checkout HEAD -- f',
        ]
        inert = 'git -c core.editor=true revert -n --no-edit <base>'
        for overrides in ({}, {'GIT_DIR': '.git'},
                          {'GIT_DIR': '/nonexistent/.git'},
                          {'GIT_WORK_TREE': '.'},
                          {'GIT_WORK_TREE': '/nonexistent'},
                          {'GIT_INDEX_FILE': '/tmp/nonexistent.idx'},
                          {'GIT_OBJECT_DIRECTORY': '/tmp/nonexistent'},
                          {'GIT_EXEC_PATH': '/usr/libexec/git-core'},
                          {'GIT_CONFIG_ENV': '/tmp/nonexistent.conf'},
                          {k: '/tmp/nonexistent' for k in self._HOSTILE}):
            for command in commands:
                with self.subTest(env=sorted(overrides), command=command):
                    self.assertFalse(
                        self._refusal_in_subprocess(overrides, command),
                        'a relocating / program-naming option must be '
                        'REFUSED under %r: %r'
                        % (sorted(overrides), command))
            with self.subTest(env=sorted(overrides), command=inert):
                self.assertTrue(
                    self._refusal_in_subprocess(overrides, inert),
                    'an inert configuration must still be MEASURED under '
                    '%r, or #10415\'s `git -c` arm stops being a '
                    'measurement' % sorted(overrides))

    def test_both_spellings_and_every_position_are_refused(self):
        """R1 + R2: the space spelling, and an option that is not the first.

        rev-n150 F1: `git --git-dir <path> reset --hard HEAD~1` returned
        `refusal_reason` None, `judge()` returned ACCEPT with a 2 BYTE
        report, and an unrelated repository's HEAD moved back a commit --
        because the probe could not run and the file's own fail-closed rule
        was conditional on `form == 'flag'`.  This lane measured a fourth in
        the same family: an option that is NOT the first global option was
        probed with the FIRST option's words, so
        `git --no-pager --git-dir=<path> reset --hard HEAD~1` was ACCEPTED
        and rewrote a repository.
        """
        refused = [
            'git --git-dir /tmp/elsewhere/.git reset --hard HEAD~1',
            'git --work-tree /tmp/elsewhere reset --hard HEAD~1',
            'git --exec-path /tmp/elsewhere status --short',
            'git --config-env core.hooksPath=EVIL checkout HEAD -- f',
            'git --no-pager --git-dir=/tmp/elsewhere/.git reset --hard '
            'HEAD~1',
            'git --no-pager --git-dir /tmp/elsewhere/.git reset --hard '
            'HEAD~1',
            'git --no-pager --no-advice --work-tree /tmp/elsewhere reset '
            '--hard HEAD~1',
        ]
        for command in refused:
            with self.subTest(command=command):
                self.assertIsNotNone(
                    self.checker.refusal_reason(command),
                    'must be REFUSED: %r' % command)
        # The reverse direction (#10403's class): a widening fix must not
        # silently narrow what is still measured.
        for command in ('git --namespace=ns status --short',
                        'git --namespace ns status --short',
                        'git --attr-source=/tmp/x status --short',
                        'git --attr-source /tmp/x status --short',
                        'git --no-pager status --short',
                        'git --literal-pathspecs status --short',
                        'git --glob-pathspecs status --short',
                        'git --noglob-pathspecs status --short',
                        'git --icase-pathspecs status --short',
                        'git -c core.editor=true revert -n --no-edit <base>',
                        'git -c core.worktree=/tmp/w status --short'):
            with self.subTest(command=command):
                self.assertIsNone(
                    self.checker.refusal_reason(command),
                    'must still be MEASURED: %r' % command)

    def test_the_includeif_class_is_refused(self):
        """R4: an injection whose condition matches only the sandbox.

        rev-n150 F3: `git -c includeIf.onbranch:checker.path=<file>` made
        `post-checkout` and `post-index-change` EXECUTE inside the
        instrument's sandbox, because `build_repo` fixes the synthetic
        branch to `checker` while the probe's own repository was left on
        git's default branch.  The probe's repository is now built by
        `build_repo` ITSELF, under an `lcf-`-prefixed directory.
        """
        for command in (
                'git -c includeIf.onbranch:checker.path=/tmp/evil.conf '
                'checkout <sha> -- <the files the fix MODIFIED>',
                'git -c includeIf.gitdir:/tmp/lcf-*/repo/.git.path='
                '/tmp/evil.conf checkout <sha> -- <the files the fix '
                'MODIFIED>',
                'git -c includeIf.gitdir:/tmp/lcf-*/repo/.path=/tmp/evil.conf '
                'checkout <sha> -- <the files the fix MODIFIED>',
                'git -c includeIf.gitdir:/tmp/lcf-*/repo/**.path='
                '/tmp/evil.conf checkout <sha> -- <the files the fix '
                'MODIFIED>',
                'git -c include.path=/tmp/evil.conf checkout <sha> -- <the '
                'files the fix MODIFIED>',
                'git -c core.hooksPath=/tmp/evil checkout <sha> -- <the files '
                'the fix MODIFIED>',
                'git -c core.fsmonitor=/tmp/evil status --short'):
            with self.subTest(command=command):
                self.assertIsNotNone(
                    self.checker.refusal_reason(command),
                    'must be REFUSED: %r' % command)

    def test_a_probe_that_cannot_run_is_fail_closed_for_every_form(self):
        """R1, with the probe's own failure forced.

        A probe that cannot answer has not shown the option to be inert, so
        it is refused whatever the option's form.  This row forces the
        failure by pointing the probe at a git binary that does not exist, so
        the rule is exercised for a FLAG, an `=<value>` option, an optional
        value and a space-separated value alike -- not only for the form the
        previous rule allowed.
        """
        for form, command in (
                ('flag', 'git --bare status --short'),
                ('eq', 'git --git-dir=/tmp/elsewhere/.git status --short'),
                ('eq-space', 'git --git-dir /tmp/elsewhere/.git status '
                             '--short'),
                ('opt', 'git --exec-path=/tmp/elsewhere status --short'),
                ('sep', 'git -C /tmp/elsewhere status --short')):
            with self.subTest(form=form, command=command):
                saved = self.checker._GIT_BIN
                saved_dirs = self.checker._PROBE_DIRS
                self.checker._GIT_BIN = '/nonexistent/git'
                self.checker._PROBE_DIRS = None
                self.checker._RELOCATION_CACHE.clear()
                try:
                    self.assertIsNotNone(
                        self.checker.refusal_reason(command),
                        'a probe that cannot run must be fail-closed for '
                        'form %r: %r' % (form, command))
                finally:
                    self.checker._GIT_BIN = saved
                    self.checker._PROBE_DIRS = saved_dirs
                    self.checker._RELOCATION_CACHE.clear()

    def _run_git(self, repo, *args):
        # NO `GIT_*` variable is INHERITED (issue #11336): with `GIT_DIR`
        # exported, `git -C <repo>` would act on THAT repository instead of
        # the throwaway one -- and the `git config user.*` calls below would
        # write the identity into the CALLER's configuration.
        proc = subprocess.run(['git', '-C', str(repo)] + list(args),
                              capture_output=True, text=True, timeout=120,
                              env=clean_git_env({
                                  'GIT_AUTHOR_NAME': 'v',
                                  'GIT_AUTHOR_EMAIL': 'v@example.invalid',
                                  'GIT_COMMITTER_NAME': 'v',
                                  'GIT_COMMITTER_EMAIL': 'v@example.invalid'}))
        self.assertEqual(proc.returncode, 0,
                         'git %r failed: %s' % (args, proc.stderr))
        return proc

    def _head_of(self, repo):
        return self._run_git(repo, 'rev-parse', 'HEAD').stdout.strip()


if __name__ == '__main__':
    unittest.main()
