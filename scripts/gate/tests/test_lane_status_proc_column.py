"""#10385: `scripts/lane_status.sh`'s PROC column must count only the processes
that name the lane's worktree -- including when the path carries a NEWLINE.

`proc_hits()` built its cmdline-matching pattern OUT OF the worktree path and
handed it to `grep -cE`.  GNU grep splits a pattern at a NEWLINE into separate
patterns, so for a path carrying a newline:

* the path's TAIL became an INDEPENDENT alternative, so the column counted
  processes that have nothing to do with the lane (an over-count); and
* a tail carrying an ERE metacharacter made the whole pattern INVALID, so
  `grep` failed, `m` came back as the EMPTY string, and the column read ZERO
  for a lane that was busy -- which also fires the `<-- STALL?` marker and
  feeds `scripts/run_status.sh`'s "lane build proc(s) live" figure.

A fixed-string match (`grep -F`) splits at a newline too, so it is not the fix.
The fix matches the path LITERALLY against each process's own cmdline, read
from /proc (NUL-separated, so a newline inside a path survives intact -- and
`pgrep -a` prints that newline as a SPACE).

Every row is a DISCRIMINATING PAIR: the process that names the worktree must be
counted, the process that names only the path's TAIL must not be, and the
ORDINARY (newline-free) path is asserted as the CONTROL half of the same row --
the repo's own style, see `test_reapers.py`'s "control:" assertions -- so there
is no row here that is green on the base.

The THIRD row (#10392) is the DISCRIMINATING row against two wrong fixes that
leave the first two GREEN: STRIPPING the newline from the path before matching
(the producer's brief forbade it) and matching with `grep -F` (the commit body
argues against it).  Under either, the effective needle becomes the path's FIRST
LINE, so a process naming a SIBLING path that shares that prefix is counted --
the very over-count the fix exists to stop.
"""
import pathlib
import subprocess
import tempfile
import time
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env

# Directory names carrying a NEWLINE, as Python literals.  The newline is
# INSIDE the last component, so the table's WORKTREE column (the basename)
# carries it too and the row is printed across TWO physical lines.
NL_DIR = "dir\nnlhere"
# The same shape, but the tail carries an ERE metacharacter: the split
# pattern's second branch is then an INVALID ERE.
META_DIR = "dir\nnl[here"

# The word that follows the newline in NL_DIR -- what the split pattern turned
# into an independent alternative.
NL_TAIL = "nlhere"

# A SIBLING of NL_DIR: it shares NL_DIR's TRUNCATED PREFIX (everything before
# the newline) but is NOT the path itself.  #10392: under the two wrong fixes
# that leave the first two rows green -- stripping the newline from the path
# before the match, and matching with `grep -F` on the split pattern -- the
# effective needle is the path's FIRST LINE, and this sibling's path contains
# that first line, so the process naming it is counted against the lane.
SIBLING_DIR = "dir-sibling"


def proc_column(out, branch):
    """The PROC column of the table row whose BRANCH column is `branch`.

    The row of a newline-carrying worktree is printed across two physical lines
    (the WORKTREE column holds the newline), so the row is found by its BRANCH
    column rather than by its position.
    """
    for line in out.splitlines():
        f = line.split()
        if len(f) >= 6 and f[1] == branch:
            return int(f[5])
    return None


class LaneStatusProcColumnTest(unittest.TestCase):
    """One repo, three worktrees: two whose paths carry a newline (one with an
    ERE metacharacter in its tail) and one plain control."""

    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="proc-col-")
        cls.tmp = pathlib.Path(cls._tmp.name).resolve()
        cls.env = git_env(cls.tmp.name)
        cls.repo = Repo(str(cls.tmp / "repo"), cls.env)
        cls.repo.git("update-ref", "refs/remotes/origin/main", "HEAD")
        for br in ("nlbranch", "plainbranch", "metabranch"):
            cls.repo.git("branch", br, "main")
        # `git worktree add` stores the path VERBATIM -- a newline in it is
        # carried into `git worktree list --porcelain` as a second line.
        cls.nl_wt = cls.tmp / "wt" / NL_DIR
        cls.meta_wt = cls.tmp / "wt" / META_DIR
        cls.plain_wt = cls.tmp / "wt" / "plain"
        cls.repo.git("worktree", "add", "-q", str(cls.nl_wt), "nlbranch")
        cls.repo.git("worktree", "add", "-q", str(cls.meta_wt), "metabranch")
        cls.repo.git("worktree", "add", "-q", str(cls.plain_wt), "plainbranch")
        # The path the tail-only process names: it carries the path's TAIL but
        # not the path, so the split pattern counted it against the lane.
        cls.tail_wt = cls.tmp / "other" / NL_TAIL
        cls.unrelated_wt = cls.tmp / "other" / "unrelated"
        # The SIBLING path (#10392): it shares the newline path's TRUNCATED
        # PREFIX but is not the path, so a needle reduced to the first line
        # would count a process naming it.
        cls.sibling_wt = cls.tmp / "wt" / SIBLING_DIR

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    # -- helpers ----------------------------------------------------------

    def spawn(self, argv0):
        """A live process whose command line is exactly `argv0`.

        `executable=` keeps the real program (/bin/sleep, so it lives) while
        argv[0] is the text we want, so /proc/<pid>/cmdline carries it
        verbatim -- including a newline, which `pgrep -a` prints as a SPACE.
        The cwd is the temp root, never inside a worktree, so the tool's
        cwd-based count cannot see it either.
        """
        p = subprocess.Popen([argv0, "900"], executable="/bin/sleep",
                             cwd=str(self.tmp))
        self.addCleanup(self._reap, p)
        return p

    @staticmethod
    def _reap(p):
        try:
            p.kill()
            p.wait(timeout=10)
        except Exception:
            pass

    def proc_for(self, path, branch):
        """The PROC column lane_status.sh reports for `path`."""
        out = subprocess.run([str(SCRIPTS / "lane_status.sh"), str(path)],
                             cwd=str(self.tmp), env=self.env,
                             capture_output=True, text=True)
        col = proc_column(out.stdout, branch)
        self.assertIsNotNone(
            col, "no row for branch %r in lane_status.sh's output:\n%s\nstderr:\n%s"
                 % (branch, out.stdout, out.stderr))
        return col

    def delta(self, path, branch, argv0):
        """How much the PROC column moves when a process naming `argv0` runs.

        A DELTA, not an absolute: the count is measured against the same
        machine, so a process that happens to be running is in both legs.
        """
        before = self.proc_for(path, branch)
        p = self.spawn(argv0)
        time.sleep(0.3)
        after = self.proc_for(path, branch)
        self._reap(p)
        return after - before, before, after

    # -- the rows ---------------------------------------------------------

    def test_the_newline_path_counts_the_process_that_names_it_and_not_one_that_names_only_its_tail(self):
        """THE REGRESSION (#10385): the pattern built from the path was split at
        the path's NEWLINE, so the path's TAIL became an independent
        alternative and the column counted a process that names only the tail.

        The acceptance is that the column counts ONLY the processes that name
        the worktree, so this asserts BOTH directions: the process that names
        the whole path IS counted, and the one that names only the tail is NOT.
        """
        whole, before, after = self.delta(
            self.nl_wt, "nlbranch", "clang++ -c %s/x.cpp" % self.nl_wt)
        self.assertEqual(
            whole, 1,
            "the process whose command line names the newline-carrying "
            "worktree must be counted (PROC %d -> %d)" % (before, after))

        tail, before, after = self.delta(
            self.nl_wt, "nlbranch", "clang++ -c %s/x.cpp" % self.tail_wt)
        self.assertEqual(
            tail, 0,
            "a process that names only the path's TAIL (%r) must not be "
            "counted against the lane (PROC %d -> %d)" % (NL_TAIL, before, after))

        # control: the ORDINARY path, unchanged -- its own process is counted
        # and an unrelated one is not.
        own, _, _ = self.delta(
            self.plain_wt, "plainbranch", "clang++ -c %s/x.cpp" % self.plain_wt)
        self.assertEqual(own, 1, "control: the ordinary path counts its own process")
        other, _, _ = self.delta(
            self.plain_wt, "plainbranch", "clang++ -c %s/x.cpp" % self.unrelated_wt)
        self.assertEqual(other, 0, "control: the ordinary path ignores an unrelated process")

    def test_a_newline_path_whose_tail_carries_an_ere_metacharacter_does_not_read_empty(self):
        """THE OTHER DIRECTION (#10385): when the path's tail carries an ERE
        metacharacter, the split pattern's second branch is an INVALID ERE, so
        `grep` fails, its count comes back as the EMPTY string and the column
        reads ZERO -- for a lane that is busy.  That is the shape in which the
        column reads empty, and it also fires the `<-- STALL?` marker.

        The column must count the process that names the worktree, and the tool
        must not let a path-derived pattern fail in grep.
        """
        whole, before, after = self.delta(
            self.meta_wt, "metabranch", "clang++ -c %s/x.cpp" % self.meta_wt)
        self.assertEqual(
            whole, 1,
            "a newline-carrying path whose tail carries an ERE metacharacter "
            "must still count the process that names it (PROC %d -> %d)"
            % (before, after))

        out = subprocess.run([str(SCRIPTS / "lane_status.sh"), str(self.meta_wt)],
                             cwd=str(self.tmp), env=self.env,
                             capture_output=True, text=True)
        self.assertNotIn(
            "grep:", out.stderr,
            "lane_status.sh must not hand a path-derived pattern to grep "
            "(stderr: %r)" % out.stderr)

        # control: the same shape with a metacharacter-free tail.
        clean, _, _ = self.delta(
            self.nl_wt, "nlbranch", "clang++ -c %s/x.cpp" % self.nl_wt)
        self.assertEqual(clean, 1,
                         "control: the newline path without a metacharacter "
                         "counts its own process")

    def test_a_process_naming_the_newline_path_truncated_prefix_is_not_counted(self):
        """THE DISCRIMINATING ROW (#10392).

        The two rows above are RED on the base, but they do not tell the
        SHIPPED fix apart from two plausible WRONG fixes, both of which leave
        them GREEN:

        * STRIPPING the newline from the path before the match -- the producer's
          own brief forbade it ("do NOT 'fix' it by stripping the newline from
          the path: that would make the column report a process that is not the
          one being asked about"); and
        * matching with `grep -F` -- the commit body argues against it, and the
          review measured why: `-F` drops the `blink` prong and splits at a
          newline too.

        Under EITHER of them the effective needle is the path's FIRST LINE, so
        a process whose command line names a SIBLING path that merely SHARES
        that first line is counted against the lane -- the very over-count the
        fix exists to stop, one step further out.

        So this row pins the needle's SCOPE: the column counts a process that
        names the whole path, and does NOT count one that names a path which
        only shares the path's truncated prefix.
        """
        # the fixture must be what the row claims, or the row is vacuous:
        # the sibling SHARES the newline path's truncated prefix, and is NOT
        # the path itself.
        prefix = str(self.nl_wt).split("\n")[0]
        self.assertTrue(
            str(self.sibling_wt).startswith(prefix),
            "the sibling path must share the newline path's truncated prefix "
            "(%r vs %r)" % (prefix, str(self.sibling_wt)))
        self.assertNotIn(
            str(self.nl_wt), str(self.sibling_wt),
            "the sibling path must not contain the newline path itself")

        # control: the process whose command line names the WHOLE path IS
        # counted.  This half is GREEN on the base and on the tip, so it shows
        # the measurement below is not vacuous -- the tool sees the process.
        whole, before, after = self.delta(
            self.nl_wt, "nlbranch", "clang++ -c %s/x.cpp" % self.nl_wt)
        self.assertEqual(
            whole, 1,
            "control: the process whose command line names the whole "
            "newline-carrying path must be counted (PROC %d -> %d)"
            % (before, after))

        sib, before, after = self.delta(
            self.nl_wt, "nlbranch", "clang++ -c %s/x.cpp" % self.sibling_wt)
        self.assertEqual(
            sib, 0,
            "a process naming only a SIBLING path that shares the newline "
            "path's truncated prefix (%r) must not be counted against the lane "
            "(PROC %d -> %d)" % (SIBLING_DIR, before, after))


if __name__ == "__main__":
    unittest.main()
