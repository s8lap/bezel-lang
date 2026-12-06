"""#10388: `scripts/lane_status.sh`'s PROC column must count the processes that
name a worktree whose path carries an ERE METACHARACTER.

`proc_hits()` built its cmdline-matching pattern OUT OF the worktree path
(`"$wt|${blink:-__none__}"`) and handed it to `grep -cE`.  A path carrying an
ERE metacharacter can make that pattern INVALID: `grep` then prints NOTHING
on stdout, the count comes back the EMPTY string, and the column reads ZERO
for a lane that is busy -- which also fires the `<-- STALL?` marker and feeds
`scripts/run_status.sh`'s "lane build proc(s) live" figure.  A metacharacter
can also make the pattern VALID AND WRONG, so the column over-counts or
under-counts with NO error at all.

A fixed-string match (`grep -F`) is not the fix: with the path and the
`blink` alternative collapsed into ONE literal string, `-F` silently DROPS the
NVMe build-dir prong.

The fix routes a path that carries a NEWLINE or an ERE metacharacter to the
LITERAL matcher (#10385's), and leaves a path with NEITHER on the historical
grep, byte for byte.

Every row is a DISCRIMINATING PAIR: the process that names the worktree must
be counted (and the one that names only the path's PREFIX must not), and the
ORDINARY (metacharacter-free) path is asserted as the CONTROL half of the
same row -- the repo's own style, see `test_reapers.py`'s "control:"
assertions -- so there is no row here that is green on the base.

The counts are DELTAS, not absolutes: the column is measured against the same
machine, so whatever else is running is in both legs.
"""
import pathlib
import subprocess
import tempfile
import time
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env

# Directory names carrying an ERE METACHARACTER, as Python literals.  The
# metacharacter is INSIDE the last component, and the name carries NO newline:
# a newline is #10385's shape, and this file must not depend on it.
META_DIR = "dir[here"      # an unbalanced '[' makes the ERE INVALID
ALT_DIR = "dir|here"       # a '|' makes the path's PREFIX an independent
                           # alternative, so unrelated processes are counted
PLAIN_DIR = "plain"        # the control: no metacharacter at all


def proc_column(out, branch):
    """The PROC column of the table row whose BRANCH column is `branch`.

    The row of a path carrying control bytes is printed across two physical
    lines, so the row is found by its BRANCH column rather than by position.
    """
    for line in out.splitlines():
        f = line.split()
        if len(f) >= 6 and f[1] == branch:
            return int(f[5])
    return None


class LaneStatusProcColumnMetacharTest(unittest.TestCase):
    """One repo, three worktrees: two whose paths carry an ERE metacharacter
    and one plain control."""

    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="proc-col-meta-")
        cls.tmp = pathlib.Path(cls._tmp.name).resolve()
        cls.env = git_env(cls.tmp.name)
        cls.repo = Repo(str(cls.tmp / "repo"), cls.env)
        cls.repo.git("update-ref", "refs/remotes/origin/main", "HEAD")
        for br in ("metabranch", "altbranch", "plainbranch"):
            cls.repo.git("branch", br, "main")
        # `git worktree add` stores the path VERBATIM, metacharacter and all.
        cls.meta_wt = cls.tmp / "wt" / META_DIR
        cls.alt_wt = cls.tmp / "wt" / ALT_DIR
        cls.plain_wt = cls.tmp / "wt" / PLAIN_DIR
        cls.repo.git("worktree", "add", "-q", str(cls.meta_wt), "metabranch")
        cls.repo.git("worktree", "add", "-q", str(cls.alt_wt), "altbranch")
        cls.repo.git("worktree", "add", "-q", str(cls.plain_wt), "plainbranch")
        # The build dir of the metacharacter worktree is a SYMLINK OUT of the
        # tree, so lane_status.sh's `blink` prong is live: a build dir INSIDE
        # the tree is folded into the worktree path and the prong is empty.
        cls.meta_blink = cls.tmp / "blink" / "metabranch"
        cls.meta_blink.mkdir(parents=True, exist_ok=True)
        (cls.meta_wt / "build").symlink_to(cls.meta_blink)
        # A process that names ONLY the '|' path's PREFIX -- the base's
        # alternation counted it against the lane.
        cls.prefix_wt = cls.tmp / "wt" / "dir-other"
        cls.unrelated_wt = cls.tmp / "other" / "unrelated"

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    # -- helpers ----------------------------------------------------------

    def spawn(self, argv0):
        """A live process whose command line is exactly `argv0`.

        `executable=` keeps the real program (/bin/sleep, so it lives) while
        argv[0] is the text we want, so /proc/<pid>/cmdline carries it
        verbatim.  The cwd is the temp root, never inside a worktree, so the
        tool's cwd-based count cannot see it either.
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
        return col, out

    def delta(self, path, branch, argv0):
        """How much the PROC column moves when a process naming `argv0` runs.

        A DELTA, not an absolute: the count is measured against the same
        machine, so a process that happens to be running is in both legs.
        """
        before, _ = self.proc_for(path, branch)
        p = self.spawn(argv0)
        time.sleep(0.3)
        after, _ = self.proc_for(path, branch)
        self._reap(p)
        return after - before, before, after

    # -- the rows ---------------------------------------------------------

    def test_a_metacharacter_path_counts_the_process_that_names_it(self):
        """THE REGRESSION (#10388): the pattern built from the path was an
        INVALID ERE, so `grep` printed nothing on stdout, the count came back
        the EMPTY string and the column read ZERO for a lane that was busy --
        which also fires the `<-- STALL?` marker.

        The acceptance is that the column counts the processes that name the
        worktree, so this asserts that the process naming the metacharacter
        path IS counted.
        """
        whole, before, after = self.delta(
            self.meta_wt, "metabranch", "clang++ -c %s/x.cpp" % self.meta_wt)
        self.assertEqual(
            whole, 1,
            "the process whose command line names the metacharacter-carrying "
            "worktree must be counted (PROC %d -> %d)" % (before, after))

        # The tool must not let a path-derived pattern fail in grep at all.
        _, out = self.proc_for(self.meta_wt, "metabranch")
        self.assertNotIn(
            "grep:", out.stderr,
            "lane_status.sh must not hand a path-derived pattern to grep "
            "(stderr: %r)" % out.stderr)

        # control: the ORDINARY path, unchanged -- its own process is counted
        # and an unrelated one is not.
        own, _, _ = self.delta(
            self.plain_wt, "plainbranch", "clang++ -c %s/x.cpp" % self.plain_wt)
        self.assertEqual(own, 1, "control: the ordinary path counts its own process")
        other, _, _ = self.delta(
            self.plain_wt, "plainbranch", "clang++ -c %s/x.cpp" % self.unrelated_wt)
        self.assertEqual(other, 0, "control: the ordinary path ignores an unrelated process")

    def test_a_metacharacter_path_still_counts_the_process_that_names_its_build_dir(self):
        """THE `blink` PRONG: the worktree's build dir is a SEPARATE match, so
        a process naming it is still counted.  On the base the whole pattern
        was invalid, so this prong died with it.

        This is the measurement that rules out the `-F` "fix", which collapses
        the path and the build dir into ONE literal string and silently drops
        the build-dir prong.
        """
        blink, before, after = self.delta(
            self.meta_wt, "metabranch", "ninja -C %s build" % self.meta_blink)
        self.assertEqual(
            blink, 1,
            "a process naming the metacharacter-carrying worktree's build dir "
            "must still be counted (PROC %d -> %d)" % (before, after))

        # control: the ORDINARY path's own process is counted too.
        whole, _, _ = self.delta(
            self.plain_wt, "plainbranch", "clang++ -c %s/x.cpp" % self.plain_wt)
        self.assertEqual(whole, 1, "control: the ordinary path counts its own process")

    def test_a_metacharacter_path_does_not_count_a_process_that_names_only_its_prefix(self):
        """THE OTHER DIRECTION (#10388): a '|' in the path made the path's
        PREFIX an independent alternative, so the column counted processes
        that name only the prefix -- an OVER-count, with NO error at all.

        The acceptance is that the column counts only the processes that name
        the worktree, so this asserts that a process naming only the prefix
        is NOT counted.
        """
        prefix, before, after = self.delta(
            self.alt_wt, "altbranch", "clang++ -c %s/x.cpp" % self.prefix_wt)
        self.assertEqual(
            prefix, 0,
            "a process that names only the path's PREFIX (%r) must not be "
            "counted against the lane (PROC %d -> %d)"
            % (self.prefix_wt.name, before, after))

        # control: the ORDINARY path counts its own process, unchanged.
        own, _, _ = self.delta(
            self.plain_wt, "plainbranch", "clang++ -c %s/x.cpp" % self.plain_wt)
        self.assertEqual(own, 1, "control: the ordinary path counts its own process")


if __name__ == "__main__":
    unittest.main()
