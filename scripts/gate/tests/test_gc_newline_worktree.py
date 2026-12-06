"""#10380: scripts/gc_scratch.sh's worktree reads defeat a NEWLINE-carrying path.

`git worktree list --porcelain` prints a worktree path RAW -- it does not
C-quote it -- so a path carrying a NEWLINE spans TWO LINES and a line-oriented
read keeps only the FIRST, a PREFIX of the real path.

In `scripts/gc_scratch.sh` that prefix was a directory that does not exist, so
the worktree scope reported the tree PRUNABLE ("directory gone") when its
directory was PRESENT, and named a path that does not exist.

The reads are now RECORD-ORIENTED (`git worktree list --porcelain -z`, whose
fields are NUL-terminated), and -- the part that matters most -- the PROTECTED
set and the worktree loop are fed by the SAME parser, so they spell a path the
SAME way.  They are compared for EQUALITY, so a disagreement would DROP a lock
on a newline-carrying worktree: a fail-OPEN on a guard, a worse defect than
the false report it replaced.

Every row here is RED on the base:

* the unlocked newline worktree's verdict was PRUNABLE while its plain twin's
  was KEEP -- the discriminating pair;
* the LOCKED newline worktree's protection LEAKED: on the base the unlocked
  worktree whose truncated name COLLIDES with the locked one's was protected
  by that collision, so `protected` counted a tree nobody locked;
* a FINISHED newline worktree was skipped for ever (PRUNABLE), and once the
  spelling is right the reaper REACHES it -- at which point `du -sk` prints
  the size AND the path, so its output is two lines, the size accounting read
  the second line as a VARIABLE NAME, and the reaper DIED.

The FOURTH row (#10394) is the DISCRIMINATING row against the byte-exact
IN-USE needle -- the intuitive wrong reading of "match the path exactly".  The
shipped fix compares both IN-USE needles BY THEIR FIRST LINE, because the
live-cwd list is line-oriented; the byte-exact alternative MISSES a live
process sitting in a newline worktree, and the reaper then reaps a tree a
running process is in, with the column reporting `in-use=0`.

The paths here are Python literals -- never built with a command substitution:
command substitution strips trailing newlines, so a path built that way
silently loses its byte.
"""
import os
import pathlib
import re
import subprocess
import tempfile
import time
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env

GC = SCRIPTS / "gc_scratch.sh"

# Worktree DIRECTORY NAMES carrying a newline, as Python literals.  The
# SECOND component names the tree, because a row that names a newline path
# spans two physical lines: the path's first line is on the row's first line
# and its second component is a line of its own.
NL_LOCKED = "nlA\nLOCKED"    # LOCKED
NL_COLLIDE = "nlA\nCOLLIDE"  # unlocked; its FIRST LINE collides with NL_LOCKED's
NL_FREE = "nlB\nFREE"        # unlocked; its first line collides with nothing
PLAIN = "plain"              # the plain twin of NL_FREE
# #10394: two more unlocked newline worktrees.  NL_BUSY holds a LIVE PROCESS
# (cwd'd inside it); NL_IDLE is its CONTROL -- the same shape, the same idle
# index, but nothing of anyone's in it.
NL_BUSY = "nlC\nBUSY"
NL_IDLE = "nlD\nIDLE"


class _Base(unittest.TestCase):
    """One throwaway repo, one reaper run, and the tools to read both."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="gc-nlwt-")
        self.tmp = pathlib.Path(self._tmp.name).resolve()
        self.env = git_env(self.tmp)
        self.repo = Repo(self.tmp / "repo", self.env)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")

    def tearDown(self):
        self._tmp.cleanup()

    def add_wt(self, name, ref="main"):
        path = self.tmp / "wt" / name
        # a branch of its own: `git worktree add` refuses a branch that is
        # already checked out (the main worktree holds `main`)
        br = "wt-" + re.sub(r"\W", "_", name)
        self.repo.git("branch", "-f", br, "main")
        self.repo.git("worktree", "add", "-q", str(path), br)
        return path

    def backdate_index(self, wt, hours=5):
        """Make the worktree look IDLE: its INDEX is what the activity probe
        reads."""
        gd = subprocess.run(["git", "-C", str(wt), "rev-parse", "--git-dir"],
                            env=self.env, capture_output=True, text=True).stdout.strip()
        idx = pathlib.Path(gd) / "index"
        self.assertTrue(idx.exists(), str(idx))
        t = time.time() - hours * 3600
        os.utime(idx, (t, t))

    def gc(self, *args, idle_min="120"):
        env = dict(self.env, BEZEL_GC_WT_IDLE_MIN=idle_min)
        env.pop("BEZEL_STAGING_REF", None)
        # HERMETIC: the claims ledger points inside this test's own temp dir,
        # so the reaper can never read the operator's real ledger.
        env["BEZEL_STATUS_CLAIMS"] = str(self.tmp / "no-claims.tsv")
        return subprocess.run(["bash", str(GC)] + list(args), cwd=str(self.repo.root),
                              env=env, capture_output=True, text=True)

    @staticmethod
    def counts(out):
        m = re.search(r"worktrees seen=(\d+) reaped=(\d+).*protected=(\d+) "
                      r"claimed=(\d+) in-use=(\d+) active=(\d+) wip=(\d+) "
                      r"untracked=(\d+) unmerged=(\d+) prunable=(\d+)", out)
        assert m is not None, out
        keys = ("seen", "reaped", "protected", "claimed", "in_use", "active",
                "wip", "untracked", "unmerged", "prunable")
        return dict(zip(keys, (int(g) for g in m.groups())))

    @staticmethod
    def row_for(out, path):
        """The verdict row naming `path`, matched on its FIRST LINE: a path
        carrying a newline is printed across two lines.  None when the tree
        printed no row at all -- a PROTECTED tree prints none."""
        head = path.split("\n")[0]
        for line in out.splitlines():
            if line.startswith("[gc]") and head in line:
                return line
        return None

    @staticmethod
    def verdict(line):
        """The verdict KEYWORD of a row: PRUNABLE, KEEP, ..."""
        m = re.match(r"\[gc(?: dry-run)?\] (\w+)", line)
        return m.group(1) if m else None

    @staticmethod
    def standalone(out, text):
        """True when `text` is a line of its own -- the CONTINUATION of a row
        whose path carries a newline."""
        return text in out.splitlines()


class NewlineWorktreeVerdictTest(_Base):
    """Two unlocked newline worktrees and two plain ones, all fresh."""

    def setUp(self):
        super().setUp()
        self.locked = self.add_wt(NL_LOCKED)
        self.collide = self.add_wt(NL_COLLIDE)
        self.free = self.add_wt(NL_FREE)
        self.plain = self.add_wt(PLAIN)
        self.repo.git("worktree", "lock", str(self.locked))

    def test_the_newline_worktree_gets_the_verdict_of_its_plain_twin(self):
        """THE REGRESSION (#10380): the loop read the porcelain output
        LINE-ORIENTED, so a path carrying a NEWLINE was truncated to a prefix
        that does not exist on disk, and the tree was reported PRUNABLE
        ("directory gone") while its plain twin was KEEP.

        The CONTROL is in this row: the plain twin's verdict is asserted in the
        SAME row, so a fix that only ever changed the newline case -- or one
        that changed the ordinary case -- cannot satisfy it.
        """
        r = self.gc("--worktrees")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        nl = self.row_for(r.stdout, str(self.free))
        plain = self.row_for(r.stdout, str(self.plain))
        self.assertIsNotNone(nl, r.stdout)
        self.assertIsNotNone(plain, r.stdout)
        self.assertEqual(self.verdict(nl), self.verdict(plain), nl + " || " + plain)
        self.assertNotIn("PRUNABLE", r.stdout)

    def test_the_lock_protects_the_locked_worktree_and_only_it(self):
        """THE LOCK (#10380): the PROTECTED set and the worktree loop are
        compared for EQUALITY, so they must spell a path the SAME way.  On the
        base they both truncated to the first line, so an UNLOCKED worktree
        whose first line COLLIDES with the LOCKED one's was protected by that
        collision -- `protected` counted a tree nobody locked -- and the count
        was the only evidence.

        The assertion is the COUNT, because a PROTECTED tree prints no row at
        all: the main checkout and the LOCKED newline worktree are protected,
        and nothing else is.
        """
        r = self.gc("--worktrees")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        c = self.counts(r.stdout)
        self.assertEqual(c["protected"], 2, r.stdout)
        self.assertEqual(c["prunable"], 0, r.stdout)
        self.assertEqual(c["reaped"], 0, r.stdout)
        # the LOCKED tree printed no row at all: it is PROTECTED
        self.assertFalse(self.standalone(r.stdout, "LOCKED"), r.stdout)
        # the colliding UNLOCKED tree is not protected: it has a verdict
        self.assertIsNotNone(self.row_for(r.stdout, str(self.collide)), r.stdout)
        self.assertTrue(self.standalone(r.stdout, "COLLIDE"), r.stdout)


class FinishedNewlineWorktreeTest(_Base):
    """An unlocked newline worktree that is IDLE, clean and LANDED -- the
    reaper's own definition of a finished worktree -- and its plain twin."""

    def setUp(self):
        super().setUp()
        self.wt = self.add_wt(NL_FREE)
        self.plain = self.add_wt(PLAIN)
        for w in (self.wt, self.plain):
            self.backdate_index(w)

    def test_a_finished_newline_worktree_is_reaped_and_the_reaper_survives(self):
        """THE REST OF THE STORY (#10380): with the spelling right, the reaper
        REACHES a finished newline worktree -- which the base skipped for
        ever, by reporting it PRUNABLE.  Two things are pinned:

        * the tree is reaped, exactly as its plain twin is (both are idle,
          clean and landed);
        * the reaper SURVIVES it.  `du -sk` prints the SIZE and the PATH, so
          a path carrying a newline makes that output two lines, and the size
          accounting then read the second line as a VARIABLE NAME: the reaper
          died with "here: unbound variable" and rc 1.  The base never reached
          that code (it skipped the tree), so the death was latent.
        """
        r = self.gc("--worktrees")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stderr, "", r.stdout)
        self.assertNotIn("unbound variable", r.stderr)
        c = self.counts(r.stdout)
        self.assertEqual(c["reaped"], 2, r.stdout)   # the newline one AND its twin
        self.assertEqual(c["prunable"], 0, r.stdout)


class LiveProcessInNewlineWorktreeTest(_Base):
    """Two IDLE, clean, landed newline worktrees: one with a LIVE PROCESS
    cwd'd inside it, one without."""

    def setUp(self):
        super().setUp()
        self.busy = self.add_wt(NL_BUSY)
        self.idle = self.add_wt(NL_IDLE)
        for w in (self.busy, self.idle):
            self.backdate_index(w)
        # A LIVE PROCESS sitting INSIDE the newline worktree.  Its cwd IS the
        # worktree path, so `readlink /proc/<pid>/cwd` carries the newline --
        # and the live-cwd list is LINE-ORIENTED, so the path appears there as
        # its FIRST line only.  The cwd is the temp root's sibling, never a
        # registered worktree, so nothing else in the box can account for it.
        self.proc = subprocess.Popen(["/bin/sleep", "900"], cwd=str(self.busy))
        self.addCleanup(self._reap, self.proc)
        time.sleep(0.5)   # let the process settle into the tree

    @staticmethod
    def _reap(p):
        try:
            p.kill()
            p.wait(timeout=10)
        except Exception:
            pass

    def test_a_newline_worktree_with_a_live_process_in_it_is_not_reaped(self):
        """THE DISCRIMINATING ROW (#10394).

        The three rows above are red on the base and green with the shipped
        fix, and they DO discriminate against the trap (the PROTECTED set and
        the worktree loop disagreeing).  But the byte-exact IN-USE needle --
        the intuitive wrong reading of "match the path exactly" -- leaves all
        three GREEN, and that wrong fix is a FAIL-OPEN on the guard that
        protects a tree a live process sits in.

        The mechanism: the live-cwd list is LINE-ORIENTED, so a cwd carrying
        a NEWLINE is SPLIT across two lines there.  The shipped fix compares
        the needle BY ITS FIRST LINE, which is what the BASE compared.  A
        byte-exact needle carries the newline, can then never equal a line,
        the guard MISSES the live process -- and the reaper reaps a tree a
        running process is sitting in, silently, with `in-use=0`.

        So this row pins the guard's SCOPE: the newline worktree a live
        process is cwd'd inside is IN USE and is NOT reaped, while its
        otherwise-identical CONTROL -- idle, clean, landed, and with nobody
        in it -- IS reaped.
        """
        r = self.gc("--worktrees")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stderr, "", r.stdout)
        c = self.counts(r.stdout)
        # the tree a live process sits in is IN USE
        self.assertEqual(c["in_use"], 1, r.stdout)
        # ... and it is NOT reaped: the CONTROL -- the same shape with nobody
        # in it -- is.
        self.assertEqual(c["reaped"], 1, r.stdout)
        self.assertEqual(c["prunable"], 0, r.stdout)
        # the tree's own row says so
        row = self.row_for(r.stdout, str(self.busy))
        self.assertIsNotNone(row, r.stdout)
        self.assertIn(
            "IN USE", row,
            "the newline worktree a live process is cwd'd inside must be "
            "KEPT as IN USE (row: %r)" % row)
        # and the ONE tree that would be reaped is the control, not this one
        reap_rows = [l for l in r.stdout.splitlines()
                     if l.startswith("[gc dry-run] would reap")]
        self.assertEqual(len(reap_rows), 1, r.stdout)
        self.assertIn(str(self.idle).split("\n")[0], reap_rows[0])
        self.assertNotIn(str(self.busy).split("\n")[0], reap_rows[0])


if __name__ == "__main__":
    unittest.main()
