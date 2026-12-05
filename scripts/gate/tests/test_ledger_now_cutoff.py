"""#10312 -- the haul figure must be the HONEST one.

THE DEFECT. `scripts/pick_ledger.sh` printed the number of issues the range
NAMES with a closing keyword, and subtracted only the ones that were ALREADY
CLOSED *before the range's base commit* -- the state before this range's
commits existed. A closure that happened SINCE then (a hand-close, a merge)
was invisible to that subtraction, so the figure OVERSTATED what the push
would really close. `scripts/run_status.sh` printed the RAW figure as the
run's haul target, and never read the ledger's sibling line at all.

MEASURED 2026-12-05 on the live range: the raw figure was 269 while only
247 of those issues were OPEN -- the row overstated the haul target by 22,
and by one more for every closure since the base commit's date.

THE FIX. The ledger asks the SAME question at a SECOND cutoff -- NOW -- and
prints the count of issues that are OPEN NOW: those are exactly the closures
the push will produce. "Now" is ONE explicit instant, captured once with
`date -u` and printed in the output, never an implicit "the current time"
read at two different moments. `scripts/run_status.sh` reads that line.

THE FOUR CASES, one self-test row each:

  * an issue that is OPEN NOW            -> counted (it is a closure the push
                                            will produce);
  * an issue CLOSED SINCE the base commit's date -> subtracted by the NOW
                                            cutoff, and INVISIBLE to the
                                            base-date cutoff (the defect);
  * an issue CLOSED BEFORE the base commit's date -> subtracted by both
                                            (the pre-base behaviour must not
                                            regress);
  * an analysis that FAILED              -> `unknown`, never 0, and the
                                            staging row FLAGS (#10287).

The fixture is synthetic: a fake `gh` with canned states, and a base commit
whose date is pinned 30 days into the past, so "closed since the base
commit's date" is a state the fixture can express on any day the test runs.
"""
import datetime as dt
import os
import stat
import sys
import tempfile
import unittest

from orch_tools_support import WANT, Repo, git_env, run

# A fake `gh api repos/<owner>/<repo>/issues/<n>`: the last argument is the
# path. The dates are RELATIVE to the moment the fake runs, so the fixture
# means the same thing on any day:
#   7001 open;
#   7002 closed 40 days ago  -- BEFORE the base commit's date (30 days ago);
#   7003 closed 2 days ago   -- SINCE the base commit's date (the defect);
#   7004 closed 1 hour ago   -- SINCE the base commit's date (a hand-close).
FAKE_GH = '''#!/usr/bin/env bash
# A fake `gh api repos/<owner>/<repo>/issues/<n>`: the last argument is the
# path. The states are canned so the ledger's subtraction is deterministic.
n="${2##*/}"
day() { date -u -d "$1" +%Y-%m-%dT%H:%M:%SZ; }
case "$n" in
  7001) printf '{"number":7001,"state":"open","closed_at":null}\\n' ;;
  7002) printf '{"number":7002,"state":"closed","closed_at":"%s"}\\n' "$(day '-40 days')" ;;
  7003) printf '{"number":7003,"state":"closed","closed_at":"%s"}\\n' "$(day '-2 days')" ;;
  7004) printf '{"number":7004,"state":"closed","closed_at":"%s"}\\n' "$(day '-1 hour')" ;;
  *) echo "gh: no such issue: $n" >&2; exit 1 ;;
esac
'''

# A `gh` that cannot answer anything: every issue state is UNKNOWN.
FAKE_GH_DEAD = '''#!/usr/bin/env bash
echo "gh: cannot reach the API" >&2
exit 1
'''

# A `gh` that answers for every issue but ONE: #7004's state is unreadable,
# so the honest figure is a LOWER BOUND and the row must say so.
FAKE_GH_PARTIAL = '''#!/usr/bin/env bash
n="${2##*/}"
if [ "$n" = 7004 ]; then
  echo "gh: cannot read issue $n" >&2
  exit 1
fi
day() { date -u -d "$1" +%Y-%m-%dT%H:%M:%SZ; }
case "$n" in
  7001) printf '{"number":7001,"state":"open","closed_at":null}\\n' ;;
  7002) printf '{"number":7002,"state":"closed","closed_at":"%s"}\\n' "$(day '-40 days')" ;;
  7003) printf '{"number":7003,"state":"closed","closed_at":"%s"}\\n' "$(day '-2 days')" ;;
  *) echo "gh: no such issue: $n" >&2; exit 1 ;;
esac
'''

# A `python3` that refuses to run scripts/pick_github_refs.py and defers
# everything else to the real interpreter.
FAKE_PYTHON = '''#!/bin/sh
for a in "$@"; do
  case "$a" in
    *pick_github_refs.py) echo "fake python3: cannot run $a" >&2; exit 3 ;;
  esac
done
exec %s "$@"
'''


def _write_exec(path, text):
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, os.stat(path).st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)


class _Base(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="ledger-now-")
        tmp = self._tmp.name
        self.env = git_env(tmp)
        # A sandbox for run_status.sh: every path it reads is overridden, and
        # the machine-wide probes are omitted (BEZEL_STATUS_SKIP), so the test
        # reads nothing outside its TemporaryDirectory.
        os.makedirs(os.path.join(tmp, "scratch", "gate-cycle"), exist_ok=True)
        os.makedirs(os.path.join(tmp, "fast"), exist_ok=True)
        for s in ("aot-bincache", "aot-harness"):
            os.symlink(os.path.join(tmp, "fast", s), os.path.join(tmp, "scratch", s))
        with open(os.path.join(tmp, "meminfo"), "w") as f:
            f.write("MemTotal: 33554432 kB\nMemAvailable: 20971520 kB\n")
        self.env.update({
            "BEZEL_SCRATCH": os.path.join(tmp, "scratch"),
            "BEZEL_GATE_PIDFILE": os.path.join(tmp, "scratch", "gate.pid"),
            "BEZEL_GATE_DONEFILE": os.path.join(tmp, "scratch", "gate.done"),
            "BEZEL_AOT_FAST_ROOT": os.path.join(tmp, "fast"),
            "BEZEL_MEMINFO": os.path.join(tmp, "meminfo"),
            "BEZEL_STATUS_SKIP": "jobserver builders lanes agents",
        })
        # The repo under test. The BASE COMMIT'S DATE is pinned 30 days into
        # the past, so that "closed since the base commit's date" is a state
        # the fixture can express (the ledger reads that date with
        # `git log -1 --format=%cI`).
        self.base_date = (dt.datetime.now(dt.timezone.utc)
                          - dt.timedelta(days=30)).strftime("%Y-%m-%dT%H:%M:%SZ")
        self.repo = Repo(os.path.join(tmp, "repo"), self.env)
        # The ledger asks GitHub about the repo this checkout tracks.
        self.repo.git("remote", "add", "origin", "https://github.com/s8lap/bezel-lang.git")
        base_env = dict(self.env)
        base_env["GIT_COMMITTER_DATE"] = self.base_date
        base_env["GIT_AUTHOR_DATE"] = self.base_date
        self.repo.git("commit", "--amend", "-q", "--no-edit",
                     "--date", self.base_date, env=base_env)
        self.repo.git("update-ref", "refs/remotes/origin/main", "HEAD")
        for rel, issue in (("a", 7001), ("b", 7002), ("c", 7003), ("d", 7004)):
            self.repo.change(rel, "fix #%d: a closing keyword\n\n%s" % (issue, WANT))
        # The fake `gh`, and the broken interpreters.
        self.fakegh = os.path.join(tmp, "bin")
        os.makedirs(self.fakegh)
        _write_exec(os.path.join(self.fakegh, "gh"), FAKE_GH)
        self.deadgh = os.path.join(tmp, "bin-dead")
        os.makedirs(self.deadgh)
        _write_exec(os.path.join(self.deadgh, "gh"), FAKE_GH_DEAD)
        self.partialgh = os.path.join(tmp, "bin-partial")
        os.makedirs(self.partialgh)
        _write_exec(os.path.join(self.partialgh, "gh"), FAKE_GH_PARTIAL)
        self.fakepy = os.path.join(tmp, "bin-py")
        os.makedirs(self.fakepy)
        _write_exec(os.path.join(self.fakepy, "python3"), FAKE_PYTHON % sys.executable)

    def tearDown(self):
        self._tmp.cleanup()

    def env_with(self, *dirs):
        env = dict(self.env)
        for d in dirs:
            env["PATH"] = d + os.pathsep + env["PATH"]
        return env

    def ledger(self, env=None):
        r = run("pick_ledger.sh", "origin/main..HEAD",
                cwd=self.repo.root, env=env or self.env_with(self.fakegh))
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        return r.stdout

    def status(self, env=None, target="100"):
        r = run("run_status.sh", "--staging", str(self.repo.root), "--target", target,
                cwd=self.repo.root, env=env or self.env_with(self.fakegh))
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def row(self, out, name):
        for ln in out.splitlines():
            if ln.split()[:1] == [name]:
                return ln
        self.fail("no %s row in:\n%s" % (name, out))


class HonestFigureTest(_Base):
    """The figure is the count of issues that are OPEN NOW."""

    def test_an_issue_that_is_open_now_is_counted(self):
        out = self.ledger()
        # The raw figure: every issue the range names with a closing keyword.
        self.assertIn("github-closable issues: 4\n", out)
        # The HONEST figure: only the one issue that is still open.
        self.assertIn("github-closable issues open now (newly closable): 1\n", out)

    def test_an_issue_closed_since_the_base_commit_is_subtracted(self):
        out = self.ledger()
        # The base-date cutoff CANNOT see it: three of the four issues were
        # not closed before the range's base commit.
        self.assertIn("github-closable issues not already closed at push time: 3\n", out)
        # The NOW cutoff subtracts both mid-run closures and the pre-base
        # one, so only the open issue is left.
        self.assertIn("github-closable issues already closed now (", out)
        self.assertIn(": 3\n", out)
        self.assertIn("github-closable issues open now (newly closable): 1\n", out)

    def test_an_issue_closed_before_the_base_commit_is_still_subtracted(self):
        out = self.ledger()
        # The base commit's own date is the cutoff of the PRE-BASE
        # subtraction, and it still subtracts what was closed before it.
        self.assertRegex(out, r"already closed at push time \(base \S+\): 1\n")
        self.assertIn("github-closable issues open now (newly closable): 1\n", out)

    def test_the_now_cutoff_is_one_explicit_timestamp(self):
        out = self.ledger()
        line = [ln for ln in out.splitlines() if "already closed now (" in ln]
        self.assertEqual(len(line), 1, out)
        self.assertRegex(line[0], r"already closed now \(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ\): 3$")


class StagingRowTest(_Base):
    """The row the coordinator reads."""

    def test_the_row_reads_the_honest_figure_not_the_raw_one(self):
        st = self.row(self.status(), "staging")
        # The raw figure is 4; the honest one is 1. The row must show the
        # honest one, or the haul target is measured against an overstatement.
        self.assertIn("closable 1/100", st)
        self.assertNotIn("closable 4/100", st)

    def test_a_failed_analysis_is_unknown_and_flags_the_row(self):
        out = self.status(env=self.env_with(self.fakegh, self.fakepy))
        st = self.row(out, "staging")
        self.assertIn("FLAG", st)
        self.assertIn("closable unknown/100", st)
        self.assertNotIn("closable 0/100", st)
        self.assertIn("ACTION: staging:", out)

    def test_an_unreachable_github_is_unknown_and_never_zero(self):
        # The closure analysis RAN (the figure is 4), but no issue state
        # could be read. The honest figure is then UNKNOWN: a broken query
        # and an empty haul are different answers.
        out = self.ledger(env=self.env_with(self.deadgh))
        self.assertIn("github-closable issues: 4\n", out)
        self.assertIn("github-closable issues whose state is unknown: 4\n", out)
        self.assertIn("github-closable issues open now (newly closable): unknown", out)
        self.assertNotIn("github-closable issues open now (newly closable): 0\n", out)
        st = self.row(self.status(env=self.env_with(self.deadgh)), "staging")
        self.assertIn("FLAG", st)
        self.assertIn("closable unknown/100", st)
        self.assertNotIn("closable 4/100", st)


class PartialStateTest(_Base):
    """One unreadable state makes the figure a LOWER BOUND, and says so."""

    def test_one_unreadable_state_is_a_lower_bound_and_flags_the_row(self):
        out = self.ledger(env=self.env_with(self.partialgh))
        self.assertIn("github-closable issues whose state is unknown: 1\n", out)
        # The figure counts what is KNOWN to be open; the unknown state could
        # be one more, so the row must not present it as the exact figure.
        self.assertIn("github-closable issues open now (newly closable): 1\n", out)
        st = self.row(self.status(env=self.env_with(self.partialgh)), "staging")
        self.assertIn("FLAG", st)
        self.assertIn("closable 1/100", st)
        self.assertIn("LOWER BOUND", self.status(env=self.env_with(self.partialgh)))


class EmptyRangeTest(_Base):
    """A range that closes nothing is a REAL zero, not an unknown."""

    def test_a_range_with_no_closing_reference_is_a_real_zero(self):
        repo = Repo(os.path.join(self._tmp.name, "empty"), self.env)
        repo.git("remote", "add", "origin", "https://github.com/s8lap/bezel-lang.git")
        repo.git("update-ref", "refs/remotes/origin/main", "HEAD")
        repo.change("a", "lane work, no issue named\n\n" + WANT)
        r = run("pick_ledger.sh", "origin/main..HEAD", cwd=repo.root,
                env=self.env_with(self.fakegh))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("github-closable issues: 0\n", r.stdout)
        self.assertIn("github-closable issues open now (newly closable): 0\n", r.stdout)
        s = run("run_status.sh", "--staging", str(repo.root), "--target", "100",
                cwd=repo.root, env=self.env_with(self.fakegh))
        self.assertEqual(s.returncode, 0, s.stderr)
        st = self.row(s.stdout, "staging")
        self.assertIn("closable 0/100", st)
        self.assertIn(" OK ", st)


class FailedAnalysisFigureTest(_Base):
    """The ledger's own figures when the analysis cannot run (#10287)."""

    def test_a_failed_analysis_is_unknown_not_zero(self):
        out = self.ledger(env=self.env_with(self.fakegh, self.fakepy))
        self.assertIn("github-closable issues: unknown\n", out)
        self.assertNotIn("github-closable issues: 0\n", out)
        self.assertIn("github-closable issues open now (newly closable): unknown", out)
        self.assertNotIn("github-closable issues open now (newly closable): 0\n", out)


if __name__ == "__main__":
    unittest.main()
