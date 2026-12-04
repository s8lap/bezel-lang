"""scripts/pick_github_refs.py, scripts/pick_issues.sh --github and the
GitHub-closure section of scripts/pick_ledger.sh (#7515).

Three things the ledger must get right, one self-test row per shape:

  * a closing keyword and its reference on ONE line -- in the SUBJECT or in
    the BODY. That is the shape #7512 already pinned;
  * the two SPLIT ACROSS A NEWLINE: the keyword at the end of one line and
    the #NNN at the start of the next. MEASURED on this repository's own
    history (2026-12-04): commits 8d231fa9c5 and fbe222134d closed #3500 and
    #3310 exactly that way, and GitHub's own `closed` event names THAT commit
    as the closer. The old same-line-only rule counted neither;
  * an issue that was ALREADY CLOSED before the range's base commit: GitHub
    will not close it again for this push, so the "would close" figure has to
    subtract it before it can be compared with the push's closed count.

The ledger must also say WHICH closing reference carries WHICH issue -- the
commit, the keyword, where the reference sits and whether the keyword and the
reference share a line.
"""
import json
import os
import stat
import tempfile
import unittest

from orch_tools_support import WANT, Repo, git_env, run

FAKE_GH = """#!/usr/bin/env bash
# A fake `gh api repos/<owner>/<repo>/issues/<n>`: the last argument is the
# path. The states are canned so the ledger's subtraction is deterministic.
n="${2##*/}"
case "$n" in
  4001) echo '{"number":4001,"state":"closed","closed_at":"2001-01-01T00:00:00Z"}' ;;
  4002) echo '{"number":4002,"state":"open","closed_at":null}' ;;
  4003) echo '{"number":4003,"state":"closed","closed_at":"2999-01-01T00:00:00Z"}' ;;
  *) echo "gh: no such issue: $n" >&2; exit 1 ;;
esac
"""


class _Base(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="pick-github-")
        tmp = self._tmp.name
        self.env = git_env(tmp)
        self.repo = Repo(tmp + "/repo", self.env)
        # The ledger asks GitHub about the repo this checkout tracks.
        self.repo.git("remote", "add", "origin", "https://github.com/s8lap/bezel-lang.git")
        # The commits under test live on a lane branch, so that main..lane is
        # the range the ledger reports on.
        self.repo.git("switch", "-q", "-c", "lane")
        self.fakegh = os.path.join(tmp, "bin")
        os.makedirs(self.fakegh)
        p = os.path.join(self.fakegh, "gh")
        with open(p, "w") as f:
            f.write(FAKE_GH)
        os.chmod(p, os.stat(p).st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)

    def tearDown(self):
        self._tmp.cleanup()

    def env_with_fake_gh(self):
        env = dict(self.env)
        env["PATH"] = self.fakegh + os.pathsep + env["PATH"]
        return env

    def commit(self, rel, msg):
        return self.repo.change(rel, msg + "\n\n" + WANT)

    def ledger(self, *args, env=None):
        r = run("pick_ledger.sh", *args, cwd=self.repo.root, env=env or self.env)
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        return r.stdout


class ClosingShapeTest(_Base):
    """The rule: one keyword closes exactly the one reference that follows it."""

    def issues(self, msg):
        import subprocess
        from orch_tools_support import SCRIPTS
        r = subprocess.run([str(SCRIPTS / "pick_issues.sh"), "--github"], input=msg,
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.strip()

    def refs(self, msg):
        import subprocess
        from orch_tools_support import SCRIPTS
        r = subprocess.run([str(SCRIPTS / "pick_issues.sh"), "--github-refs"], input=msg,
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        return [ln.split("\t") for ln in r.stdout.splitlines() if ln.strip()]

    def test_subject_keyword_and_reference_on_one_line_closes(self):
        self.assertEqual(self.issues("fix #1001: pair\n\nbody\n"), "#1001")

    def test_body_keyword_and_reference_on_one_line_closes(self):
        self.assertEqual(self.issues("lane work\n\nFixes #1003\n"), "#1003")

    def test_keyword_and_reference_split_across_a_newline_closes(self):
        # The keyword ends a line, the reference starts the next.
        self.assertEqual(self.issues("fix #1005\n"), "#1005")
        self.assertEqual(self.issues("lane work\n\nall fixed\n#1006 done\n"), "#1006")

    def test_one_keyword_closes_only_the_first_reference(self):
        self.assertEqual(self.issues("fix #1001 #1002: pair\n"), "#1001")

    def test_a_second_reference_needs_its_own_keyword(self):
        self.assertEqual(self.issues("fix #1012: a\n\nCloses #1013\n"), "#1012 #1013")

    def test_narrow_is_not_a_closing_keyword(self):
        self.assertEqual(self.issues("narrow #1004: partial\n\nsee #1004\n"), "")

    def test_prose_keyword_closes(self):
        self.assertEqual(self.issues("bank\n\nif a lane closes #1006, re-bank\n"), "#1006")

    def test_a_reference_with_no_keyword_before_it_closes_nothing(self):
        self.assertEqual(self.issues("issue #1007: prose only\n\nrelated to #1007\n"), "")

    def test_the_refs_name_the_keyword_the_place_and_the_shape(self):
        rows = self.refs("fix #1001: pair\n\nall fixed\n#1006 done\n")
        self.assertEqual(rows, [["#1001", "fix", "subject", "same-line"],
                                ["#1006", "fixed", "body", "newline-split"]])

    def test_a_keyword_in_the_subject_may_bind_a_reference_in_the_body(self):
        rows = self.refs("fix\n#1009 done\n")
        self.assertEqual(rows, [["#1009", "fix", "body", "newline-split"]])


class LedgerAttributionTest(_Base):
    """The ledger says WHICH closing reference carries WHICH issue."""

    def test_the_ledger_names_the_commit_and_the_keyword(self):
        sha = self.commit("a", "fix #4001: first")
        out = self.ledger("main..lane")
        self.assertIn("distinct issues GitHub would close (keyword rule, subject+body, any kind): 1\n", out)
        self.assertIn("-- closing references (the commit and the keyword that carry each issue):", out)
        self.assertIn("#4001", out)
        self.assertIn(sha[:10], out)
        self.assertIn("fix(subject)", out)

    def test_the_ledger_marks_the_newline_split_shape(self):
        self.commit("b", "fix #4001\n\nall fixed\n#4002 done\n")
        out = self.ledger("main..lane")
        self.assertIn("newline-split", out)
        self.assertIn("#4002", out)

    def test_a_body_reference_is_marked_as_a_body(self):
        self.commit("c", "lane work\n\nCloses #4001\n")
        out = self.ledger("main..lane")
        self.assertIn("Closes(body)", out)

    def test_the_github_flag_prints_only_the_github_section(self):
        self.commit("d", "fix #4001: first")
        out = self.ledger("--github", "main..lane")
        self.assertIn("github-closable issues: 1", out)
        self.assertNotIn("UNATTRIBUTED", out)
        self.assertNotIn("distinct fix issues", out)


class AlreadyClosedTest(_Base):
    """Would-close is not newly-closed (#7515, part 3)."""

    def test_an_issue_closed_before_the_base_is_subtracted(self):
        self.commit("a", "fix #4001: closed long ago\n")
        self.commit("b", "fix #4002: still open\n")
        out = self.ledger("main..lane", env=self.env_with_fake_gh())
        self.assertIn("github-closable issues: 2", out)
        self.assertIn("github-closable issues already closed at push time", out)
        self.assertIn(": 1\n", out)          # exactly one of the two was closed
        self.assertIn("github-closable issues not already closed at push time: 1", out)

    def test_an_issue_closed_after_the_base_is_not_subtracted(self):
        self.commit("a", "fix #4003: closed in the far future\n")
        out = self.ledger("main..lane", env=self.env_with_fake_gh())
        self.assertIn("github-closable issues already closed at push time", out)
        self.assertIn(": 0\n", out)
        self.assertIn("github-closable issues not already closed at push time: 1", out)

    def test_an_unreadable_state_is_unknown_and_never_counted_as_closed(self):
        self.commit("a", "fix #9999: no such issue\n")
        out = self.ledger("main..lane", env=self.env_with_fake_gh())
        self.assertIn("github-closable issues whose state is unknown: 1", out)
        self.assertIn("github-closable issues not already closed at push time: 0", out)

    def test_without_gh_the_figure_is_unknown_not_zero(self):
        self.commit("a", "fix #4001: closed long ago\n")
        out = self.ledger("main..lane", env=self.env_with_fake_gh())
        self.assertNotIn("github-closable issues already closed at push time: 0", out)

    def test_the_no_closed_flag_skips_the_step(self):
        self.commit("a", "fix #4001: closed long ago\n")
        out = self.ledger("--no-closed", "main..lane", env=self.env_with_fake_gh())
        self.assertIn("github-closable issues already closed at push time: unknown (skipped", out)


if __name__ == "__main__":
    unittest.main()
