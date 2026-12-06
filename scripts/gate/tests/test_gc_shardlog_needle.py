"""#10399: the SHARD-LOG scope's live-process guard compares its needle by its
FIRST LINE, like the other two in-use guards.

`scripts/gc_scratch.sh` reads the live list LINE-ORIENTED
(`readlink /proc/[0-9]*/cwd | sort -u`), so a cwd carrying a NEWLINE is split
across two lines there.  The worktree scope's IN-USE guard and the build
scope's IN-USE guard both compare their needle BY ITS FIRST LINE (fix
#10380), which is the only spelling that can match a line at all.  The
SHARD-LOG scope's guard (3) compared its needle WHOLE: a needle that carries
a newline can never equal a line, and `index($0, w"/")` cannot match either,
so the guard MISSED a live process and the reaper DELETED the directory it was
using -- a fail-OPEN, with an empty stderr and exit status 0.

MEASURED (throwaway dirs, DRY RUN -- `--apply` is NEVER given here): a
shard-log ROOT ending in a NEWLINE, holding a shard-log dir named
`20260101-000000-rc0` (the shape `run_parallel` writes) written 30 days ago
(outside the 14-day retention window, so ONLY guard (3) can keep it), with a
live `sleep` whose cwd is that dir:

    base :  shard-logs reaped=1 kept=0     <- the dir a live process is in
    fix  :  shard-logs reaped=0 kept=1

THE THREE ROWS ARE A DISCRIMINATING BUNDLE.  No wrong fix can satisfy all of
them:

* `live`    -- the shard-log dir a live process is IN is KEPT.  RED on the
  base (the base reaps it).  RED under the byte-exact needle (`rev-n111`
  MEASURED that spelling reaps a tree a live process is sitting in).
  It carries the PLAIN-root twin as its positive control, in the same row:
  the ordinary path must still be KEPT, so the row cannot be satisfied by a
  reaper that keeps nothing (or everything).
* `below`   -- the same, with the live process in a SUBDIRECTORY of the
  shard-log dir.  RED on the base, RED under the byte-exact needle.
* `unrelated` -- a live process in an UNRELATED directory must NOT keep our
  shard-log dir.  The unrelated directory is spelled the SAME as ours (same
  shard-log name) but sits in a DIFFERENT newline-carrying root, so a needle
  compared by its LAST line would match it -- this row is RED under that
  mutation.  It carries the `live` half in the same row, so the row is RED
  on the base as well.

THE PATHS ARE PYTHON LITERALS -- never built with a command substitution:
command substitution strips trailing newlines, so a path built that way
silently loses the byte.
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

# The shard-log name `run_parallel` writes: `YYYYmmdd-HHMMSS-rc<N>`.  The
# reaper's shape check accepts it, so a dir with this name is a CANDIDATE.
SHARD_A = "20260101-000000-rc0"
SHARD_B = "20260101-000001-rc0"

# The retention window is 14 days by default, so a shard-log dir has to be
# 30 days old for guard (2) ("written within Nd") to let it through and for
# guard (3) to be the ONLY thing that can keep it.
AGE_DAYS = 30


class ShardLogNeedleTest(unittest.TestCase):
    """The SHARD-LOG scope's live-process guard, against newline roots."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="gc-shardneedle-")
        self.tmp = pathlib.Path(self._tmp.name).resolve()
        self.env = git_env(self.tmp)
        self.repo = Repo(self.tmp / "repo", self.env)
        self.procs = []
        # an empty, valid claims ledger INSIDE this test's own temp dir, so
        # the reaper can never read the operator's real ledger
        self.claims = self.tmp / "no-claims.tsv"
        self.claims.write_text("")

    def tearDown(self):
        for p in self.procs:
            p.kill()
            try:
                p.wait(timeout=10)
            except subprocess.TimeoutExpired:  # pragma: no cover
                p.kill()
        self._tmp.cleanup()

    # -- helpers ---------------------------------------------------------
    def nl_root(self, name):
        """A shard-log ROOT whose path ENDS in a NEWLINE."""
        p = self.tmp / (name + "\n")
        p.mkdir(parents=True, exist_ok=True)
        return p

    def plain_root(self, name):
        """A shard-log ROOT whose path carries no newline (the ordinary case)."""
        p = self.tmp / name
        p.mkdir(parents=True, exist_ok=True)
        return p

    def make_shard(self, root, name, subdirs=()):
        """A shard-log dir under `root`, written 30 days ago.

        EVERY mtime under it is backdated, and the subdirectories are created
        BEFORE the backdating: the retention probe reads the whole tree, so a
        fresh subdirectory (or a fresh parent, whose mtime `mkdir` touches)
        would make guard (2) keep the dir -- and the row would pass for the
        wrong reason, on a guard this lane does not touch.
        """
        d = root / name
        d.mkdir(parents=True, exist_ok=True)
        for sub in subdirs:
            (d / sub).mkdir(exist_ok=True)
        t = time.time() - AGE_DAYS * 86400
        for p in list(d.rglob("*")) + [d]:
            try:
                os.utime(p, (t, t))
            except OSError:  # pragma: no cover
                pass
        return d

    def plant_cwd(self, directory):
        """A live process whose CWD is `directory`."""
        self.procs.append(subprocess.Popen(["sleep", "600"], cwd=str(directory),
                                           env=self.env))
        time.sleep(0.3)

    def gc(self, root):
        """The reaper, DRY RUN, over ONE shard-log root."""
        env = dict(self.env, BEZEL_STATUS_CLAIMS=str(self.claims))
        env.pop("BEZEL_STAGING_REF", None)
        env["BEZEL_SHARD_LOG_KEEP"] = str(root)
        return subprocess.run(["bash", str(GC), "--shard-logs"], cwd=str(self.repo.root),
                              env=env, capture_output=True, text=True)

    @staticmethod
    def counts(out):
        """(reaped, kept) from the shard-log summary line."""
        m = re.search(r"shard-logs reaped=(\d+) kept=(\d+)", out)
        # NOT an `assert`: `python -O` removes those, and a proof that has to
        # fail must fail under EVERY interpreter
        if m is None:
            raise AssertionError("no shard-log summary line in the reaper's output:\n" + out)
        return int(m.group(1)), int(m.group(2))

    # -- the rows --------------------------------------------------------
    def test_the_newline_root_keeps_the_shard_log_dir_a_live_process_is_in(self):
        """THE REGRESSION (#10399): a live process inside a shard-log dir under
        a NEWLINE-carrying root keeps it, and the PLAIN-root twin is the
        positive control in the same row."""
        nl = self.nl_root("nlroot")
        shard = self.make_shard(nl, SHARD_A)
        self.plant_cwd(shard)
        r = self.gc(nl)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stderr, "", r.stdout)
        # 1. the newline root: the dir a live process is IN is KEPT
        self.assertEqual(self.counts(r.stdout), (0, 1), r.stdout)
        self.assertIn("a live process runs from or is cwd'd in it", r.stdout)
        self.assertNotIn("written within 14d", r.stdout)
        self.assertNotIn("would reap kept shard-log dir", r.stdout)
        # 2. the PLAIN twin: the ordinary case still KEEPS it.  This is the
        #    row's positive control -- without it the row could be satisfied
        #    by a reaper that keeps nothing.
        plain = self.plain_root("plainroot")
        shard2 = self.make_shard(plain, SHARD_A)
        self.plant_cwd(shard2)
        r2 = self.gc(plain)
        self.assertEqual(r2.returncode, 0, r2.stdout + r2.stderr)
        self.assertEqual(r2.stderr, "", r2.stdout)
        self.assertEqual(self.counts(r2.stdout), (0, 1), r2.stdout)
        self.assertNotIn("would reap kept shard-log dir", r2.stdout)

    def test_the_newline_root_keeps_the_shard_log_dir_a_live_process_is_in_below(self):
        """The same, with the live process in a SUBDIRECTORY of the shard-log
        dir: the guard must fire for a process BELOW the dir too."""
        nl = self.nl_root("nlroot")
        shard = self.make_shard(nl, SHARD_A, subdirs=("sub",))
        self.plant_cwd(shard / "sub")
        r = self.gc(nl)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stderr, "", r.stdout)
        self.assertEqual(self.counts(r.stdout), (0, 1), r.stdout)
        self.assertIn("a live process runs from or is cwd'd in it", r.stdout)
        self.assertNotIn("written within 14d", r.stdout)
        self.assertNotIn("would reap kept shard-log dir", r.stdout)

    def test_the_newline_root_does_not_keep_a_shard_log_dir_an_unrelated_live_process_is_in(self):
        """An UNRELATED live process must not keep our shard-log dir.

        The unrelated directory is spelled the SAME as ours -- the same
        shard-log name -- but sits in a DIFFERENT newline-carrying root, so
        the live list holds the line `/20260101-000001-rc0`, which is what a
        needle compared by its LAST line would match on.  The first-line
        needle keys on the ROOT's first line, so the two roots cannot
        collide.  The `live` half is in the same row, so the row is RED on
        the base as well as RED under the last-line needle.
        """
        # half 1 (red on the base): the dir a live process is IN is KEPT
        nl = self.nl_root("nlroot")
        shard = self.make_shard(nl, SHARD_A)
        self.plant_cwd(shard)
        r = self.gc(nl)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stderr, "", r.stdout)
        self.assertEqual(self.counts(r.stdout), (0, 1), r.stdout)
        # half 2 (red under a LAST-line needle): a shard-log dir under
        # ANOTHER root, with nothing live in it, is REAPED even though an
        # unrelated live process is named the same way
        other = self.nl_root("otherroot")
        shard_b = self.make_shard(other, SHARD_B)
        self.assertTrue(shard_b.is_dir())
        third = self.nl_root("thirdroot")
        unrelated = third / SHARD_B
        unrelated.mkdir()
        t = time.time() - AGE_DAYS * 86400
        os.utime(unrelated, (t, t))
        self.plant_cwd(unrelated)
        r2 = self.gc(other)
        self.assertEqual(r2.returncode, 0, r2.stdout + r2.stderr)
        self.assertEqual(r2.stderr, "", r2.stdout)
        self.assertEqual(self.counts(r2.stdout), (1, 0), r2.stdout)
        self.assertNotIn("a live process runs from or is cwd'd in it", r2.stdout)
        self.assertNotIn("written within 14d", r2.stdout)


if __name__ == "__main__":
    unittest.main()
