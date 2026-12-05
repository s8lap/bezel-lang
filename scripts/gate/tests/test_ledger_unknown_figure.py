"""#10287 — a FAILED GitHub-closure analysis is `unknown`, NEVER 0.

THE DEFECT. `scripts/pick_ledger.sh` computes its GitHub-closure figures
through `scripts/pick_github_refs.py`. When that analysis FAILED -- a crash,
a missing `python3`, an unreadable revision -- the ledger printed

    github-closable issues: 0

and exited 0. `scripts/run_status.sh` reads that line and DISCARDS the
ledger's stderr, so the coordinator's `staging` row read

    staging    OK    r30-c1 @ 5f93841b2 | closable 0/100 | fix-named 230

-- a SILENT ZERO that looks healthy, on the very number the run's haul
target ("N+ issue CLOSURES") is measured against. "This range closes
nothing" and "the tool that counts it broke" are DIFFERENT ANSWERS, and
only the second one is a broken tool.

THE FIX. The ledger reads the analysis's EXIT STATUS: a non-zero exit means
the analysis did not run, and the figures are then `unknown` -- never 0. The
`staging` row reads `closable unknown/100` and FLAGS, with an ACTION line
naming the failure.

THE SELF-TEST needs no network and no change to the tool under test: the
analysis is started through its shebang (`#!/usr/bin/env python3`), so a
`python3` on PATH that refuses to run `pick_github_refs.py` makes the
analysis fail exactly the way a broken or missing `python3` does.
"""
import os
import stat
import subprocess
import sys
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, fake_gh_open, git_env, run, with_path

# A `python3` that refuses to run scripts/pick_github_refs.py and defers
# everything else to the real interpreter.
FAKE_PYTHON = """#!/bin/sh
for a in "$@"; do
  case "$a" in
    *pick_github_refs.py) echo "fake python3: cannot run $a" >&2; exit 3 ;;
  esac
done
exec %s "$@"
"""


class _Base(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="ledger-unknown-")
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
        # The repo under test: ONE commit that closes an issue, ahead of
        # origin/main, so `origin/main..HEAD` is the range the ledger reads.
        self.repo = Repo(os.path.join(tmp, "repo"), self.env)
        # The ledger asks GitHub about the repo this checkout tracks, and the
        # staging row now measures the HONEST figure (#10312): the issues that
        # are OPEN NOW. So the states are canned -- a fake `gh` that reports
        # every issue as open -- instead of the REAL state of a real issue.
        self.repo.git("remote", "add", "origin", "https://github.com/s8lap/bezel-lang.git")
        self.repo.git("update-ref", "refs/remotes/origin/main", "HEAD")
        self.repo.change("a", "fix #4100: a closing keyword\n\n" + WANT)
        # The fake interpreter.
        self.fakebin = os.path.join(tmp, "bin")
        os.makedirs(self.fakebin)
        p = os.path.join(self.fakebin, "python3")
        with open(p, "w") as f:
            f.write(FAKE_PYTHON % sys.executable)
        os.chmod(p, os.stat(p).st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)
        # The fake `gh`, on PATH for every call below.
        self.ghbin = fake_gh_open(tmp)
        self.env = with_path(self.env, self.ghbin)

    def tearDown(self):
        self._tmp.cleanup()

    def env_broken(self):
        """The environment in which the analysis cannot run."""
        env = dict(self.env)
        env["PATH"] = self.fakebin + os.pathsep + env["PATH"]
        return env

    def ledger(self, env=None):
        return run("pick_ledger.sh", "origin/main..HEAD",
                   cwd=self.repo.root, env=env or self.env)

    def status(self, env=None, target="100"):
        r = run("run_status.sh", "--staging", str(self.repo.root), "--target", target,
                cwd=self.repo.root, env=env or self.env)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def row(self, out, name):
        for ln in out.splitlines():
            if ln.split()[:1] == [name]:
                return ln
        self.fail("no %s row in:\n%s" % (name, out))


class LedgerFigureTest(_Base):
    """The ledger's own figure."""

    def test_the_healthy_figure_is_a_number(self):
        r = self.ledger()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("github-closable issues: 1\n", r.stdout)

    def test_a_failed_analysis_is_unknown_and_never_zero(self):
        r = self.ledger(env=self.env_broken())
        # The report WAS produced, so the exit code still means "the ledger
        # ran"; the loudness is IN the report, because run_status.sh discards
        # the ledger's stderr.
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("github-closable issues: unknown\n", r.stdout)
        self.assertNotIn("github-closable issues: 0\n", r.stdout)
        self.assertIn("distinct issues GitHub would close (keyword rule, subject+body, any kind): unknown\n",
                      r.stdout)
        self.assertIn("the GitHub-closure analysis FAILED", r.stdout)

    def test_a_failed_analysis_says_why_it_failed(self):
        r = self.ledger(env=self.env_broken())
        self.assertIn("pick_github_refs.py exited 3", r.stdout)
        self.assertIn("already closed at push time: unknown (the GitHub-closure analysis failed)",
                      r.stdout)


class StagingRowTest(_Base):
    """The row the coordinator reads."""

    def test_the_healthy_row_is_unchanged(self):
        st = self.row(self.status(), "staging")
        self.assertIn(" OK ", st)
        self.assertIn("closable 1/100", st)
        self.assertIn("fix-named 1", st)

    def test_a_failed_analysis_flags_the_row_with_an_action(self):
        out = self.status(env=self.env_broken())
        st = self.row(out, "staging")
        self.assertIn("FLAG", st)
        self.assertIn("closable unknown/100", st)
        self.assertNotIn("closable 0/100", st)
        self.assertIn("ACTION: staging:", out)
        self.assertIn("UNKNOWN", out)

    def test_a_failed_analysis_does_not_claim_the_target_is_reached(self):
        # The healthy row reaches the target and says so; the failing row
        # must not carry that ACTION (it has not measured the haul at all).
        out = self.status(env=self.env_broken(), target="1")
        self.assertIn("ACTION: staging:", out)
        self.assertNotIn("issues GitHub would close (target 1)", out)


class AnalysisExitStatusTest(_Base):
    """The tool's own contract: a non-zero exit means THE ANALYSIS DID NOT RUN."""

    def test_an_unreadable_revision_is_a_non_zero_exit_not_an_empty_answer(self):
        # MEASURED 2026-12-05: `messages_for` used to swallow the git log
        # failure and return an empty list, so "the messages were never read"
        # reached the ledger as "this range closes nothing" -- and was
        # printed as 0.
        r = subprocess.run([str(SCRIPTS / "pick_github_refs.py"), "--rev", "0" * 40],
                           cwd=str(self.repo.root), env=self.env,
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0, r.stdout)
        self.assertEqual(r.stdout, "")


if __name__ == "__main__":
    unittest.main()
