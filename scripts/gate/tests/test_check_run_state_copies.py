"""The run-state-copy check's own verdict, exit code and operator text (#10352).

WHY A SUBPROCESS IN A THROWAWAY REPOSITORY. The two defects this module pins
are properties of the PROCESS's verdict and exit code, not of a function's
return value:

  * the check must stay GREEN on the tree that follows a push.  The gate's own
    push moves `origin/main` past the commit the pushed tree names, so an
    equality ("the claimed sha must be a prefix of the live one") test has no
    fixed point: it is green in the window between two pushes and RED on the
    tree the push lands.  Measured with a real `git push` to a bare remote:
    `OK -- 4 copies agree`, exit 0, before the push; `FAIL ... the copies say
    `origin/main` is '81555cbab', but the live `origin/main` is 8023e44de...`,
    exit 1, on that same tree after it.  Here the same shape is rebuilt from
    scratch: commit A, then commit B on top of it, the copies claiming A and
    `origin/main` set to B.
  * the check must FAIL CLOSED with exit 2 and its documented message when a
    copy's region cannot be found.  Measured on the pre-fix tree: the
    fail-closed path raised `NameError: name 'spec' is not defined` instead of
    `CheckError`, so the documented message was never printed and exit 2 became
    exit 1 -- and because the manifest is run-scoped, re-pointing it is the
    FIRST thing the next run does.

`scripts/check_run_state_copies.py` resolves its repository from its own path
(`REPO = dirname(dirname(abspath(__file__)))`), so copying it into a temp
directory's `scripts/` and writing the five copies beside it gives a complete,
isolated checkout -- no build, no network, no shared git state, and nothing
that could touch a live gate's markers.

The two phase-text tests read `scripts/gate_full_cycle.sh`'s TEXT, which is the
only way to pin an operator-facing message that only a full cycle would print.
"""

import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent                       # scripts/
CHECK = SCRIPTS / "check_run_state_copies.py"
CYCLE_SH = SCRIPTS / "gate_full_cycle.sh"

sys.path.insert(0, str(SCRIPTS))
from git_sandbox import clean_git_env  # noqa: E402

# The four copies the check's manifest names (CLAUDE.md dropped 2026-12-16), with the anchor each region is
# found by.  Kept in step with COPIES in the check itself; the check FAILS
# CLOSED if a region cannot be found, so a drift here shows up as a failure
# rather than as a silent pass.
COPY_FILES = (
    "docs/ops/heartbeat.md",
    "docs/proposals/papers/master-plan.md",
    "docs/proposals/papers/campaigns/builtin-call-admission.md",
    "docs/proposals/papers/campaigns/closures-cells.md",
)

AUTOMATION_ID = "aut_245b6700e001TnKAlB6SmWuLwD"
EXPIRES = "expires 2026-12-07T16:36:00+13:00"

# A sha that is a valid 9-hex abbreviation and is not a commit in the throwaway
# repository: the "never pushed, or not fetched" case ARM 2 must still catch.
NEVER_PUSHED = "deadbeefff"


def _copy_text(path, claimed_sha):
    """One copy's run-state region, stating all four facts and the sha claim."""
    common = ("id `%s`, `%s`" % (AUTOMATION_ID, EXPIRES))
    if path == "CLAUDE.md":
        return (
            "**⇒ R44 (2026-12-04, owner directive): THE RUN'S END IS "
            "2026-12-07 16:36 NZDT.** %s\n"
            "**⇒ R44 (2026-12-05, owner directive): THE GATE ALREADY RAN AND "
            "PUSHED -- `origin/main` IS NOW `%s`.**\n"
            "**⇒ R44 (2026-12-04, owner directive): THIS RUN'S POOL IS "
            "**4 MINIMAX LANES**.**\n" % (common, claimed_sha))
    if path == "docs/ops/heartbeat.md":
        return (
            "## R44 (2026-12-04 → 2026-12-07)\n"
            "2. **THE GATE ALREADY RAN AND PUSHED.** **`origin/main` IS NOW "
            "`%s`**\n"
            "3. %s.\n"
            "1. **The pool is 4 MiniMax agents.**\n" % (claimed_sha, common))
    if path == "docs/proposals/papers/master-plan.md":
        return (
            "**R44 (2026-12-04, owner directive): THE RUN'S END IS 2026-12-07 "
            "16:36 NZDT (MONDAY)** ... **THE GATE ALREADY RAN AND PUSHED** ... "
            "**`origin/main` IS NOW `%s`** ... Pool: 4 MiniMax agents in total "
            "... (%s).\n" % (claimed_sha, common))
    # The two campaign docs' coordinator blocks.
    return (
        "- R44 coordinator (OpenCode MiniMax-M4). The run ends **2026-12-07 "
        "16:36 NZDT (MONDAY)** ... **THE GATE ALREADY RAN AND PUSHED** ... "
        "**`origin/main` IS NOW `%s`** ... Pool: 4 MiniMax agents ... (%s).\n"
        % (claimed_sha, common))


def _git(repo, *args):
    # NO `GIT_*` variable is INHERITED (issue #11336): with `GIT_DIR`
    # exported, `git -C <repo>` would act on THAT repository instead of the
    # throwaway one this test builds -- and the `git config` calls would write
    # the identity into the CALLER's configuration.  The identity is named
    # EXPLICITLY here, so the test does not depend on the operator's global
    # configuration for it.
    out = subprocess.run(["git", "-C", repo] + list(args),
                         capture_output=True, text=True, timeout=120,
                         env=clean_git_env({
                             "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@t",
                             "GIT_COMMITTER_NAME": "t",
                             "GIT_COMMITTER_EMAIL": "t@t"}))
    if out.returncode != 0:
        raise AssertionError("git %s failed in %s: %s"
                             % (" ".join(args), repo, out.stderr.strip()))
    return out.stdout.strip()


class RunStateCopyCheckTest(unittest.TestCase):
    """Drive the real script as a subprocess in a throwaway repository."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="bezel-runstate-")
        self.addCleanup(self._tmp.cleanup)
        self.repo = self._tmp.name
        os.makedirs(os.path.join(self.repo, "scripts"))
        shutil.copyfile(str(CHECK),
                        os.path.join(self.repo, "scripts", CHECK.name))
        for rel in COPY_FILES:
            full = os.path.join(self.repo, rel)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "w", encoding="utf-8") as handle:
                handle.write(_copy_text(rel, "PLACEHOLDER"))

    # -- helpers ----------------------------------------------------------

    def _write_copies(self, claimed_sha):
        for rel in COPY_FILES:
            with open(os.path.join(self.repo, rel), "w",
                      encoding="utf-8") as handle:
                handle.write(_copy_text(rel, claimed_sha))

    def _commit(self, message):
        # A marker file guarantees every commit changes the tree, so a commit
        # that only rewrites the copies to identical bytes still succeeds.
        marker = os.path.join(self.repo, "commit-marker.txt")
        with open(marker, "w", encoding="utf-8") as handle:
            handle.write(message + "\n")
        _git(self.repo, "add", "scripts/check_run_state_copies.py",
             "commit-marker.txt", *COPY_FILES)
        _git(self.repo, "-c", "user.name=bezel-test",
             "-c", "user.email=bezel-test@example.invalid",
             "commit", "-q", "-m", message)
        return _git(self.repo, "rev-parse", "HEAD")

    def _run_strict(self):
        out = subprocess.run(
            ["python3", os.path.join(self.repo, "scripts", CHECK.name),
             "--strict"],
            capture_output=True, text=True, timeout=120, cwd=self.repo)
        return out.returncode, out.stdout, out.stderr

    # -- ARM 2: the verdict must not move when `origin/main` advances ------

    def test_green_after_a_push_that_moves_origin_main_past_the_claimed_commit(self):
        """The gate's own push lands a tree whose copies name the PREVIOUS sha.

        This is the row an equality test cannot pass: `origin/main` is B, the
        copies name A, and A is on B's history.
        """
        self._write_copies("PLACEHOLDER")
        _git(self.repo, "init", "-q")
        first = self._commit("the commit the copies name")
        self._write_copies(first[:9])
        second = self._commit("the gate's push")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", second)

        # Guard: the fixture really is the shape the row claims -- a later
        # commit whose sha does not start with the claimed abbreviation.
        self.assertFalse(second.startswith(first[:9]),
                         "fixture is degenerate: B's sha starts with A's "
                         "abbreviation, so this row would pass vacuously")
        self.assertEqual(_git(self.repo, "rev-parse", "origin/main"), second)

        rc, out, err = self._run_strict()
        self.assertEqual(rc, 0, "the check went RED on the tree a push lands:"
                                "\nstdout:\n%s\nstderr:\n%s" % (out, err))
        self.assertIn("OK -- 4 copies agree", out)

    def test_green_when_origin_main_is_the_claimed_commit(self):
        """The equality case, kept as a control so the row above is not read
        as "the arm no longer checks anything".

        `origin/main` is set to the commit the copies NAME -- not to a later
        one.  The first draft of this row reassigned `first` to the second
        commit, which made it the ancestor case all over again (it failed
        against the equality test, so it was not a control at all).  This row
        is what pins that equality is still ACCEPTED: a wrong fix that demanded
        a STRICT ancestor -- which is what the arm's own docstring once read
        like -- goes RED here.
        """
        self._write_copies("PLACEHOLDER")
        _git(self.repo, "init", "-q")
        base = self._commit("the commit the copies name")
        self._write_copies(base[:9])
        tip = self._commit("the copies name it")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", base)

        # Guard: the fixture really is EQUALITY -- the claimed abbreviation
        # resolves to the very commit `origin/main` points at, and the tree
        # under test is a LATER commit, so the two cases cannot be confused.
        self.assertEqual(_git(self.repo, "rev-parse", base[:9]), base)
        self.assertEqual(_git(self.repo, "rev-parse", "origin/main"), base)
        self.assertNotEqual(tip, base)

        rc, out, err = self._run_strict()
        self.assertEqual(rc, 0, "the arm rejected the claimed commit when it IS "
                                "the live one:\nstdout:\n%s\nstderr:\n%s"
                                % (out, err))
        self.assertIn("OK -- 4 copies agree", out)

    def test_red_on_a_claimed_commit_that_was_never_pushed(self):
        """A sha this repository does not contain must stay a FAIL."""
        self._write_copies("PLACEHOLDER")
        _git(self.repo, "init", "-q")
        first = self._commit("the commit origin/main points at")
        self._write_copies(NEVER_PUSHED)
        self._commit("the copies name a sha that was never pushed")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", first)

        rc, out, err = self._run_strict()
        self.assertEqual(rc, 1, "stdout:\n%s\nstderr:\n%s" % (out, err))
        self.assertIn("no such commit", err)

    def test_red_on_a_claimed_commit_that_is_not_on_mains_history(self):
        """A real commit that is NOT an ancestor of `origin/main` must FAIL."""
        self._write_copies("PLACEHOLDER")
        _git(self.repo, "init", "-q")
        base = self._commit("the commit origin/main points at")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", base)
        _git(self.repo, "checkout", "-q", "-b", "side")
        self._write_copies("PLACEHOLDER")
        side = self._commit("a commit on a branch that was never merged")
        _git(self.repo, "checkout", "-q", "-")
        self._write_copies(side[:9])
        self._commit("the copies name the side commit")

        rc, out, err = self._run_strict()
        self.assertEqual(rc, 1, "stdout:\n%s\nstderr:\n%s" % (out, err))
        self.assertIn("NOT an ancestor", err)

    # -- the fail-closed path ---------------------------------------------

    def test_fails_closed_with_exit_2_and_its_message_when_a_region_is_gone(self):
        """A copy whose region cannot be found: exit 2, the documented message,
        and never a traceback.  The manifest is run-scoped, so this is the first
        thing the next run hits when it re-points it."""
        self._write_copies("PLACEHOLDER")
        _git(self.repo, "init", "-q")
        first = self._commit("the commit the copies name")
        self._write_copies(first[:9])
        first = self._commit("the copies name it")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", first)

        # The run tag moved: heartbeat.md's `## R44 (` heading is gone, so its
        # region no longer resolves.  The other four copies are untouched.
        with open(os.path.join(self.repo, "docs/ops/heartbeat.md"), "w",
                  encoding="utf-8") as handle:
            handle.write("## R45 (2027-01-01 → 2027-01-08)\n"
                         "nothing here carries the R44 anchors.\n")

        rc, out, err = self._run_strict()
        self.assertEqual(rc, 2, "the documented exit code for 'could not "
                                "measure' is 2, not %d.\nstdout:\n%s\n"
                                "stderr:\n%s" % (rc, out, err))
        self.assertIn("re-point this script's manifest", err)
        self.assertIn("docs/ops/heartbeat.md", err)
        self.assertNotIn("Traceback", err)
        self.assertNotIn("NameError", err)


class RunStateCopyPhaseTextTest(unittest.TestCase):
    """The gate phase's operator-facing text, which only a full cycle prints."""

    @staticmethod
    def _phase_block():
        text = CYCLE_SH.read_text()
        start = text.index("# ── RUN-STATE-COPY PHASE")
        rest = text[start:]
        end = rest.index("\n# ── ", 1)
        return rest[:end]

    def test_the_phase_reports_cannot_measure_separately_from_a_disagreement(self):
        """Exit 2 and exit 1 send an operator to different places.

        Reporting a cannot-measure failure as "the copies DISAGREE" is how an
        operator ends up hunting for a copy that was never measured.
        """
        block = self._phase_block()
        self.assertIn("could not MEASURE", block)
        self.assertRegex(block, r'-eq\s+2')

    def test_the_phase_message_names_the_origin_main_arm(self):
        """A failure of the `origin/main` arm is not a disagreement between
        copies, so the message has to say so or it misdiagnoses the failure."""
        block = self._phase_block()
        self.assertIn("origin/main's history", block)


if __name__ == "__main__":
    unittest.main()
