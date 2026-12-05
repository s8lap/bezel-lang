"""#10383: the `git worktree list --porcelain` reads a NEWLINE-carrying path defeats.

`git worktree list --porcelain` prints a worktree path RAW -- it does not
C-quote it -- so a path carrying a NEWLINE spans TWO LINES and a
line-oriented read keeps only the FIRST.  The truncated path is a PREFIX of
the real one.

Two of the reads were HARMFUL, and this file pins both:

* `scripts/handback_check.sh` (the `scripts` row) read the truncated path, so
  `[ -d "$wt" ]` was false, so the untracked-scripts scan was SKIPPED -- and
  the row printed a PASS it had never earned.  A check that silently does not
  run is the worst class of this defect: it reports nothing, so nothing looks
  wrong.  The regression is that the check RUNS and its verdict is RIGHT, not
  merely that it fails.

* `scripts/lane_status.sh` (the basename lookup and the auto-detect) DROPPED
  such a worktree from the table, so the lane pool was UNDER-REPORTED -- and
  `scripts/run_status.sh` counts that table's rows to report the pool.

The paths here are built as SHELL LITERALS (a real newline inside the
string), never with a command substitution: command substitution strips
trailing newlines, so a path built that way silently loses its newline.

Every row is a DISCRIMINATING PAIR from ONE baseline: the newline-carrying
worktree must reach the SAME verdict as a plain one with byte-identical
content, and the control half of each pair is asserted IN THE SAME ROW (the
repo's own style -- see test_reapers.py's "control:" assertions).  On the base
the two disagreed (the newline one PASSed where the plain one FAILed, and the
newline one was missing from the table), so every row here can go red -- none
of them is green on the base.
"""
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env, run

# Worktree DIRECTORY NAMES carrying a newline, as Python literals.
NL_HARD = "nl\nhere"    # holds an untracked script WITH a hardcoded /home path
NL_CLEAN = "nl2\nwarn"  # holds an untracked script WITHOUT one


def table_rows(out):
    """The lane_status.sh table's rows: the lines between the header and the
    blank line that ends the table."""
    lines = out.splitlines()
    if not lines or not lines[0].startswith("WORKTREE"):
        return []
    rows = []
    for line in lines[1:]:
        if not line.strip():
            break
        rows.append(line)
    return rows


class NewlineWorktreeTest(unittest.TestCase):
    """One repo, four worktrees on four branches at the SAME commit: two whose
    paths carry a newline, two whose paths do not.  The untracked content is
    byte-identical between the newline worktree and its plain control, so any
    verdict difference between them is the defect."""

    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="nlwt-")
        cls.tmp = pathlib.Path(cls._tmp.name).resolve()
        cls.env = git_env(cls.tmp.name)
        cls.repo = Repo(str(cls.tmp / "repo"), cls.env)
        cls.repo.git("switch", "-q", "-c", "lane")
        cls.repo.change("src/sema/a.cpp", "fix #4100: a\n\n" + WANT)
        cls.repo.git("switch", "-q", "main")
        for br in ("other", "warn"):
            cls.repo.git("branch", br, "lane")

        # `git worktree add` stores the path VERBATIM -- a newline in it is
        # carried into `git worktree list --porcelain` as a second line.
        cls.nl_wt = cls.tmp / "wt" / NL_HARD
        cls.plain_wt = cls.tmp / "wt" / "plain"
        cls.nl_clean_wt = cls.tmp / "wt" / NL_CLEAN
        cls.repo.git("worktree", "add", "-q", str(cls.nl_wt), "lane")
        cls.repo.git("worktree", "add", "-q", str(cls.plain_wt), "other")
        cls.repo.git("worktree", "add", "-q", str(cls.nl_clean_wt), "warn")
        # THE UNTRACKED SCRIPTS the `scripts` row is supposed to look at.
        # `u.sh` hardcodes an absolute /home path (what ratchet #3413 hunts);
        # `clean.sh` does not, so it must WARN ("untracked") and not FAIL.
        for wt in (cls.nl_wt, cls.plain_wt):
            (wt / "scripts").mkdir(parents=True, exist_ok=True)
            (wt / "scripts" / "u.sh").write_text("#!/bin/sh\nREPO=/home/someone/checkout\n")
        (cls.nl_clean_wt / "scripts").mkdir(parents=True, exist_ok=True)
        (cls.nl_clean_wt / "scripts" / "clean.sh").write_text("#!/bin/sh\necho hi\n")

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def check(self, branch):
        return run("handback_check.sh", branch, "--base", "main",
                   "--repo", str(self.repo.root), cwd=self.repo.root, env=self.env)

    @staticmethod
    def row(out, name):
        m = re.search(r"^(PASS|WARN|FAIL|SKIP)\s+%s\b.*$" % re.escape(name), out, re.M)
        assert m is not None, "no %s row in:\n%s" % (name, out)
        return m.group(0)

    # -- site 1: handback_check.sh's `scripts` row ---------------------------

    def test_the_scripts_row_runs_on_a_newline_worktree(self):
        """THE REGRESSION (#10383, site `handback_check.sh`): the row read the
        worktree path LINE-ORIENTED, so a path carrying a NEWLINE was
        truncated to a PREFIX, `[ -d "$wt" ]` was false, and the untracked
        scan was SKIPPED -- the row printed a PASS it had never earned.

        The acceptance is that the check RUNS and its verdict is RIGHT, so
        this asserts the FAIL and the file it names -- not merely that the
        row is not PASS.
        """
        r = self.check("lane")
        row = self.row(r.stdout, "scripts")
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("scripts/u.sh(untracked)", row)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)

    def test_the_newline_worktree_and_the_plain_one_get_the_same_verdict(self):
        """THE DISCRIMINATING PAIR, from ONE baseline: the two worktrees hold
        byte-identical untracked content, so the row must reach the SAME
        verdict for both.  On the base the newline one PASSed ("no new
        scripts/*.sh ... with a hardcoded /home path") while the plain one
        FAILed -- which is the defect, in one line.
        """
        nl = self.row(self.check("lane").stdout, "scripts")
        plain = self.row(self.check("other").stdout, "scripts")
        self.assertEqual(nl.split(None, 1)[0], plain.split(None, 1)[0], nl + " || " + plain)
        self.assertIn("scripts/u.sh(untracked)", nl)
        self.assertIn("scripts/u.sh(untracked)", plain)

    def test_the_untracked_row_warns_on_a_newline_worktree_and_stays_one_line(self):
        """THE OTHER HALF OF THE SAME ROW (#10383): an untracked script with
        NO hardcoded /home path must WARN ("untracked ... not in the
        handback"), not PASS -- so the scan really RAN.  On the base the
        scan was skipped and the row PASSed.

        The WARN row also names the worktree, and a row is ONE line: the
        path carries a newline, so it is shown with its control bytes as '?'
        -- a raw newline would split the row into two and break the reader
        that counts the rows.
        """
        r = self.check("warn")
        row = self.row(r.stdout, "scripts")
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("clean.sh", row)
        self.assertNotIn("nl2\nwarn", row)
        self.assertIn("nl2?warn", row)
        # the row is ONE physical line
        self.assertEqual(len([l for l in r.stdout.splitlines()
                              if l.startswith("WARN  scripts")]), 1, r.stdout)

    # -- site 2: lane_status.sh's two reads ---------------------------------

    def _lane_status(self, *args):
        # lane_status.sh derives its root from its OWN location, so it runs
        # as a copy inside the throwaway repo -- the shape the coordinator
        # uses (one tree, against another).
        dst = self.repo.root / "scripts" / "lane_status.sh"
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(SCRIPTS / "lane_status.sh", dst)
        dst.chmod(0o755)
        return subprocess.run([str(dst)] + list(args), cwd=str(self.repo.root),
                              env=self.env, capture_output=True, text=True, timeout=60)

    def test_the_auto_detect_reports_the_newline_worktree(self):
        """THE REGRESSION (#10383, site `lane_status.sh`): the auto-detect
        handed the TRUNCATED path to `[ -f "$idx" ]`, which failed, so the
        worktree was DROPPED from the table -- an UNDER-REPORT of the lane
        pool, and `scripts/run_status.sh` counts that table's rows.

        The row is ONE line: the table is line-oriented and
        scripts/run_status.sh sums its 6th column, so a raw newline in the
        name would split the row and corrupt the count.  Control bytes are
        shown as '?'.
        """
        r = self._lane_status()
        rows = table_rows(r.stdout)
        names = [row.split()[0] for row in rows]
        self.assertEqual(len(rows), 3, r.stdout)
        self.assertIn("plain", names)
        self.assertIn("nl?here", names)
        self.assertIn("nl2?warn", names)
        for row in rows:
            self.assertNotIn("\n", row)

    def test_the_basename_lookup_finds_the_newline_worktree(self):
        """THE REGRESSION (#10383, site `lane_status.sh`): the basename
        lookup compared a truncated last component against the name asked
        for, so a worktree whose basename carries a newline was reported as
        "no such worktree" -- with the name SPLIT over two lines on stderr.

        The CONTROL is in this row: the ordinary basename must still
        resolve, or a fix that only ever found newline paths would satisfy
        the assertion above and break the common path.
        """
        r = self._lane_status(NL_HARD)
        self.assertNotIn("no such worktree", r.stderr)
        rows = table_rows(r.stdout)
        self.assertEqual(len(rows), 1, r.stdout + r.stderr)
        self.assertEqual(rows[0].split()[0], "nl?here")
        # the CONTROL
        c = self._lane_status("plain")
        self.assertNotIn("no such worktree", c.stderr)
        crows = table_rows(c.stdout)
        self.assertEqual(len(crows), 1, c.stdout + c.stderr)
        self.assertEqual(crows[0].split()[0], "plain")


if __name__ == "__main__":
    unittest.main()
