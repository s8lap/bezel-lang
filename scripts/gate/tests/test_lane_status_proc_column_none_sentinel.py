"""#10393: `scripts/lane_status.sh`'s PROC column must not count a process
because its command line happens to carry the `__none__` sentinel.

`proc_hits()` built its cmdline-matching pattern as

    grep -cE -- "$wt|${blink:-__none__}"

The `${blink:-__none__}` was a "match nothing" placeholder: a worktree with NO
separate (out-of-tree) build dir has no second alternative to offer, and an
EMPTY alternative would be an invalid ERE.  But `__none__` is a LITERAL STRING,
and a pattern is a pattern: ANY process whose command line CONTAINS that
string matched the second alternative and was counted against the lane -- an
OVER-count that makes an idle box look busy and inflates
`scripts/run_status.sh`'s "lane build proc(s) live" figure.

The placeholder is DROPPED, and the second alternative is made CONDITIONAL
rather than EMPTY: in an ERE `a|` matches EVERY line, so `grep -cE -- "$wt|"`
would count the WHOLE pgrep output -- the false positive would become a
UNIVERSAL over-count.  `${blink:+|$blink}` adds the second alternative only
when there IS a build dir to name.

The CONDITION matters and is pinned here: the sentinel is in the pattern ONLY
when the worktree has no separate build dir, so a lane WITH one was never
affected by the false positive.  `rev-n113` measured that narrowing; this file
pins it as the control half of the first row.

Every row is a DISCRIMINATING PAIR: the process that names the worktree must be
counted, the process that names only the sentinel must not be, and the
ORDINARY path is asserted as the CONTROL half of the same row -- the repo's
own style, see `test_reapers.py`'s "control:" assertions -- so there is no row
here that is green on the base.

The counts are DELTAS, not absolutes: the column is measured against the same
machine, so whatever else is running is in both legs.  (An absolute would not
be safe here: any live process on the box carrying `__none__` -- including the
session that quotes this file's own subject -- is in the column's background.)
"""
import pathlib
import subprocess
import tempfile
import time
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env

# The two shapes of build dir, which decide whether the `blink` alternative
# exists at all:
#   * a REAL build dir INSIDE the worktree -> `readlink -f` resolves it to
#     <wt>/build, which is folded into the worktree path and EMPTIED, so the
#     base's pattern is "<wt>|__none__"  -> the sentinel IS in the pattern;
#   * a build dir OUTSIDE the worktree (a symlink) -> `blink` is set, so the
#     pattern is "<wt>|<blink>" and carries NO sentinel.
IN_DIR = "inbuild"
OUT_DIR = "outbuild"

# The literal that the base's placeholder was: a process whose command line
# carries it matched the sentinel alternative on EVERY lane.
SENTINEL = "__none__"


def proc_column(out, branch):
    """The PROC column of the table row whose BRANCH column is `branch`."""
    for line in out.splitlines():
        f = line.split()
        if len(f) >= 6 and f[1] == branch:
            return int(f[5])
    return None


class LaneStatusProcColumnNoneSentinelTest(unittest.TestCase):
    """One repo, two worktrees: one with a build dir inside the tree (the
    sentinel's shape) and one with a build dir outside it (the shape the
    sentinel never touched)."""

    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="proc-col-none-")
        cls.tmp = pathlib.Path(cls._tmp.name).resolve()
        cls.env = git_env(cls.tmp.name)
        cls.repo = Repo(str(cls.tmp / "repo"), cls.env)
        cls.repo.git("update-ref", "refs/remotes/origin/main", "HEAD")
        for br in ("nb_in", "nb_out"):
            cls.repo.git("branch", br, "main")
        cls.in_wt = cls.tmp / "wt" / IN_DIR
        cls.out_wt = cls.tmp / "wt" / OUT_DIR
        cls.repo.git("worktree", "add", "-q", str(cls.in_wt), "nb_in")
        cls.repo.git("worktree", "add", "-q", str(cls.out_wt), "nb_out")
        # The build dir INSIDE the tree: `blink` is folded into the worktree
        # path and emptied, so the sentinel is in the pattern.
        (cls.in_wt / "build").mkdir()
        # The build dir OUTSIDE the tree: `blink` is set, so the pattern has a
        # SECOND, REAL alternative and the sentinel is not in it.
        cls.out_blink = cls.tmp / "blink" / OUT_DIR
        cls.out_blink.mkdir(parents=True, exist_ok=True)
        (cls.out_wt / "build").symlink_to(cls.out_blink)
        # A path that belongs to no lane: a process naming it must be counted
        # against nobody.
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

    def test_a_process_naming_the_none_sentinel_is_not_counted_against_a_lane_without_a_separate_build_dir(self):
        """THE REGRESSION (#10393): the base's pattern carried the LITERAL
        `__none__` as its "match nothing" placeholder, so a process whose
        command line contained that string was counted against the lane.

        The acceptance is that the column counts the processes that NAME the
        worktree, so this asserts that a process naming only the sentinel is
        NOT counted.
        """
        sentinel, before, after = self.delta(
            self.in_wt, "nb_in", "make %s decoy" % SENTINEL)
        self.assertEqual(
            sentinel, 0,
            "a process whose command line carries only the %r sentinel must "
            "not be counted against the lane (PROC %d -> %d)"
            % (SENTINEL, before, after))

        # control: the ORDINARY path's own process IS counted.
        own, _, _ = self.delta(
            self.in_wt, "nb_in", "clang++ -c %s/x.cpp" % self.in_wt)
        self.assertEqual(own, 1, "control: the ordinary path counts its own process")

        # control: an UNRELATED process is not counted -- the column counts
        # the processes that name the lane and nothing else.
        other, _, _ = self.delta(
            self.in_wt, "nb_in", "clang++ -c %s/x.cpp" % self.unrelated_wt)
        self.assertEqual(other, 0, "control: the ordinary path ignores an unrelated process")

        # control: THE CONDITION.  A worktree WITH a separate build dir never
        # carried the sentinel -- its pattern is "<wt>|<blink>" -- so the same
        # process was never counted against it.  This is the narrowing
        # `rev-n113` measured, pinned so a future change cannot widen the
        # sentinel's blast radius without turning this row red.
        narrow, _, _ = self.delta(
            self.out_wt, "nb_out", "make %s decoy" % SENTINEL)
        self.assertEqual(
            narrow, 0,
            "control: a worktree with a separate build dir never carried the "
            "sentinel, so the same process must not be counted against it "
            "either")

        # The tool must not let a path-derived pattern fail in grep at all.
        _, out = self.proc_for(self.in_wt, "nb_in")
        self.assertNotIn(
            "grep:", out.stderr,
            "lane_status.sh must not hand a path-derived pattern to grep "
            "(stderr: %r)" % out.stderr)

    def test_a_lane_with_a_separate_build_dir_still_counts_the_process_that_names_its_build_dir(self):
        """THE `blink` PRONG.  The fix drops the sentinel by making the
        second alternative CONDITIONAL, so the alternative must still be
        there -- and counted -- when there IS a build dir to name.

        This is the measurement that rules out the `-F` "fix", which collapses
        the path and the build dir into ONE literal string and silently drops
        the build-dir prong.

        The first half repeats the sentinel assertion, and it is repeated on
        purpose: it is the only behaviour in this file that is RED on the
        base, so it is what makes this row red on the base too.  The other
        halves are what discriminate against the `-F` fix.
        """
        sentinel, before, after = self.delta(
            self.in_wt, "nb_in", "make %s decoy" % SENTINEL)
        self.assertEqual(
            sentinel, 0,
            "a process whose command line carries only the %r sentinel must "
            "not be counted against the lane (PROC %d -> %d)"
            % (SENTINEL, before, after))

        blink, before, after = self.delta(
            self.out_wt, "nb_out", "ninja -C %s build" % self.out_blink)
        self.assertEqual(
            blink, 1,
            "a process naming the worktree's separate build dir must still be "
            "counted (PROC %d -> %d)" % (before, after))

        whole, before, after = self.delta(
            self.out_wt, "nb_out", "clang++ -c %s/x.cpp" % self.out_wt)
        self.assertEqual(
            whole, 1,
            "a process naming the worktree must still be counted (PROC %d -> %d)"
            % (before, after))

        # control: an unrelated process is not counted against that lane.
        other, _, _ = self.delta(
            self.out_wt, "nb_out", "clang++ -c %s/x.cpp" % self.unrelated_wt)
        self.assertEqual(other, 0, "control: the lane ignores an unrelated process")


if __name__ == "__main__":
    unittest.main()
