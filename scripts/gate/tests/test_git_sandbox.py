"""#11336: a self-test must not reach the CALLER's repository.

THE DEFECT.  `scripts/pick_presence_check.py`'s self-test made a throwaway
repository and then wrote its identity into it with `git config user.name`.
With `GIT_DIR` exported -- as git does for its own hooks, and as an operator's
shell may -- that command acts on the repository `GIT_DIR` names: the
CALLER's.  The same pattern was in `scripts/check_runbook_failwithout.py`
(`build_repo`), `scripts/check_review_contract_failwithout.py`
(`measure_shape`) and `scripts/review_base_leg.py` (`_seed_repo`), and
`scripts/check_lit_sources_not_ignored.py` seeded its repository and asked
`git check-ignore` about a repository the environment named.

WHAT THIS MEASURES.  For each of those scripts: a VICTIM repository with
its OWN identity, the hostile variable exported, the script's self-test run,
and then the victim read again.  The victim's configuration, its HEAD, its
tree and its index must be EXACTLY what they were before the self-test ran.

  * The victim's `user.name` and `user.email` must still be the victim's own.
    Without the repair they read the self-test's identity (`t` /
    `t@example.com`), because the self-test WROTE them there.
  * The victim's HEAD must still be its own commit.  Without the repair the
    self-test's commits land in the victim, because `git add`/`git commit`
    resolve the repository through `GIT_DIR` too.

The repair is `scripts/git_sandbox.py`: an environment with no `GIT_*`
variable in it, and an identity given PER COMMAND (`git -c user.name=...`),
so no configuration file is written anywhere.

The victim is read with a CLEAN environment on purpose: the question is
what the self-test left behind in the victim, not what the victim's own
repository says about itself.
"""
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
ROOT = SCRIPTS.parent
sys.path.insert(0, str(SCRIPTS))

from git_sandbox import clean_git_env, identity_args  # noqa: E402

# The scripts whose self-test runs git, and the hostile variables each of
# them must survive.  `GIT_DIR` names the victim's repository, `GIT_INDEX_FILE`
# names the victim's index, `GIT_WORK_TREE` names the victim's work tree.
SCRIPTS_UNDER_TEST = (
    "pick_presence_check.py",
    "check_runbook_failwithout.py",
    "check_review_contract_failwithout.py",
    "review_base_leg.py",
    "check_lit_sources_not_ignored.py",
)

HOSTILE_ENV = ("GIT_DIR", "GIT_INDEX_FILE", "GIT_WORK_TREE")


def _git(repo, *args, env=None):
    """Run git in `repo` with a CLEAN environment (no `GIT_*` variable)."""
    return subprocess.run(["git", "-C", str(repo)] + list(args),
                          capture_output=True, text=True, timeout=120,
                          env=env or clean_git_env())


def _snapshot(repo):
    """-> everything about `repo` a polluting self-test would change."""
    def out(*args):
        return _git(repo, *args).stdout.strip()

    files = []
    for dirpath, dirnames, filenames in os.walk(str(repo)):
        if ".git" in dirnames:
            dirnames.remove(".git")
        for name in sorted(filenames):
            files.append(os.path.relpath(os.path.join(dirpath, name), str(repo)))
    return {
        "user.name": out("config", "--get", "user.name"),
        "user.email": out("config", "--get", "user.email"),
        "head": out("rev-parse", "HEAD"),
        "tree": out("rev-parse", "HEAD^{tree}"),
        "index": out("ls-files"),
        "files": sorted(files),
    }


class GitSandboxTest(unittest.TestCase):
    """The helper, and the self-tests that must stay inside their own repo."""

    def test_clean_git_env_removes_every_git_variable(self):
        base = {"PATH": "/usr/bin", "GIT_DIR": "/victim/.git",
                "GIT_INDEX_FILE": "/victim/.git/index",
                "GIT_WORK_TREE": "/victim",
                "GIT_COMMON_DIR": "/victim/.git", "HOME": "/home/x"}
        env = clean_git_env(base=base)
        for key in env:
            self.assertFalse(key.startswith("GIT_"),
                             "%s survived clean_git_env" % key)
        self.assertEqual(env["PATH"], "/usr/bin")
        self.assertEqual(env["HOME"], "/home/x")

    def test_identity_args_are_scoped_to_one_command(self):
        args = identity_args("t", "t@example.com")
        self.assertEqual(args, ["-c", "user.name=t",
                                "-c", "user.email=t@example.com"])
        # The shape matters: `-c` is a GLOBAL option, so it has to precede
        # the subcommand.  A `git config` would write a file instead.
        self.assertNotIn("config", args)

    def _victim(self, root):
        """A repository with its OWN identity and one commit of its own."""
        victim = pathlib.Path(root) / "victim"
        victim.mkdir(parents=True)
        _git(victim, "init", "-q", "-b", "main")
        _git(victim, "config", "user.name", "victim")
        _git(victim, "config", "user.email", "victim@example.invalid")
        (victim / "own.txt").write_text("the victim's own file\n")
        _git(victim, "add", "-A")
        _git(victim, "-c", "user.name=victim",
             "-c", "user.email=victim@example.invalid",
             "commit", "-q", "-m", "the victim's own commit")
        return victim

    def test_self_tests_do_not_touch_the_callers_repository(self):
        for name in SCRIPTS_UNDER_TEST:
            for hostile in HOSTILE_ENV:
                with self.subTest(script=name, variable=hostile):
                    self._one_script_one_variable(name, hostile)

    def _one_script_one_variable(self, name, hostile):
        tmp = tempfile.mkdtemp(prefix="gitsbx-")
        self.addCleanup(_rmtree, tmp)
        victim = self._victim(tmp)
        before = _snapshot(victim)
        # The control: the victim reads as its own before the self-test runs,
        # so a later difference is the script's doing and not the setup's.
        self.assertEqual(before["user.name"], "victim")
        self.assertEqual(before["user.email"], "victim@example.invalid")
        self.assertNotEqual(before["head"], "")

        env = clean_git_env()
        env[hostile] = str(victim / ".git" if hostile != "GIT_WORK_TREE"
                           else victim)
        env["TMPDIR"] = tmp
        proc = subprocess.run([sys.executable, str(SCRIPTS / name),
                               "--self-test"],
                              cwd=str(ROOT), env=env, capture_output=True,
                              text=True, timeout=600)
        after = _snapshot(victim)
        self.assertEqual(
            proc.returncode, 0,
            "%s --self-test failed under %s:\n%s\n%s"
            % (name, hostile, proc.stdout[-2000:], proc.stderr[-2000:]))
        for key in ("user.name", "user.email", "head", "tree", "index", "files"):
            self.assertEqual(
                after[key], before[key],
                "%s --self-test changed the victim's %s under %s"
                % (name, key, hostile))


def _rmtree(path):
    import shutil
    shutil.rmtree(path, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
