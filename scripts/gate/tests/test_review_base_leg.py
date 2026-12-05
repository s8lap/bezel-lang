"""Tests for scripts/review_base_leg.py (check 12's base-leg certification).

`scripts/review_base_leg.py` is the one-command form of check 12's four facts
(`docs/ops/review-contract.md`).  No sweep check and no gate script calls it -
the reviewer does, by hand - so THIS file is what keeps it honest: the gate's
`python3 -m unittest discover -s scripts/gate/tests` runs it.

What is asserted here:

  * the script's own `--self-test` passes, so the detector still fires on every
    shape that leaves the certified tree;
  * the two shapes a hand-written KIND WHITELIST missed are detected.  That
    whitelist is the defect `rev-n62` rejected (issue #10335's fix-forward):
    `scripts/check_deprecated_jit_oracle.py`'s `bare_grep` control walks
    `tests/` with `_iter_files(tests_dir, cpp_only=False, skip_support=False)`
    and counts `runJit(` in EVERY file it finds, so an ignored
    `tests/**/*.txt` moves a baselined count and reds the sweep while a
    kind-filtered F4 certified the tree as "the working tree IS the base leg".
    MEASURED on r30-c1: `bare_grep ROSE: baseline 16, tree has 17 (+1)` with
    `--strict` rc=1, while the kind-filtered F4 exited 0;
  * F4 has no kind filter under ANY root, not only under `tests/`, and no
    exclusion list: an ignored file of an arbitrary suffix under `src/` fails
    too, and the module carries no kind constant at all;
  * an ignored file OUTSIDE the four roots does NOT fire - `build/` is ignored
    in its entirety by design, so the roots are the only scoping F4 has;
  * no fact is a PASS by default: a git command that FAILS is CANNOT MEASURE,
    because an empty listing from a failed command is not an empty filesystem;
  * an index entry flagged `assume-unchanged` or `skip-worktree` is CANNOT
    MEASURE, not a PASS.  `git diff --quiet` skips such a file, so the
    comparison the fact (ii) names is SUPPRESSED for it: a tracked file
    edited in place and then flagged reads as CLEAN (issue #10349, the shape
    `rev-n70` found in the #10335 certification - a command that SUCCEEDS
    and reports the wrong thing);
  * the certified path must be the worktree's TOP LEVEL.  Every listing and
    every pathspec is resolved against the current directory, so a
    subdirectory narrows F3 and F4 silently - and F2 too under
    `diff.relative=true` - which is the same "succeeds but wrong" shape;
  * a git that CANNOT BE RUN is CANNOT MEASURE, not a FAIL.  `git` runs as a
    child process and a child process can fail to START: `git` is absent from
    PATH, or `--repo` names a path that does not exist or is a file.  The
    script used to let the OSError escape as a traceback and exit 1, so an
    inability to MEASURE read as a failure OF THE LEG (issue #10353);
  * the four roots still cover every top-level directory the sweep's checks
    name.  This is the one list the script carries, so it is re-derived here
    from `scripts/gate_full_cycle.sh` rather than trusted;
  * the exit codes a reviewer acts on: 0 certified, 1 not certified, 2
    unmeasured;
  * the script is not a sweep check, so no gate verdict moves.
"""

import importlib.util
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, os.pardir, os.pardir, os.pardir))
SCRIPT = os.path.join(REPO, 'scripts', 'review_base_leg.py')
GATE_FULL_CYCLE = os.path.join(REPO, 'scripts', 'gate_full_cycle.sh')

# A quoted literal that could name a repo-relative path.  Deliberately crude:
# it matches comments and docstrings as well as code, so it OVER-collects.  An
# over-collecting guard fails in the safe direction - it asks a human to look
# when a check starts naming a new top-level directory - while an
# under-collecting one would let a real root escape unnoticed.
PATH_LITERAL = re.compile(
    r"""'([A-Za-z_.][\w.*-]*(?:/[\w.*-]+)*)'"""
    r"""|"([A-Za-z_.][\w.*-]*(?:/[\w.*-]+)*)\"""")

# Top-level directories a sweep check may name that F4 deliberately does NOT
# scan.  Adding an entry here is a decision with a reason, never a default.
OUTSIDE_ROOTS = {
    'build': 'check_dangling_capture.py reads build/compile_commands.json and '
             'check_internal_residual.py resolves <root>/build/bezelc, both '
             'by FIXED path; build/ is ignored in its entirety by design (it '
             'holds the compiler and the compile DB), so no certification '
             'could require it empty',
}

# The suffix of the probe that reproduces the rev-n62 residual: it is read by
# `bare_grep` and it is NOT in the eleven-kind whitelist the rejected revision
# carried.
RESIDUAL_TEXT = 'void f() { runJit(src); }\n'


def load_script():
    spec = importlib.util.spec_from_file_location('review_base_leg', SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def sweep_checks():
    """The check list `scripts/ratchet_sweep.sh` derives from the gate cycle."""
    with open(GATE_FULL_CYCLE, encoding='utf-8') as f:
        return sorted(set(re.findall(r'scripts/check_[a-z_0-9]+\.py', f.read())))


def tracked_top_level_dirs():
    """The repo's own top-level directories, read from HEAD.

    Deliberately NOT `os.listdir(REPO)`: a fresh checkout has no `build/` and
    no `scratch/`, so a filesystem-derived set would make this guard's verdict
    depend on which checkout it runs in - and would let a root escape
    unnoticed in exactly the ones where nothing has been built yet.
    """
    out = subprocess.run(('git', 'ls-tree', '-d', '--name-only', 'HEAD'),
                         cwd=REPO, stdout=subprocess.PIPE, text=True,
                         check=True).stdout
    return {ln.strip() for ln in out.splitlines() if ln.strip()}


def named_top_level_dirs():
    """-> {first path segment: {checks naming it}} for every quoted literal."""
    named = {}
    for rel in sweep_checks():
        path = os.path.join(REPO, rel)
        with open(path, encoding='utf-8', errors='replace') as f:
            text = f.read()
        for m in PATH_LITERAL.finditer(text):
            lit = m.group(1) or m.group(2)
            named.setdefault(lit.split('/')[0], set()).add(rel)
    return named


class SelfTest(unittest.TestCase):
    def test_self_test_exits_zero(self):
        r = subprocess.run([sys.executable, SCRIPT, '--self-test'],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True)
        self.assertEqual(r.returncode, 0, r.stdout)
        # A green that matched nothing is the failure mode this guards: require
        # the self-test to have exercised BOTH ignored shapes, not just the
        # `.cpp` one the rejected revision's self-test covered.
        self.assertIn('IGNORED *_test.cpp under tests/', r.stdout)
        self.assertIn('IGNORED *.txt under tests/', r.stdout)


class KindFilterRegression(unittest.TestCase):
    """F4 must fire on an ignored file of ANY kind, under ANY of the roots."""

    def setUp(self):
        self.mod = load_script()
        self._tmp = tempfile.TemporaryDirectory(prefix='review-base-leg-test-')
        self.td = self._tmp.name
        self.base = self.mod._seed_repo(self.td)

    def tearDown(self):
        self._tmp.cleanup()

    def write(self, rel, text=RESIDUAL_TEXT):
        path = os.path.join(self.td, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w') as f:
            f.write(text)
        return path

    def test_clean_base_leg_certifies(self):
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertTrue(ok, facts)
        self.assertEqual([s for _, s, _ in facts], ['PASS'] * 4)

    def test_ignored_txt_under_tests_fails(self):
        """The rev-n62 residual: a `.txt` under tests/ moves `bare_grep`."""
        self.write('tests/ignored/artifact.txt')
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertFalse(ok, facts)
        self.assertIn('F4 no ignored file under the roots',
                      [n for n, s, _ in facts if s == 'FAIL'])

    def test_ignored_arbitrary_suffix_under_src_fails(self):
        """No kind whitelist anywhere, not only under tests/."""
        self.write('src/ignored/artifact.zzz')
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertFalse(ok, facts)

    def test_ignored_arbitrary_suffix_under_docs_fails(self):
        self.write('docs/artifact.zzz')
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertFalse(ok, facts)

    def test_no_kind_constant_survives(self):
        """The rejected revision's mechanism, named, so it cannot come back."""
        self.assertFalse(hasattr(self.mod, 'READ_KINDS'),
                         'a kind whitelist in review_base_leg.py is the defect '
                         'rev-n62 rejected: bare_grep reads every file under '
                         'tests/, so no kind list can be complete')

    def test_ignored_file_outside_the_roots_does_not_fire(self):
        """build/ is ignored by design; the roots are the only scoping."""
        self.write('build/artifact.txt')
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertTrue(ok, facts)

    def test_unmeasurable_base_ref_is_not_a_pass(self):
        ok, facts = self.mod.certify(self.td, 'no-such-ref')
        self.assertFalse(ok)
        self.assertIn('CANNOT MEASURE', [s for _, s, _ in facts])

    def test_failed_git_listing_is_not_a_pass(self):
        """An empty listing from a FAILED git command is not an empty tree.

        This is the same false accept #10335 is about, reached by a different
        road: if F3/F4 read a git failure as "nothing found", the script would
        print "the working tree IS the base leg" for a leg it never measured.
        """
        mod, real = self.mod, self.mod.git

        def flaky(repo, *args):
            if args and args[0] == 'ls-files':
                return 128, 'fatal: simulated failure\n'
            return real(repo, *args)

        mod.git = flaky
        try:
            ok, facts = mod.certify(self.td, self.base)
        finally:
            mod.git = real
        self.assertFalse(ok, facts)
        states = {n: s for n, s, _ in facts}
        self.assertEqual(states['F3 no untracked file'], 'CANNOT MEASURE')
        self.assertEqual(states['F4 no ignored file under the roots'],
                         'CANNOT MEASURE')


class IndexFlags(unittest.TestCase):
    """An index flag that SUPPRESSES the comparison is CANNOT MEASURE.

    `git diff --quiet` skips a file whose index entry is marked
    `assume-unchanged` or `skip-worktree` - the flag tells git to pretend
    the file has not changed - and `git status --short` is blind to it as
    well.  So a tracked file edited in place and then flagged reads as
    CLEAN, and the certification would certify a leg whose working-tree
    content differs from the base tree: the false accept #10335 exists to
    close, reached by a different road (#10349).
    """

    def setUp(self):
        self.mod = load_script()
        self._tmp = tempfile.TemporaryDirectory(prefix='review-base-leg-flag-')
        self.td = self._tmp.name
        self.base = self.mod._seed_repo(self.td)

    def tearDown(self):
        self._tmp.cleanup()

    def run_script(self, *args):
        return subprocess.run([sys.executable, SCRIPT] + list(args),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True)

    def flag(self, path, *flags):
        """Edit `path` in place and mark its index entry with `flags`."""
        full = os.path.join(self.td, path)
        with open(full, 'a') as f:
            f.write('// edited in place\n')
        subprocess.run(('git', 'update-index') + flags + (path,), cwd=self.td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def assert_flagged_edit_is_invisible(self):
        """The PREMISE of the defect, asserted inside the rows below - so
        they cannot pass vacuously: the file on disk really differs from
        the index, and `git diff --quiet` really cannot see it."""
        r = subprocess.run(('git', 'diff', '--quiet'), cwd=self.td,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.assertEqual(r.returncode, 0,
                         'the premise: git diff cannot see the flagged edit')
        idx = subprocess.run(('git', 'show', ':src/a.cpp'), cwd=self.td,
                             stdout=subprocess.PIPE, text=True).stdout
        with open(os.path.join(self.td, 'src', 'a.cpp')) as f:
            self.assertNotEqual(f.read(), idx,
                                'the premise: the file on disk really differs')

    def test_assume_unchanged_entry_is_cannot_measure(self):
        self.flag('src/a.cpp', '--assume-unchanged')
        self.assert_flagged_edit_is_invisible()
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertFalse(ok, facts)
        states = {n: s for n, s, _ in facts}
        self.assertEqual(states['F2 worktree == index'], 'CANNOT MEASURE')

    def test_skip_worktree_entry_is_cannot_measure(self):
        """The sibling flag: it suppresses the same comparison."""
        self.flag('src/a.cpp', '--skip-worktree')
        self.assert_flagged_edit_is_invisible()
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertFalse(ok, facts)
        states = {n: s for n, s, _ in facts}
        self.assertEqual(states['F2 worktree == index'], 'CANNOT MEASURE')

    def test_flagged_index_exits_two(self):
        """The refusal is routed into the EXISTING exit-2 path."""
        self.flag('src/a.cpp', '--assume-unchanged')
        r = self.run_script('--repo', self.td, self.base)
        self.assertEqual(r.returncode, 2, r.stdout)
        self.assertIn('COULD NOT MEASURE', r.stdout)

    def test_clearing_the_flag_certifies_again(self):
        """The refusal is not permanent: the printed remedy works."""
        self.flag('src/a.cpp', '--assume-unchanged')
        subprocess.run(('git', 'update-index', '--no-assume-unchanged',
                        '--no-skip-worktree', 'src/a.cpp'), cwd=self.td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(('git', 'checkout', '-q', '--', 'src/a.cpp'), cwd=self.td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        ok, facts = self.mod.certify(self.td, self.base)
        self.assertTrue(ok, facts)


class CertifiedTarget(unittest.TestCase):
    """The certified path must be the worktree's TOP LEVEL.

    Every listing and every pathspec is resolved against the CURRENT
    DIRECTORY, so a subdirectory narrows the measurement silently: from a
    subdirectory `git ls-files --others --exclude-standard` reports only the
    files UNDER it, and the four roots' pathspecs match nothing.  Each of
    those commands SUCCEEDS and returns an answer the fact then misreads as
    a whole-tree answer - the same class as the index flags.
    """

    def setUp(self):
        self.mod = load_script()
        self._tmp = tempfile.TemporaryDirectory(prefix='review-base-leg-target-')
        self.td = self._tmp.name
        self.base = self.mod._seed_repo(self.td)

    def tearDown(self):
        self._tmp.cleanup()

    def run_script(self, *args):
        return subprocess.run([sys.executable, SCRIPT] + list(args),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True)

    def test_subdirectory_repo_is_not_a_pass(self):
        """The shape: an untracked file at the TOP level and an ignored file
        under `tests/` are invisible from a subdirectory."""
        with open(os.path.join(self.td, 'root_untracked.txt'), 'w') as f:
            f.write('untracked\n')
        os.makedirs(os.path.join(self.td, 'tests', 'ignored'), exist_ok=True)
        with open(os.path.join(self.td, 'tests', 'ignored', 'artifact.txt'),
                  'w') as f:
            f.write(RESIDUAL_TEXT)
        r = self.run_script('--repo', os.path.join(self.td, 'src'), self.base)
        self.assertEqual(r.returncode, 2, r.stdout)
        self.assertIn('COULD NOT MEASURE', r.stdout)


class ExitCodes(unittest.TestCase):
    """The three exits a reviewer acts on: 0 certified, 1 not, 2 unmeasured."""

    def setUp(self):
        self.mod = load_script()
        self._tmp = tempfile.TemporaryDirectory(prefix='review-base-leg-exit-')
        self.td = self._tmp.name
        self.base = self.mod._seed_repo(self.td)

    def tearDown(self):
        self._tmp.cleanup()

    def run_script(self, *args):
        return subprocess.run([sys.executable, SCRIPT] + list(args),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True)

    def test_clean_leg_exits_zero(self):
        r = self.run_script('--repo', self.td, self.base)
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertIn('the working tree IS the base leg', r.stdout)

    def test_ignored_file_exits_one(self):
        path = os.path.join(self.td, 'tests', 'ignored', 'artifact.txt')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w') as f:
            f.write(RESIDUAL_TEXT)
        r = self.run_script('--repo', self.td, self.base)
        self.assertEqual(r.returncode, 1, r.stdout)
        self.assertIn('NOT CERTIFIED', r.stdout)

    def test_unusable_base_ref_exits_two(self):
        r = self.run_script('--repo', self.td, 'no-such-ref')
        self.assertEqual(r.returncode, 2, r.stdout)
        self.assertIn('COULD NOT MEASURE', r.stdout)

    def test_not_a_worktree_exits_two(self):
        with tempfile.TemporaryDirectory() as plain:
            r = self.run_script('--repo', plain, self.base)
            self.assertEqual(r.returncode, 2, r.stdout)


class UnrunnableGit(unittest.TestCase):
    """A git that CANNOT BE RUN is CANNOT MEASURE, not a FAIL (#10353).

    `git()` runs git as a child process, and a child process can fail to
    START: `git` is absent from PATH, or the working directory does not exist
    or is not a directory, so `subprocess.run` raises OSError before git ever
    runs.  The script used to let that escape as a traceback and exit 1, so
    an inability to MEASURE read as a failure OF THE LEG - a claim about the
    tree that was never measured, and indistinguishable from a real FAIL to
    anything reading the exit code.

    The four exit-code rows below are RED on the pre-fix script, which exits 1
    (and prints a traceback) where they require 2.  The two rows after them
    are about what the script SAYS rather than what it returns, and they are
    RED on the pre-#10366 script for the same reason: the text was wrong.
    """

    def setUp(self):
        self.mod = load_script()
        self._tmp = tempfile.TemporaryDirectory(
            prefix='review-base-leg-unrunnable-')
        self.td = self._tmp.name
        self.base = self.mod._seed_repo(self.td)

    def tearDown(self):
        self._tmp.cleanup()

    def run_script(self, *args, **kw):
        env = kw.pop('env', None)
        return subprocess.run([sys.executable, SCRIPT] + list(args),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, env=env)

    def test_git_absent_from_path_exits_two(self):
        """Route 1: `git` cannot be executed at all."""
        empty_bin = os.path.join(self.td, 'no-git-on-this-path')
        os.makedirs(empty_bin, exist_ok=True)
        env = dict(os.environ)
        env['PATH'] = empty_bin
        r = self.run_script('--repo', self.td, self.base, env=env)
        self.assertEqual(r.returncode, 2, r.stdout)
        self.assertIn('COULD NOT MEASURE', r.stdout)
        self.assertNotIn('Traceback', r.stdout)

    def test_nonexistent_repo_exits_two(self):
        """Route 2: `--repo` names a path that does not exist."""
        r = self.run_script('--repo', os.path.join(self.td, 'no-such-dir'),
                            self.base)
        self.assertEqual(r.returncode, 2, r.stdout)
        self.assertIn('COULD NOT MEASURE', r.stdout)
        self.assertNotIn('Traceback', r.stdout)

    def test_repo_that_is_a_file_exits_two(self):
        """Route 3: `--repo` names a FILE, so it is not a directory."""
        path = os.path.join(self.td, 'a-file')
        with open(path, 'w') as f:
            f.write('not a directory\n')
        r = self.run_script('--repo', path, self.base)
        self.assertEqual(r.returncode, 2, r.stdout)
        self.assertIn('COULD NOT MEASURE', r.stdout)
        self.assertNotIn('Traceback', r.stdout)

    def test_git_helper_never_raises(self):
        """The docstring's claim, checked by the behaviour it describes."""
        rc, out = self.mod.git(os.path.join(self.td, 'no-such-dir'),
                               'rev-parse', '--git-dir')
        self.assertNotEqual(rc, 0,
                            'an unrunnable git must not read as success')
        self.assertIn('does not exist', out)

    def test_git_docstring_documents_the_unrunnable_rc(self):
        """The docstring must name the rc it reports when git cannot run."""
        self.assertIn('GIT_UNRUNNABLE', self.mod.git.__doc__)

    def test_git_docstring_does_not_claim_to_never_raise(self):
        """The summary must name the exception class it does NOT raise (#10366).

        `git()` catches OSError and only OSError, so the unqualified "Never
        raises." was false: `repo=None` raises TypeError out of `os.path.isdir`,
        an ARGUMENT carrying a NUL byte raises ValueError out of
        `subprocess.run`, and `git(dir, 123)` - an ARGUMENT that is not
        path-like - raises TypeError out of `subprocess.run`.  None of them is
        reachable from the script, but a claim that is false where the evidence
        is next to it is still a false claim, so the summary names the class it
        does guarantee and the body names a FLOOR of raising shapes (#10371),
        not a closed set: an `int` `repo` naming an OPEN DIRECTORY fd and an
        OUT-OF-RANGE integer both raise as well.
        """
        summary = self.mod.git.__doc__.splitlines()[0]
        self.assertIn('OSError', summary)
        self.assertNotIn('Never raises.', summary)
        self.assertIn('TypeError', self.mod.git.__doc__)
        self.assertIn('ValueError', self.mod.git.__doc__)

    @unittest.skipIf(os.geteuid() == 0,
                     'root can enter a mode-000 directory: the shape cannot be '
                     'built')
    def test_unsearchable_working_directory_names_the_directory(self):
        """A path that cannot be ENTERED must not be blamed on git (#10366).

        `subprocess.run` raises OSError naming the path that failed: the
        WORKING DIRECTORY when the child could not enter it, the PROGRAM
        (`git`) when the exec itself failed.  The errno number cannot tell
        the two apart - EACCES is "git is not executable" AND "the directory
        is not searchable" - so the message has to say which one failed.  An
        operator told "git could not be executed" goes looking for a missing
        binary when the real problem is permissions on a path.
        """
        blocked = os.path.join(self.td, 'blocked')
        os.makedirs(blocked, exist_ok=True)
        os.chmod(blocked, 0)
        try:
            rc, out = self.mod.git(blocked, 'rev-parse', '--git-dir')
        finally:
            os.chmod(blocked, 0o700)
        self.assertEqual(rc, self.mod.GIT_UNRUNNABLE, out)
        self.assertIn('the working directory', out)
        self.assertIn(blocked, out)
        self.assertNotIn('git could not be executed', out)


class RootCoverage(unittest.TestCase):
    """SCAN_ROOTS must cover every top-level directory the sweep's checks name."""

    def test_scan_roots_cover_every_root_the_checks_name(self):
        mod = load_script()
        roots = set(mod.SCAN_ROOTS)
        # The repo's own top-level dirs plus the documented exceptions: a
        # directory that is untracked BY DESIGN (`build/`) is still a root a
        # check may name, and it must be judged, not skipped.
        top = tracked_top_level_dirs() | set(OUTSIDE_ROOTS)
        checks = sweep_checks()
        # The derivation itself must still work; a regex that silently stopped
        # matching would turn this whole test into a green that means nothing.
        self.assertGreaterEqual(len(checks), 26)
        named = named_top_level_dirs()
        for rel in checks:
            self.assertTrue(os.path.exists(os.path.join(REPO, rel)),
                            '%s is named by gate_full_cycle.sh but is missing'
                            % rel)
        outside = {first: sorted(v) for first, v in named.items()
                   if first in top and first not in roots
                   and first not in OUTSIDE_ROOTS}
        self.assertEqual(
            outside, {},
            'a sweep check names a top-level directory F4 does not scan: extend '
            'SCAN_ROOTS in scripts/review_base_leg.py, or add the root to '
            'OUTSIDE_ROOTS here with the reason it cannot be scanned')

    def test_every_documented_exception_is_still_named_by_a_check(self):
        """A stale exception would silently widen the hole; keep it honest.

        The reason a root is in OUTSIDE_ROOTS is that a check reads a fixed
        path under it, so the assertion is that a check STILL names it - not
        that the directory exists on disk: `build/` is untracked by design and
        a fresh worktree does not have one at all.
        """
        named = named_top_level_dirs()
        for root, reason in OUTSIDE_ROOTS.items():
            # assertTrue, not assertIn: assertIn would print the whole
            # literal map as the failure message.
            self.assertTrue(
                root in named,
                'no sweep check names %s/ any more, so this documented '
                'exception is stale and silently widens the hole: remove it '
                'from OUTSIDE_ROOTS.  Reason on record: %s' % (root, reason))
            self.assertTrue(reason.strip())


class GateIsolation(unittest.TestCase):
    def test_script_is_not_a_sweep_check(self):
        """Not named check_*.py, and not in the sweep's derived list."""
        self.assertFalse(os.path.basename(SCRIPT).startswith('check_'))
        self.assertNotIn('scripts/review_base_leg.py', sweep_checks())


if __name__ == '__main__':
    unittest.main()
