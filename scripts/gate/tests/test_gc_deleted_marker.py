"""#10343: the live-executable list must name the TRUE path of every live binary.

`readlink /proc/<pid>/exe` prints " (deleted)" when the inode it names has
been unlinked: the path it prints is NOT the path of any file any more.  A
path that GENUINELY ends in " (deleted)" is spelled EXACTLY the same way, and
the old `sed 's/ (deleted)$//'` stripped BOTH -- so the live list could name a
path no process is running.

MEASURED (a throwaway repo, DRY RUN -- `--apply` is never given here): a live
executable whose REAL name is "build (deleted)", sitting NEXT TO a build tree,
put "<wt>/build" into the live list -- which is the build DIRECTORY's path,
spelled by the strip -- and the guard compares for EQUALITY, so the build tree
was read as IN USE and was never reaped, although nothing ran from it.

THE INODE tells the two apart: the kernel only ever marks an inode that has
NO NAME (its directory entry is gone), so a file AT the marked path is a
DIFFERENT file, and the marker is the kernel's.  The suffix is REAL only when
the file at the marked path IS the inode that very process is running.

THE ROW IS A DISCRIMINATING BUNDLE, and every part of it is needed:

* `suffix` -- a live executable whose real name ends in " (deleted)".  Its
  build tree must be REAPED.  On the base it was KEPT (the strip named the
  build directory), so this part is RED on the base.
* `marker` -- a live executable whose file was UNLINKED, so the kernel's own
  marker is in the path.  Its build tree must be KEPT, because the marker is
  the kernel's and the true path is the one the binary was run from.  A fix
  that stops stripping the marker (the false positive the issue warns about)
  REAPS this tree: RED under that mutation.
* `race` -- the kernel's marker AND the marked path occupied by ANOTHER file
  (someone recreated "<name> (deleted)" after the unlink).  The build tree must
  be KEPT: the marked path exists, but it is not the running inode.  A fix that
  tests only EXISTENCE strips the marker wrongly and REAPS this tree: RED
  under that mutation.
* `newline` -- a worktree whose path carries a NEWLINE with a live process
  cwd'd in it.  It must be kept, with `in-use=1`.  This part is not about the
  marker: it pins the IN-USE needle's FIRST-LINE comparison, which a
  byte-exact needle breaks -- MEASURED by `rev-n111`: the byte-exact needle
  reaps a tree a live process is sitting in (`in-use=0`, rc 0, empty stderr).

The paths here are Python literals -- never built with a command substitution:
command substitution strips trailing newlines, so a path built that way
silently loses its byte.
"""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import time
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env

GC = SCRIPTS / "gc_scratch.sh"

# The name of the worktree whose path carries a NEWLINE.  The FIRST component
# names the tree, because a path with a newline is printed across two lines:
# the path's first line is on the row's first line and its second component
# is a line of its own.  Both halves are unique, so the row can be found.
NL_NAME = "nl-MARK\nIN-USE"


class DeletedMarkerTest(unittest.TestCase):
    """Three worktrees whose build tree is used differently, plus a newline one."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="gc-delmarker-")
        self.tmp = pathlib.Path(self._tmp.name).resolve()
        self.env = git_env(self.tmp)
        self.repo = Repo(self.tmp / "repo", self.env)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        self.procs = []
        # an empty, valid claims ledger INSIDE this test's own temp dir, so the
        # reaper can never read the operator's real ledger
        self.claims = self.tmp / "no-claims.tsv"
        self.claims.write_text("")
        self.suffix = self.add_wt("suffix")
        self.marker = self.add_wt("marker")
        self.race = self.add_wt("race")
        self.newline = self.add_wt(NL_NAME)

    def tearDown(self):
        for p in self.procs:
            p.kill()
            try:
                p.wait(timeout=10)
            except subprocess.TimeoutExpired:  # pragma: no cover
                p.kill()
        self._tmp.cleanup()

    # -- helpers ---------------------------------------------------------
    def add_wt(self, name):
        path = self.tmp / "wt" / name
        br = "wt-" + re.sub(r"\W", "_", name)
        self.repo.git("branch", "-f", br, "main")
        self.repo.git("worktree", "add", "-q", str(path), br)
        return path

    def backdate_index(self, wt, hours=5):
        """Make the worktree look IDLE: the ACTIVITY probe reads its INDEX."""
        gd = subprocess.run(["git", "-C", str(wt), "rev-parse", "--git-dir"],
                            env=self.env, capture_output=True, text=True).stdout.strip()
        idx = pathlib.Path(gd) / "index"
        self.assertTrue(idx.exists(), str(idx))
        t = time.time() - hours * 3600
        os.utime(idx, (t, t))

    def backdate_tree(self, root, hours=5):
        """Make a build tree look IDLE: the IDLE probe reads every mtime in it."""
        t = time.time() - hours * 3600
        for p in list(root.rglob("*")) + [root]:
            try:
                os.utime(p, (t, t))
            except OSError:  # pragma: no cover
                pass

    def make_build_tree(self, wt):
        """A CONFIGURED build tree (build_target needs CMakeCache.txt), old."""
        b = wt / "build"
        b.mkdir(parents=True, exist_ok=True)
        (b / "CMakeCache.txt").write_text("x\n")
        self.backdate_tree(b)
        return b

    def plant_exe(self, path):
        """Run the executable at `path` (a REAL file: readlink resolves a
        symlink, and the path the kernel reports must be the one the guard
        compares).  The process's cwd is the main checkout, so the worktree
        IN-USE guard does not fire for it -- only the BUILD guard can."""
        shutil.copy2("/bin/sleep", path)
        os.chmod(path, 0o755)
        self.procs.append(subprocess.Popen([str(path), "600"],
                                           cwd=str(self.repo.root),
                                           env=self.env))
        time.sleep(0.3)

    def plant_cwd(self, directory):
        """A live process whose CWD is `directory`."""
        self.procs.append(subprocess.Popen(["sleep", "600"], cwd=str(directory),
                                           env=self.env))
        time.sleep(0.3)

    def gc(self, *args):
        env = dict(self.env, BEZEL_GC_WT_IDLE_MIN="120")
        env.pop("BEZEL_STAGING_REF", None)
        env["BEZEL_STATUS_CLAIMS"] = str(self.claims)
        return subprocess.run(["bash", str(GC)] + list(args), cwd=str(self.repo.root),
                              env=env, capture_output=True, text=True)

    @staticmethod
    def counts(out):
        m = re.search(r"worktrees seen=(\d+) reaped=(\d+).*protected=(\d+) "
                      r"claimed=(\d+) in-use=(\d+) active=(\d+) wip=(\d+) "
                      r"untracked=(\d+) unmerged=(\d+) prunable=(\d+)", out)
        # NOT an `assert`: `python -O` removes those, and a proof that has to
        # fail must fail under EVERY interpreter
        if m is None:
            raise AssertionError("no worktree summary line in the reaper's output:\n" + out)
        keys = ("seen", "reaped", "protected", "claimed", "in_use", "active",
                "wip", "untracked", "unmerged", "prunable")
        return dict(zip(keys, (int(g) for g in m.groups())))

    @staticmethod
    def rows_naming(out, path):
        """Every row naming `path` -- matched on its FIRST LINE, because a path
        carrying a newline is printed across two lines."""
        head = str(path).split("\n")[0]
        return [l for l in out.splitlines()
                if l.startswith("[gc") and head in l]

    @staticmethod
    def build_verdict(out, wt):
        """'kept' when the reaper kept <wt>'s build tree because a live
        process runs from it, 'reaped' when it would delete it, None when it
        printed no row about it."""
        for line in out.splitlines():
            if line.startswith("[gc] KEEP build/") and str(wt) in line:
                return "kept"
            if line.startswith("[gc dry-run] would delete idle build/") and str(wt) in line:
                return "reaped"
        return None

    # -- the row ---------------------------------------------------------
    def test_the_live_exe_list_names_the_true_path_of_every_live_binary(self):
        """THE REGRESSION (#10343): the live list must name the TRUE path of
        every live executable, so the guard that reads it decides on the
        truth.

        The four verdicts below are a DISCRIMINATING BUNDLE: each of them is
        RED under one wrong fix, and no wrong fix can satisfy all four.
        """
        # 1. a REAL " (deleted)" name: the build tree is NOT in use
        self.make_build_tree(self.suffix)
        (self.suffix / "untracked.txt").write_text("u\n")
        self.plant_exe(self.suffix / "build (deleted)")
        # 2. the KERNEL's marker: the build tree IS in use
        (self.marker / "untracked.txt").write_text("u\n")
        exe = self.marker / "build"
        self.plant_exe(exe)
        exe.unlink()                      # the inode is unlinked: the kernel
        self.make_build_tree(self.marker)  # marks it, and a dir takes its place
        # 3. the kernel's marker AND the marked path taken by another file
        (self.race / "untracked.txt").write_text("u\n")
        exe = self.race / "build"
        self.plant_exe(exe)
        exe.unlink()
        (self.race / "build (deleted)").write_text("a different file\n")
        self.make_build_tree(self.race)
        # 4. a NEWLINE-carrying worktree with a live process inside it
        self.plant_cwd(self.newline)
        # every worktree must look IDLE: the ACTIVITY probe reads the index,
        # and `git worktree add` has just written it
        for w in (self.suffix, self.marker, self.race, self.newline):
            self.backdate_index(w)

        r = self.gc("--worktrees", "--idle-builds")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stderr, "", r.stdout)
        out = r.stdout

        v_suffix = self.build_verdict(out, self.suffix)
        v_marker = self.build_verdict(out, self.marker)
        v_race = self.build_verdict(out, self.race)
        # 1: the live executable is a SIBLING of the build tree, so nothing
        #    runs from the build tree: it must be reaped (the base kept it)
        self.assertEqual(v_suffix, "reaped", out)
        # 2 and 3: the kernel's marker is still stripped, so the build tree a
        #    live process was run from is kept
        self.assertEqual(v_marker, "kept", out)
        self.assertEqual(v_race, "kept", out)
        # 4: the IN-USE needle is compared by its FIRST LINE, so the newline
        #    worktree is kept and counted
        c = self.counts(out)
        self.assertEqual(c["in_use"], 1, out)
        nl_rows = self.rows_naming(out, self.newline)
        self.assertTrue(any("IN USE" in l for l in nl_rows), out)
        self.assertNotIn("would reap landed worktree", out)


if __name__ == "__main__":
    unittest.main()
