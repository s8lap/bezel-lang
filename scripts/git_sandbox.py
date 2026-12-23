"""A git environment with no ambient `GIT_*` variable, and an identity that is
never written to any repository's configuration.

WHY THIS EXISTS (issue #11336).  Several self-tests make a throwaway
repository with `git init` and then call `git config user.name ...` in it,
with the AMBIENT environment inherited.  When `GIT_DIR` (or `GIT_WORK_TREE`,
or `GIT_INDEX_FILE`, or `GIT_COMMON_DIR`) is exported -- as git does for its
own hooks, and as an operator's shell may -- those commands act on the
CALLER's repository instead of the throwaway one: the caller's `user.name`
and `user.email` are overwritten, and the self-test's commits land in the
caller's history.  MEASURED on the four scripts named by the issue, with a
scratch repository as the victim:

    export GIT_DIR=<victim>/.git
    python3 scripts/pick_presence_check.py --self-test

The self-test printed OK, and the victim's configuration then read
`name = t`, `email = t@example.com` in place of its own.

THE TWO RULES THIS MODULE ENCODES.

  1. NO AMBIENT `GIT_*` VARIABLE REACHES A SELF-TEST'S GIT.
     `clean_git_env` returns an environment with EVERY `GIT_*` variable
     removed, so the repository, the index, the object store and the
     configuration a git command acts on can only be named on that command's
     own command line.  A variable that is REMOVED, not overridden: git
     reads `GIT_DIR` as a location, so an inert value would still point it
     somewhere.

  2. NO CONFIGURATION IS WRITTEN, EVER.
     `identity_args` gives a command its author with `-c user.name=... -c
     user.email=...`, which is scoped to that ONE command and leaves no
     trace in any repository.  So there is no configuration for a hostile
     `GIT_DIR` to redirect, and nothing to clean up afterwards.

  The two rules together make the defect unrepresentable: a self-test that
  runs git under `clean_git_env` cannot reach the caller's repository even
  if the caller's environment exports `GIT_DIR`.

USAGE.

    from git_sandbox import clean_git_env, identity_args

    env = clean_git_env()
    subprocess.run(["git", "-C", str(repo)] + identity_args("t", "t@example.com")
                   + ["commit", "-q", "-m", "x"], env=env, check=True)

  `identity_args` may be spliced into EVERY git command of a script, not
  only its commits: `git -c user.name=... rev-parse HEAD` is legal, and one
  uniform shape is easier to keep honest than a per-call special case.

  A script that is run as a PROGRAM (`python3 scripts/foo.py`) has its own
  directory on `sys.path`, so `import git_sandbox` works.  A script that is
  LOADED by path (`importlib.util.spec_from_file_location`) does not, so
  every caller here falls back to adding the directory itself.
"""
import os

__all__ = ["clean_git_env", "identity_args"]


def clean_git_env(extra=None, base=None):
    """-> an environment with NO `GIT_*` variable in it.

    `base` defaults to `os.environ`; the copy is made and every key that
    starts with `GIT_` is DELETED from it.  `extra` may only ADD, and is
    applied after the deletion, so a caller cannot re-introduce an inherited
    variable by accident -- but note that an `extra` that names a `GIT_*`
    variable is the caller's own choice and is honoured.

    Nothing else in the environment is touched: PATH, TMPDIR and the
    toolchain's own variables are what the caller had, so a self-test keeps
    running the way it was written to run.
    """
    env = dict(os.environ if base is None else base)
    for key in list(env):
        if key.startswith("GIT_"):
            del env[key]
    if extra:
        env.update(extra)
    return env


def identity_args(name, email):
    """-> the `-c` arguments that give ONE git command an author.

    `git -c user.name=<name> -c user.email=<email> <subcommand>` writes
    NOTHING: the two settings are scoped to that one invocation, so no
    repository -- not the throwaway one and not the caller's -- holds them
    afterwards.  That is the whole point: the identity a self-test needs is
    given per command instead of being written into a configuration file
    that a hostile `GIT_DIR` could redirect.
    """
    return ["-c", "user.name=%s" % name, "-c", "user.email=%s" % email]
