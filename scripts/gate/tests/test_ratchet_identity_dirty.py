"""#11332: a tree that was NOT MEASURED is not a clean tree, and a read-only
git call must not take a lock.

MEASURED before the fix: `scripts/ratchet_identity.py` ran
`git status --porcelain` with a 30 s limit and NO `--no-optional-locks`.
`git status` REFRESHES the index and takes `index.lock` for the duration, so
a process killed at the limit leaves the lock behind -- four lanes measured
a 0-byte `index.lock` with no holder on 2026-12-23 -- and every later git
command in that worktree then fails.  And when the call produced no answer
at all, the identity said `dirty=no`: a statement about a tree nobody looked
at, which a reader cannot tell from a measured clean tree.

The rows live in their own module because the file that carries the rest of
this module's rows is ALSO the file that carries a #11336 repair (the git
calls of its own fixtures), and a file belongs to ONE commit.
"""
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

from orch_tools_support import SCRIPTS

sys.path.insert(0, str(SCRIPTS))
from git_sandbox import clean_git_env  # noqa: E402

MODULE = 'ratchet_identity.py'


class DirtyAndLockTest(unittest.TestCase):
    """The tree's state, and the lock a read-only git call must not take."""

    def setUp(self):
        sys.path.insert(0, str(SCRIPTS))
        self.addCleanup(sys.path.remove, str(SCRIPTS))
        import ratchet_identity
        self.mod = ratchet_identity

    def _fake_git(self, td, body):
        """A `git` on PATH that runs `body`; -> the directory holding it."""
        bindir = pathlib.Path(td) / 'bin'
        bindir.mkdir(parents=True, exist_ok=True)
        script = bindir / 'git'
        script.write_text('#!/bin/sh\n' + body)
        script.chmod(0o755)
        return bindir

    def _with_path(self, bindir):
        old = os.environ.get('PATH', '')
        os.environ['PATH'] = str(bindir) + os.pathsep + old
        self.addCleanup(os.environ.__setitem__, 'PATH', old)

    def test_a_tree_whose_state_cannot_be_read_says_unknown(self):
        """The THIRD value: `git status` gave no answer -> `dirty=unknown`.

        Before the fix this said `dirty=no` -- a CLEAN tree, on a tree nobody
        measured -- and every reader took it at face value.
        """
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-unknown-') as td:
            bindir = self._fake_git(td, 'exit 1\n')
            self._with_path(bindir)
            ident = self.mod.suffix(str(pathlib.Path(td) / 'tree'),
                                    str(SCRIPTS / MODULE))
            self.assertIn('dirty=unknown', ident,
                          'a tree whose state was not measured must not be '
                          'reported as clean: %r' % ident)
            self.assertNotIn('dirty=no', ident,
                             'the not-measured tree was reported as clean: %r'
                             % ident)

    def test_the_read_only_git_calls_take_no_optional_lock(self):
        """`git status` refreshes the index and takes `index.lock` for it.

        A process killed at the module's own 30 s limit leaves that lock
        behind, and every later git command in that worktree fails.  So the
        read must be lock-free: `--no-optional-locks` tells git not to take
        the optional lock at all, and then a kill leaves nothing behind.
        """
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-lock-') as td:
            argv_file = pathlib.Path(td) / 'argv'
            bindir = self._fake_git(
                td, 'printf "%%s\\n" "$*" >> "%s"\nexit 1\n' % argv_file)
            self._with_path(bindir)
            self.mod.suffix(str(pathlib.Path(td) / 'tree'),
                             str(SCRIPTS / MODULE))
            seen = argv_file.read_text()
            self.assertTrue(
                seen.strip(),
                'the fake git was never called, so the option was never seen')
            self.assertIn('--no-optional-locks', seen,
                          'the read-only git call took the optional lock: %r'
                          % seen)

    def test_a_measured_tree_still_says_yes_or_no(self):
        """THE CONTROL: the third value must not swallow the two real ones.

        A clean repository says `dirty=no`; one with an uncommitted file says
        `dirty=yes`.  Without this row the third value could swallow both and
        every tree would read as unmeasured.
        """
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-real-') as td:
            repo = pathlib.Path(td) / 'repo'
            repo.mkdir()
            # NO `GIT_*` variable is INHERITED (issue #11336): with `GIT_DIR`
            # exported, `git -C <repo> add -A` stages into the CALLER's index
            # and `git -C <repo> commit` commits into the CALLER's history.
            subprocess.run(['git', '-C', str(repo), 'init', '-q', '-b', 'main'],
                           check=True, capture_output=True,
                           env=clean_git_env())
            (repo / 'f').write_text('one\n')
            subprocess.run(['git', '-C', str(repo), 'add', '-A'], check=True,
                           capture_output=True, env=clean_git_env())
            subprocess.run(['git', '-C', str(repo),
                            '-c', 'user.email=a@b.invalid', '-c', 'user.name=t',
                            'commit', '-q', '-m', 'init'], check=True,
                           capture_output=True, env=clean_git_env())
            clean = self.mod.suffix(str(repo), str(SCRIPTS / MODULE))
            self.assertIn('dirty=no', clean,
                          'a clean repository must read as clean: %r' % clean)
            (repo / 'g').write_text('two\n')
            # The module CACHES the identity per (tree, checker) -- a tree's
            # identity does not change while one checker runs -- so the second
            # measurement names a second checker, which is the same tree read
            # again by a different caller.
            dirty = self.mod.suffix(str(repo), str(SCRIPTS / 'ratchet_sweep.sh'))
            self.assertIn('dirty=yes', dirty,
                          'a tree with an uncommitted file must read as dirty: %r'
                          % dirty)


if __name__ == "__main__":
    unittest.main()
