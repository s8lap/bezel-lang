"""scripts/gc_scratch.sh and scripts/reap_stale.sh do what the coordinator did by hand.

WHY (2026-11-05, measured). /mnt/fast was 89% full with 160 worktrees.
`gc_scratch.sh --worktrees` would reap ONE of them: a run banks onto a staging
branch, so nothing is "in origin/main" until the end-of-run gate. And
`reap_stale.sh` listed 36 stale processes, ~20 of them the idle PARENT shells of
test suites live lanes were still running, plus the coordinator's own live
waiter loops: `--kill` would have orphaned live work. The coordinator reaped by
hand (back a detached HEAD with keep/<name>-<sha8>, remove landed trees, delete
only build/ of dirty ones). These tests pin that behaviour:

  gc_scratch.sh  landed on staging by patch-id; a detached HEAD no ref contains
                 is backed by keep/ before removal; --idle-builds deletes only
                 build/ and keeps the WIP; --protect FILE is honoured; a
                 --protect path carrying a '#' or a trailing blank is
                 honoured VERBATIM, not truncated to a prefix that matches
                 nothing (fix #10346); untracked
                 files keep a tree; a live cwd is still honoured (a regression
                 guard: the old script already did that); a worktree a LIVE
                 lane claims is never reaped (fix #4668 — the claims ledger is
                 the liveness marker, not the git index's mtime); a nested
                 worktree inside the main checkout is not quarantined while a
                 live lane claims it (fix #10278); the lane build trees on the
                 fast disk are reaped, and a live lane's tree is kept
                 (fix #2919, on a synthetic root), even when the claim names
                 its worktree through a symlink (fix #10298) or the tree is
                 reached through a symlinked root (fix #10299); a claims ledger
                 that cannot be READ refuses every scope that depends on it
                 (fix #10302); a HEADERLESS claims ledger whose first record
                 carries an inserted TAB refuses the scope too (fix #10340 —
                 the row-shape guard took the expected field count from record
                 1, so it adapted to the corruption and the live lane's tree
                 was deleted behind a fabricated "1 live claim(s)").
  reap_stale.sh  an idle parent of a working child is exempt; a self-matching
                 `while pgrep -f X` waiter is STALE tier=W at any age; a process
                 cwd'd in a --protect path is exempt — including when that
                 path carries a '#' or ends in a blank (fix #10346); a process
                 cwd'd in a LOCKED worktree is exempt — including when that
                 worktree's path ends in a blank or a tab (fix #10355: the
                 locked list was read with the DEFAULT IFS, so the path's edge
                 blank was stripped while the cwd is read VERBATIM from
                 /proc, and the prefix test could never match) — or carries a
                 NEWLINE (fix #10364: the locked list was read LINE-ORIENTED
                 and git prints a worktree path RAW, so a path carrying a
                 newline spanned two lines and only the FIRST of them reached
                 the protected set, which cannot match the cwd).

Every repo is a throwaway; gc_scratch.sh only ever gets worktree scopes here,
the one --builds scope that is exercised points BEZEL_LANE_BUILD_ROOT at a
directory inside the test's own temp dir (never the real /mnt/fast/lane-builds,
and never with --apply against it), and the --root scope is exercised in a
DRY-RUN on a throwaway repo (never --apply: it would move the entry into the
machine-wide quarantine directory). reap_stale.sh runs as a DRY-RUN (it lists;
it never signals).
"""
import os
import pathlib
import shlex
import shutil
import signal
import subprocess
import tempfile
import time
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env

GC = SCRIPTS / "gc_scratch.sh"
REAP = SCRIPTS / "reap_stale.sh"


def _old(path, hours):
    t = time.time() - hours * 3600
    os.utime(path, (t, t))


class _GcBase(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="gc-reaper-")
        self.tmp = pathlib.Path(self._tmp.name).resolve()
        self.env = git_env(self.tmp)
        self.repo = Repo(self.tmp / "repo", self.env)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        self.procs = []

    def tearDown(self):
        for p in self.procs:
            p.kill(); p.wait()
        self._tmp.cleanup()

    def lane(self, name, rel, text):
        """A branch off main with one commit; returns its sha."""
        self.repo.git("switch", "-q", "-c", name, "main")
        sha = self.repo.change(rel, "lane %s\n" % name, text)
        self.repo.git("switch", "-q", "main")
        return sha

    def pick_onto(self, branch, sha, base="main"):
        """Cherry-pick `sha` onto `branch` (created from `base` if missing):
        a different sha with the same patch-id."""
        if self.repo.git("rev-parse", "-q", "--verify", branch, check=False).returncode:
            self.repo.git("branch", branch, base)
        self.repo.git("switch", "-q", branch)
        # a later committer date: same patch, guaranteed different sha
        env = dict(self.env, GIT_COMMITTER_DATE="@%d +0000" % (int(time.time()) + 3600))
        self.repo.git("cherry-pick", sha, env=env)
        self.repo.git("switch", "-q", "main")
        return self.repo.out("rev-parse", branch)

    def add_wt(self, name, ref, detach=False):
        path = self.tmp / "wt" / name
        args = ["worktree", "add", "-q"] + (["--detach"] if detach else []) + [str(path), ref]
        self.repo.git(*args)
        return path

    def gc(self, *args, idle_min="0", claims=None):
        env = dict(self.env, BEZEL_GC_WT_IDLE_MIN=idle_min)
        env.pop("BEZEL_STAGING_REF", None)
        # HERMETIC: point the claims ledger at a path inside this test's own
        # temp dir, so the reaper can never read the operator's real ledger
        # (/var/tmp/bezel-scratch/*/claims.tsv) and let a live lane's claim
        # decide a test's outcome. `claims` names the ledger to use instead.
        env["BEZEL_STATUS_CLAIMS"] = str(claims) if claims else str(self.tmp / "no-claims.tsv")
        return subprocess.run(["bash", str(GC)] + list(args), cwd=str(self.repo.root),
                              env=env, capture_output=True, text=True)

    def wt_paths(self):
        out = self.repo.out("worktree", "list", "--porcelain")
        return [l[len("worktree "):] for l in out.splitlines() if l.startswith("worktree ")]


class GcScratchTest(_GcBase):
    def test_landed_on_staging_by_patch_id_is_reaped(self):
        sha = self.lane("lane-a", "a.txt", "a\n")
        picked = self.pick_onto("staging", sha)
        self.assertNotEqual(sha, picked)  # picked = same patch, different commit
        wt = self.add_wt("lane-a", "lane-a")
        r = self.gc("--worktrees", "--staging-ref", "staging")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap landed worktree %s" % wt, r.stdout)
        self.assertIn("landed in staging by patch-id", r.stdout)
        self.assertIn("landed-staging=1", r.stdout)
        r = self.gc("--worktrees", "--staging-ref", "staging", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertFalse(wt.exists(), r.stdout)
        self.assertEqual(self.repo.out("rev-parse", "lane-a"), sha)  # branch kept

    def test_a_commit_not_on_staging_keeps_the_worktree(self):
        sha = self.lane("lane-b", "b.txt", "b\n")
        self.pick_onto("staging", sha)
        self.repo.git("switch", "-q", "lane-b")
        self.repo.change("b2.txt", "second, never picked\n")
        self.repo.git("switch", "-q", "main")
        wt = self.add_wt("lane-b", "lane-b")
        r = self.gc("--worktrees", "--staging-ref", "staging", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (unmerged", r.stdout)
        self.assertTrue(wt.exists())

    def test_landed_only_ignores_the_staging_env_default(self):
        # gate_and_push.sh's on-push GC must keep its origin/main-only meaning.
        sha = self.lane("lane-c", "c.txt", "c\n")
        self.pick_onto("staging", sha)
        wt = self.add_wt("lane-c", "lane-c")
        env = dict(self.env, BEZEL_GC_WT_IDLE_MIN="0", BEZEL_STAGING_REF="staging")
        r = subprocess.run(["bash", str(GC), "--landed-only"], cwd=str(self.repo.root),
                           env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("would reap", r.stdout)
        self.assertTrue(wt.exists())

    def test_detached_unreachable_head_is_backed_by_a_keep_branch(self):
        # A detached worktree at a commit no ref contains, landed in origin/main
        # by patch-id (cherry-picked there). Removing it must not lose the commit.
        sha = self.lane("tmp-d", "d.txt", "d\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("rev-d", sha, detach=True)
        self.repo.git("branch", "-D", "tmp-d")  # now nothing contains sha
        self.assertEqual(self.repo.out("for-each-ref", "--contains", sha), "")
        r = self.gc("--worktrees", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertFalse(wt.exists(), r.stdout)
        keep = "keep/rev-d-" + sha[:8]
        self.assertEqual(self.repo.out("rev-parse", "refs/heads/" + keep), sha, r.stdout)

    def test_idle_builds_deletes_only_build_and_keeps_the_wip(self):
        self.lane("lane-w", "w.txt", "w\n")
        wt = self.add_wt("lane-w", "lane-w")
        (wt / "w.txt").write_text("uncommitted edit\n")       # WIP (tracked)
        (wt / "build" / "obj").mkdir(parents=True)
        (wt / "build" / "CMakeCache.txt").write_text("# cache\n")
        (wt / "build" / "obj" / "x.o").write_text("o" * 4096)
        for p in [wt / "build" / "obj" / "x.o", wt / "build" / "obj", wt / "build" / "CMakeCache.txt",
                  wt / "build"]:
            _old(p, 5)
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        _old(gitdir / "index", 5)
        r = self.gc("--worktrees", "--idle-builds", "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (WIP", r.stdout)
        self.assertFalse((wt / "build").exists(), r.stdout)
        self.assertTrue(wt.exists())
        self.assertEqual((wt / "w.txt").read_text(), "uncommitted edit\n")
        self.assertIn("build-only=1", r.stdout)

    def test_idle_builds_spares_a_recently_written_build(self):
        self.lane("lane-r", "r.txt", "r\n")
        wt = self.add_wt("lane-r", "lane-r")
        (wt / "r.txt").write_text("wip\n")
        (wt / "build").mkdir()
        (wt / "build" / "CMakeCache.txt").write_text("# cache\n")  # fresh mtime
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        _old(gitdir / "index", 5)
        r = self.gc("--worktrees", "--idle-builds", "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue((wt / "build" / "CMakeCache.txt").exists(), r.stdout)

    def test_protect_file_is_honoured(self):
        sha = self.lane("lane-p", "p.txt", "p\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-p", "lane-p")
        pf = self.tmp / "protect.txt"
        pf.write_text("# live lanes\n%s\n" % wt)
        r = self.gc("--worktrees", "--protect", str(pf), "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("PROTECTED by --protect", r.stdout)
        self.assertTrue(wt.exists())
        r = self.gc("--worktrees", "--protect", str(self.tmp / "missing.txt"))
        self.assertEqual(r.returncode, 2, "a missing --protect file must not silently unprotect")

    def test_a_hash_in_a_protected_path_is_not_truncated(self):
        """THE REGRESSION (#10346): a `--protect` path carrying a '#' is not
        shortened to a prefix that matches nothing.

        The protect parser stripped everything from the FIRST '#' and trimmed
        the blanks, so a worktree whose path carries a '#' was NOT protected:
        the truncated entry matched no worktree, and --apply REAPED the tree
        the operator explicitly asked to spare — with an EMPTY stderr and exit
        0.  This family is quiet, and this was its worst version: the one
        thing that was protected was not.

        The tree is LANDED (its commit is in origin/main), so it is reapable,
        and its git index is AGED, so the "active within Nm" guard cannot keep
        it for an unrelated reason (which would make this row green on the
        base, i.e. pin nothing).
        """
        sha = self.lane("lane-hash", "h.txt", "h\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("with#hash", "lane-hash")
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        _old(gitdir / "index", 5)
        pf = self.tmp / "protect-hash.txt"
        pf.write_text("%s\n" % wt)
        r = self.gc("--worktrees", "--protect", str(pf), "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(wt.exists(),
                        "the path in the protect file carries a '#': the "
                        "operator's path must be protected verbatim, not "
                        "truncated to a prefix that matches nothing:\n"
                        + r.stdout + r.stderr)
        self.assertIn("PROTECTED by --protect", r.stdout)

    def test_live_cwd_in_a_subdirectory_is_honoured(self):
        # A REGRESSION GUARD, not a new behaviour: the pre-change script already
        # kept a worktree a live process is cwd'd in (top or beneath), and this
        # test passes on it too (measured). It pins that the reworked loop still
        # checks cwd BEFORE the landed check, on a tree that is otherwise
        # reapable. (git canonicalizes a symlinked `worktree add` path itself,
        # so a symlink adds nothing here.)
        sha = self.lane("lane-l", "l.txt", "l\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-l", "lane-l")
        (wt / "sub").mkdir()
        self.procs.append(subprocess.Popen(["sleep", "120"], cwd=str(wt / "sub")))
        time.sleep(0.2)
        r = self.gc("--worktrees", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("IN USE", r.stdout)
        self.assertTrue(wt.exists())

    def test_untracked_files_keep_a_landed_worktree(self):
        sha = self.lane("lane-u", "u.txt", "u\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-u", "lane-u")
        (wt / "new_test.cpp").write_text("// not yet added\n")
        r = self.gc("--worktrees", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (untracked files)", r.stdout)
        self.assertTrue((wt / "new_test.cpp").exists())

    def test_a_malformed_idle_window_reaps_no_worktree(self):
        """THE SAME SHAPE, in the worktree scope: BEZEL_GC_WT_IDLE_MIN is
        operator-supplied, and `find -newermt "-120x minutes"` cannot parse the
        date. The error was swallowed, the probe returned EMPTY, the "active
        within Nm" guard did not fire, and the reaper reaped an ACTIVE
        worktree — one whose git index had just been touched. Now the value is
        validated and the scope is REFUSED."""
        sha = self.lane("lane-i", "i.txt", "i\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-i", "lane-i")
        self.repo.git("-C", str(wt), "status", "--porcelain")  # the index is touched NOW
        r = self.gc("--worktrees", "--apply", idle_min="120x")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(wt.exists(),
                        "an ACTIVE worktree must never be reaped:\n" + r.stdout + r.stderr)
        self.assertIn("REFUSING to reap worktrees", r.stderr)
        self.assertIn("BEZEL_GC_WT_IDLE_MIN='120x'", r.stderr)
        self.assertIn("worktrees REFUSED", r.stdout)

    def test_the_idle_window_zero_is_still_legal(self):
        """0 is the DOCUMENTED "disable the check" for BEZEL_GC_WT_IDLE_MIN and
        it stays legal — unlike 0 for the shard-log retention, where it would
        make every kept log read as stale. This row is a CONTROL against the
        validation being over-broad: it passes on the base too, and it must
        keep passing."""
        sha = self.lane("lane-z", "z.txt", "z\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-z", "lane-z")
        r = self.gc("--worktrees", "--apply", idle_min="0")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("REFUSED", r.stdout)
        self.assertNotIn("REFUSING", r.stderr)
        self.assertFalse(wt.exists(), r.stdout)   # 0 disables the idle check

    def _backdate_index(self, wt, hours=5):
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        _old(gitdir / "index", hours)

    def _old_build(self, root):
        (root / "obj").mkdir(parents=True)
        (root / "CMakeCache.txt").write_text("# cache\n")
        (root / "obj" / "x.o").write_text("o" * 4096)
        for q in [root / "obj" / "x.o", root / "obj", root / "CMakeCache.txt", root]:
            _old(q, 5)

    def test_a_commit_only_in_the_head_reflog_gets_a_keep_branch(self):
        # r39-rev-reaper G2: a detached lane commits Y, then switches back to
        # main. HEAD is landed, but Y lives only in the per-worktree HEAD reflog,
        # which `worktree remove` deletes with the tree.
        wt = self.add_wt("rev-g2", "main", detach=True)
        (wt / "g2.txt").write_text("only in the reflog\n")
        self.repo.git("-C", str(wt), "add", "g2.txt")
        self.repo.git("-C", str(wt), "commit", "-q", "-m", "g2")
        y = self.repo.out("-C", str(wt), "rev-parse", "HEAD")
        self.repo.git("-C", str(wt), "switch", "-q", "--detach", "main")
        self.assertEqual(self.repo.out("for-each-ref", "--contains", y), "")
        r = self.gc("--worktrees", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(self.repo.out("rev-parse", "-q", "--verify", "refs/heads/keep/rev-g2-" + y[:8]),
                         y, r.stdout)
        self.assertIn("back reflog-only commit", r.stdout)

    def test_idle_builds_spares_a_build_a_live_process_runs_from(self):
        # r39-rev-reaper IB1: a test binary running out of build/ from another cwd.
        self.lane("lane-x", "x.txt", "x\n")
        wt = self.add_wt("lane-x", "lane-x")
        (wt / "x.txt").write_text("wip\n")
        self._old_build(wt / "build")
        exe = wt / "build" / "obj" / "fake_tests"
        exe.write_bytes(pathlib.Path("/usr/bin/sleep").read_bytes())
        exe.chmod(0o755)
        _old(exe, 5); _old(wt / "build" / "obj", 5)
        self.procs.append(subprocess.Popen([str(exe), "120"], cwd=str(self.tmp)))
        time.sleep(0.3)
        self._backdate_index(wt)
        r = self.gc("--worktrees", "--idle-builds", "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue((wt / "build" / "CMakeCache.txt").exists(), r.stdout)
        self.assertIn("a live process runs from or is cwd'd in it", r.stdout)

    def test_idle_builds_never_follows_a_symlinked_build(self):
        # r39-rev-reaper IB2: a symlinked build/ with no backref may be SHARED.
        self.lane("lane-y", "y.txt", "y\n")
        wt = self.add_wt("lane-y", "lane-y")
        (wt / "y.txt").write_text("wip\n")
        shared = self.tmp / "shared-build"
        self._old_build(shared)
        (wt / "build").symlink_to(shared)
        self._backdate_index(wt)
        r = self.gc("--worktrees", "--idle-builds", "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue((shared / "CMakeCache.txt").exists(), r.stdout)
        self.assertTrue((wt / "build").is_symlink())

    def test_a_failing_git_status_keeps_the_worktree(self):
        # r39-rev-reaper G3: a corrupt index makes `git status` fail; that must
        # not read as "clean".
        sha = self.lane("lane-z", "z.txt", "z\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-z", "lane-z")
        (wt / "z.txt").write_text("tracked edit\n")
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        (gitdir / "index").write_bytes(b"DIRC garbage, not an index")
        r = self.gc("--worktrees", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue((wt / "z.txt").exists(), r.stdout)
        self.assertEqual((wt / "z.txt").read_text(), "tracked edit\n")

    def test_summary_line_counts(self):
        sha = self.lane("lane-s", "s.txt", "s\n")
        self.pick_onto("staging", sha)
        self.add_wt("lane-s", "lane-s")
        r = self.gc("--worktrees", "--staging-ref", "staging")
        self.assertIn("[gc] summary (dry-run): worktrees seen=2 reaped=1", r.stdout)
        self.assertIn("[gc] summary (dry-run): reclaim would be ", r.stdout)

    def test_a_backslash_in_the_worktree_path_keeps_a_tree_a_live_process_is_cwd_in(self):
        """THE REGRESSION (#10337): the IN-USE guard handed its needle to awk
        through `-v`, which PROCESSES ESCAPE SEQUENCES — so a worktree path
        containing a backslash was REWRITTEN before the comparison, the guard
        MISSED, and `--apply` deleted a tree a live process was sitting in.

        MEASURED on the pre-fix script: `reap landed worktree …/lane-a\\tb`,
        `reaped=1 … in-use=0`, an EMPTY stderr, rc 0, and the process's cwd
        reading `(deleted)` afterwards. The tree needs no corrupt ledger at all
        — a legitimate path is enough — so none of the ledger guards
        (#10302/#10313/#10318/#10330) can see it.

        The needle now reaches awk through ENVIRON, which carries the bytes
        exactly. Exercised on the --apply arm with an AGED index: a dry-run-only
        row has missed this class three times."""
        sha = self.lane("lane-a", "a.txt", "a\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt("lane-a\\tb", "lane-a")      # a literal backslash + t
        self._backdate_index(wt, 24)
        self.procs.append(subprocess.Popen(["sleep", "120"], cwd=str(wt)))
        time.sleep(0.3)
        r = self.gc("--worktrees", "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("IN USE", r.stdout)
        self.assertIn("in-use=1", r.stdout)
        self.assertTrue(wt.exists(),
                        "a tree a live process is cwd'd in must survive a backslash "
                        "in its own path:\n" + r.stdout)

    def test_a_backslash_in_the_worktree_path_keeps_a_build_a_live_process_runs_from(self):
        """The SAME defect on the `build/` in-use guard (fix #10337): its needle
        is `canon "$t"` — the whole build path — so a backslash anywhere in the
        worktree path rewrote it and the guard missed. The worktree itself is
        kept by the WIP guard, so this row isolates the build/ guard: only
        build/ may be deleted, and it must NOT be while a process runs from it."""
        self.lane("lane-x", "x.txt", "x\n")
        wt = self.add_wt("lane-x\\tb", "lane-x")
        (wt / "x.txt").write_text("wip\n")            # keeps the worktree itself
        self._old_build(wt / "build")
        exe = wt / "build" / "obj" / "fake_tests"
        exe.write_bytes(pathlib.Path("/usr/bin/sleep").read_bytes())
        exe.chmod(0o755)
        _old(exe, 5); _old(wt / "build" / "obj", 5)
        self.procs.append(subprocess.Popen([str(exe), "120"], cwd=str(self.tmp)))
        time.sleep(0.3)
        self._backdate_index(wt)
        r = self.gc("--worktrees", "--idle-builds", "--apply", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue((wt / "build" / "CMakeCache.txt").exists(), r.stdout)
        self.assertIn("a live process runs from or is cwd'd in it", r.stdout)


class GcMainPathTest(unittest.TestCase):
    """fix #10345: the MAIN checkout, when the REPOSITORY path has a SPACE.

    `scripts/gc_scratch.sh` derives MAIN — the path of the MAIN worktree, the
    one the PROTECTED set is built around — with

        MAIN="$(git -C "$MAIN" rev-parse --path-format=absolute --git-common-dir \\
                 | xargs dirname 2>/dev/null || echo "$MAIN")"

    `xargs` splits its input on WHITESPACE, so a repository path containing a
    space arrived at `dirname` as TWO operands, and GNU dirname (which takes
    several) printed TWO lines: MAIN became a two-line string. TWO guards then
    failed OPEN:

      * P_MAIN is compared against every worktree's canonical path, so the MAIN
        checkout stopped being PROTECTED — and --idle-builds deletes a KEPT
        worktree's build/, so --apply deleted the MAIN checkout's warm build
        tree;
      * the canonical ASan build tree is named `build-asan-<cksum of MAIN>`, so
        the corrupted MAIN named a DIFFERENT tree and --builds --apply deleted
        this repo's OWN canonical tree.

    MEASURED on the pre-fix script: stderr EMPTY, rc 0, `build/` GONE.

    The row runs the reaper from a LINKED worktree, so CUR != MAIN: the
    PROTECTED set has to name the MAIN checkout by its own path, and the
    fallback (CUR) cannot stand in for it. The --apply arm, with an AGED build
    tree and an AGED index — a dry-run-only row has missed this class four
    times.
    """

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="gc-mainpath-")
        self.tmp = pathlib.Path(self._tmp.name).resolve()
        self.env = git_env(self.tmp)
        # THE SPACE: the repository's own path carries one.
        self.repo = Repo(self.tmp / "my repo", self.env)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        # A LINKED worktree, and the point the reaper is invoked from.
        self.wt = self.tmp / "wt" / "lane-a"
        self.repo.git("worktree", "add", "-q", "--detach", str(self.wt))
        self.procs = []

    def tearDown(self):
        for p in self.procs:
            p.kill(); p.wait()
        self._tmp.cleanup()

    def gc(self, *args, idle_min="120"):
        env = dict(self.env, BEZEL_GC_WT_IDLE_MIN=idle_min)
        env.pop("BEZEL_STAGING_REF", None)
        # HERMETIC: the reaper must never read the operator's real ledger.
        env["BEZEL_STATUS_CLAIMS"] = str(self.tmp / "no-claims.tsv")
        return subprocess.run(["bash", str(GC)] + list(args), cwd=str(self.wt),
                              env=env, capture_output=True, text=True)

    def test_a_space_in_the_repository_path_keeps_the_main_checkout_protected(self):
        """THE REGRESSION (#10345): the MAIN checkout's build/ survives.

        The MAIN checkout is PROTECTED by construction — P_MAIN is compared
        against every worktree's canonical path and an equal path is skipped
        before ANY other guard runs. With a space in the repository path, MAIN
        was a two-line string, P_MAIN matched nothing, and --idle-builds
        --apply deleted the MAIN checkout's warm build tree.

        The checkout carries one UNTRACKED file, so the WIP guard KEEPS the
        checkout and --idle-builds drops its build/ — the exact path the
        PROTECTED check exists to close. The build tree and the git index are
        both AGED, so the "active within Nm" guard does not keep it for an
        unrelated reason (which would make this row green on the base, i.e. pin
        nothing).
        """
        build = self.repo.root / "build"
        build.mkdir()
        (build / "CMakeCache.txt").write_text("# cache\n")
        (self.repo.root / "untracked.txt").write_text("scratch\n")
        for q in [build / "CMakeCache.txt", build]:
            _old(q, 5)
        gitdir = pathlib.Path(self.repo.out("-C", str(self.repo.root),
                                            "rev-parse", "--absolute-git-dir"))
        _old(gitdir / "index", 5)
        r = self.gc("--worktrees", "--idle-builds", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("delete idle build/", r.stdout)
        self.assertTrue((build / "CMakeCache.txt").exists(),
                        "the MAIN checkout is PROTECTED: a space in the "
                        "repository path must not make the reaper delete its "
                        "build/:\n" + r.stdout)
        self.assertIn("protected=2", r.stdout)


class GcShardLogsTest(_GcBase):
    """fix #3678: the KEPT per-shard log root is reaped — and a log a live gate
    is still writing is never deleted.

    tests/run_parallel.sh's _rp_keep trap (fix #3010) moves a non-clean run's
    per-shard logdir to ${BEZEL_SHARD_LOG_KEEP:-/var/tmp/bezel-scratch/shard-
    logs}/<YYYYmmdd-HHMMSS>-rc<N> so the evidence survives the run, and
    NOTHING reaped that root: measured 2026-09-03, 249 kept runs, 217 of them
    carrying a [ FAIL ]. The root is a MACHINE-WIDE path, so every test here
    points BEZEL_SHARD_LOG_KEEP at its own temp dir; the real one is never
    touched.
    """

    def kept(self):
        return self.tmp / "shard-logs"

    def make_run(self, name, *, age_days=20, log_written_now=False):
        """A kept run in the shape run_parallel writes: <stamp>-rc<N> holding a
        shard log. age_days backdates the dir AND the log; log_written_now
        backdates only the dir — the log is being written RIGHT NOW, which is
        what a live gate's kept logdir looks like."""
        d = self.kept() / name
        d.mkdir(parents=True)
        log = d / "shard.codegen.0.log"
        log.write_text("[ RUN  ] a.b\n[ FAIL ] a.b (11 ms)\n")
        _old(log, age_days * 24)
        _old(d, age_days * 24)
        if log_written_now:
            os.utime(log, None)
        return d

    def gc_sl(self, *args, age_days=None):
        env = dict(self.env, BEZEL_SHARD_LOG_KEEP=str(self.kept()))
        env.pop("BEZEL_STAGING_REF", None)
        env.pop("BEZEL_GC_SHARD_LOG_AGE_DAYS", None)
        if age_days is not None:
            env["BEZEL_GC_SHARD_LOG_AGE_DAYS"] = age_days
        return subprocess.run(["bash", str(GC)] + list(args),
                              cwd=str(self.repo.root), env=env,
                              capture_output=True, text=True)

    def make_run_with_unreadable_subdir(self, name):
        """A kept run whose only FRESH evidence sits in a subdirectory the
        reaper is not allowed to read (mode 000). The dir, the subdir and the
        readable log are all OLD; only the log INSIDE the unreadable subdir is
        fresh — so the retention probe cannot see it, and the probe FAILS.

        Returns (dir, readable_log, fresh_log_inside_the_unreadable_subdir)."""
        d = self.kept() / name
        sub = d / "sub"
        sub.mkdir(parents=True)
        log = d / "shard.codegen.0.log"
        log.write_text("[ RUN  ] a.b\n[ FAIL ] a.b (11 ms)\n")
        fresh = sub / "shard.codegen.1.log"
        fresh.write_text("[ RUN  ] a.b\n[ FAIL ] a.b (11 ms)\n")
        _old(log, 20 * 24)
        _old(d, 20 * 24)
        _old(sub, 20 * 24)   # the SUBDIR is old too: only the log inside it is fresh
        os.chmod(sub, 0o000)
        return d, log, fresh

    def test_an_unreadable_subdirectory_keeps_the_kept_run(self):
        """fix #10285: `find`'s EXIT STATUS is evidence.

        A `find` that cannot descend into a directory prints NOTHING and exits
        NON-ZERO, which its output alone cannot tell from "nothing fresh". The
        retention guard read the empty output as "nothing fresh" and REAPED a
        kept run whose only fresh evidence was in the part it was not allowed
        to read: rm -rf deleted the run's READABLE logs, left the dir
        half-deleted, and the summary said "reaped=1 kept=0". A failed probe
        is KEEP."""
        if os.geteuid() == 0:
            self.skipTest("root can read a mode-000 directory: this row needs an unreadable one")
        d, log, fresh = self.make_run_with_unreadable_subdir("20260101-000000-rc1")
        try:
            r = self.gc_sl("--shard-logs", "--apply")
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("shard-logs reaped=0", r.stdout)
            self.assertIn("the retention probe FAILED", r.stdout)
            self.assertTrue(d.exists(),
                            "a kept run whose probe FAILED must not be reaped:\n" + r.stdout)
            self.assertTrue(log.exists(),
                            "the kept run's READABLE log must survive:\n" + r.stdout)
        finally:
            os.chmod(d / "sub", 0o755)
        # the fresh log inside the unreadable subdir: whether it is THERE is
        # exactly what the reaper could not establish, and it can only be
        # checked once the directory is readable again.
        self.assertTrue(fresh.exists(),
                        "the fresh log inside the unreadable subdir must survive:\n" + r.stdout)
        # and the CONTROL, in the same root: a genuinely old kept run is still
        # reaped. The fix must not turn every stale dir into a keeper.
        old = self.make_run("20260809-011922-rc1")
        r = self.gc_sl("--shard-logs", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertFalse(old.exists(),
                         "a genuinely old kept run must still be reaped:\n" + r.stdout)

    def test_an_old_kept_run_is_reaped(self):
        """THE REGRESSION: the kept root grew without bound because nothing
        reaped it. A kept run nothing has written to for longer than the
        retention window is reaped — dry-run first (it deletes nothing), then
        --apply."""
        d = self.make_run("20260809-011922-rc1")
        r = self.gc_sl("--shard-logs")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap kept shard-log dir", r.stdout)
        self.assertTrue(d.exists(), "a dry-run must not delete anything")
        r = self.gc_sl("--shard-logs", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("reap kept shard-log dir", r.stdout)
        self.assertIn("shard-logs reaped=1", r.stdout)
        self.assertFalse(d.exists(), r.stdout)

    def test_the_guards_keep_every_log_a_gate_may_still_need(self):
        """THE GUARDS (one boundary control): a log written RIGHT NOW, a kept
        run a live process is sitting in, a run inside the retention window, a
        directory that is not a kept run, and a symlink are ALL kept. An
        over-broad reaper would delete the evidence of a gate that is still
        running — or still reading its own logs."""
        live = self.make_run("20260810-101010-rc1", log_written_now=True)
        held = self.make_run("20260812-121212-rc1")
        self.procs.append(subprocess.Popen(["sleep", "120"], cwd=str(held)))
        time.sleep(0.3)
        fresh = self.make_run("20261203-163555-rc1", age_days=1)
        foreign = self.kept() / "not-a-kept-run"
        foreign.mkdir(parents=True)
        (foreign / "shard.codegen.0.log").write_text("x\n")
        _old(foreign, 20 * 24)
        target = self.tmp / "somewhere-else"
        target.mkdir()
        _old(target, 20 * 24)
        link = self.kept() / "20260811-111111-rc1"
        link.symlink_to(target)
        r = self.gc_sl("--shard-logs", "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(live.exists(),
                        "a log written now must never be deleted:\n" + r.stdout)
        self.assertTrue(held.exists(),
                        "a kept run a live process sits in must be kept:\n" + r.stdout)
        self.assertTrue(fresh.exists(), r.stdout)
        self.assertTrue(foreign.exists(),
                        "a directory that is not a kept run must be kept:\n" + r.stdout)
        self.assertTrue(link.is_symlink(), r.stdout)
        self.assertTrue(target.exists(),
                        "a symlink's target must never be followed:\n" + r.stdout)
        self.assertIn("written within 14d", r.stdout)
        self.assertIn("refusing to guess", r.stdout)
        self.assertIn("never followed", r.stdout)
        self.assertIn("shard-logs reaped=0", r.stdout)

    def test_a_malformed_retention_reaps_nothing(self):
        """THE DEFECT: the retention guard FAILED OPEN on a malformed
        BEZEL_GC_SHARD_LOG_AGE_DAYS. `find -newermt "-14d days"` cannot parse
        the date, the error was swallowed by 2>/dev/null, the probe returned
        EMPTY, and the "written within Nd" guard did not fire — so the reaper
        DELETED a kept dir whose log had been written seconds earlier. fix
        #3678's own promise ("a log a live gate is still writing is never
        deleted") was FALSE on that path. Now the value is validated: a
        malformed one is REFUSED, the scope reaps NOTHING, and it says why.
        A GENUINELY STALE dir survives too — a window that cannot be read
        judges nothing, so nothing is reaped."""
        fresh = self.make_run("20261204-101010-rc1", log_written_now=True)
        stale = self.make_run("20260101-020202-rc1", age_days=30)
        r = self.gc_sl("--shard-logs", "--apply", age_days="14d")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(fresh.exists(),
                        "a log written now must survive a malformed window:\n"
                        + r.stdout + r.stderr)
        self.assertTrue(stale.exists(),
                        "a malformed window judges nothing, so nothing is reaped:\n"
                        + r.stdout + r.stderr)
        self.assertIn("REFUSING to reap shard-logs", r.stderr)
        self.assertIn("BEZEL_GC_SHARD_LOG_AGE_DAYS='14d'", r.stderr)
        self.assertIn("shard-logs REFUSED", r.stdout)
        self.assertIn("reaped=0", r.stdout)

    def test_a_zero_or_signed_retention_is_refused(self):
        """Neither 0 nor a sign is a retention window. Measured 2026-12-04:
        `find -newermt "-0 days"` matches NOTHING, so every kept log reads as
        stale and one written seconds earlier is deleted; and a sign is
        accepted by BOTH `date -d` and `find -newermt` (it is a valid future
        date), so the rejection has to be a REGEX and not the date parser.
        (0 stays LEGAL for BEZEL_GC_WT_IDLE_MIN, whose documented "disable the
        check" meaning survives it — see the worktree rows.)"""
        for i, bad in enumerate(("0", "-5", "+5", "14d", "abc", "14 ")):
            with self.subTest(value=bad):
                fresh = self.make_run("20261205-1010%02d-rc1" % i,
                                      log_written_now=True)
                r = self.gc_sl("--shard-logs", "--apply", age_days=bad)
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
                self.assertTrue(fresh.exists(),
                                "value %r deleted a log written now:\n" % bad
                                + r.stdout + r.stderr)
                self.assertIn("shard-logs REFUSED", r.stdout)
                self.assertIn("is not a bare positive integer of days", r.stderr)

    def test_a_fresh_log_survives_every_retention_value(self):
        """THE PROMISE, as a matrix: whatever the operator sets, a log a live
        gate is still writing is NEVER deleted. The default and any sane
        window keep it because it is inside the window; a malformed, zero or
        signed value keeps it because the scope refuses to judge anything."""
        values = (None, "14", "1", "365", "14d", "0", "-5", "abc")
        for i, value in enumerate(values):
            with self.subTest(value=value):
                fresh = self.make_run("20261206-1010%02d-rc1" % i,
                                      log_written_now=True)
                r = self.gc_sl("--shard-logs", "--apply", age_days=value)
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
                self.assertTrue(fresh.exists(),
                                "value %r deleted a live log:\n" % (value,)
                                + r.stdout + r.stderr)

    def test_a_backslash_in_the_shard_log_root_keeps_a_run_a_live_process_sits_in(self):
        """THE REGRESSION (#10337) on the shard-log in-use guard (3): its needle
        is `canon "$d"` — the WHOLE path — so a backslash anywhere in the kept
        root (`BEZEL_SHARD_LOG_KEEP`) was escape-processed by `awk -v` and the
        guard missed. The run name itself must keep run_parallel's shape, so
        the backslash can only be in the root, which is exactly what the needle
        spans. The run is old enough to be reaped on every other ground."""
        root = self.tmp / "shard\\tlogs"
        root.mkdir()
        d = root / "20260809-011922-rc1"
        d.mkdir()
        log = d / "shard.codegen.0.log"
        log.write_text("[ RUN  ] a.b\n[ FAIL ] a.b (11 ms)\n")
        _old(log, 20 * 24)
        _old(d, 20 * 24)
        self.procs.append(subprocess.Popen(["sleep", "120"], cwd=str(d)))
        time.sleep(0.3)
        env = dict(self.env, BEZEL_SHARD_LOG_KEEP=str(root))
        env.pop("BEZEL_STAGING_REF", None)
        env.pop("BEZEL_GC_SHARD_LOG_AGE_DAYS", None)
        env["BEZEL_STATUS_CLAIMS"] = str(self.tmp / "no-claims.tsv")
        r = subprocess.run(["bash", str(GC), "--shard-logs", "--apply"],
                           cwd=str(self.repo.root), env=env,
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("a live process runs from or is cwd'd in it", r.stdout)
        self.assertTrue(d.exists(),
                        "a kept run a live process sits in must survive a backslash "
                        "in the shard-log root:\n" + r.stdout)


class GcLiveClaimTest(_GcBase):
    """fix #4668: a worktree a LIVE lane claims is never reaped.

    MEASURED (2026-10-07): a lane's worktree was reaped mid-run. Both liveness
    guards had lapsed: no process was cwd'd inside the tree at that instant
    (a lane sits between tool calls), and the git index's mtime — the guard
    that says "active" — had not moved for hours, because the lane was doing
    READ-ONLY ANALYSIS and made no git call at all. "No git call in 2 h" and
    "working" are indistinguishable to a timer.

    The dispatcher KNOWS which worktrees are in use: the claims ledger says
    so. The reaper now reads the ledger's live rows instead of guessing.
    """

    def claim_file(self, rows):
        p = self.tmp / "claims.tsv"
        p.write_text("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n" + "".join(rows))
        return p

    def row(self, wt, status):
        return ("1234\tr44-x\tr44-x\t%s\tscripts/gc_scratch.sh\t2026-12-04T20:54:05+13:00\t%s\n"
                % (wt, status))

    def landed_wt(self, name="lane-a"):
        """The #4668 shape: a clean worktree whose branch is landed in
        origin/main by patch-id, with its git index aged past the idle
        threshold, so neither of the two old liveness guards can fire."""
        sha = self.lane(name, "a.txt", "a\n")
        picked = self.pick_onto("main", sha)
        self.assertNotEqual(sha, picked)  # picked = same patch, different commit
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt(name, name)
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        old = time.time() - 86400
        os.utime(gitdir / "index", (old, old))
        return wt

    def test_a_live_lane_claim_keeps_a_landed_worktree(self):
        wt = self.landed_wt()
        c = self.claim_file([self.row(wt, "live:producing")])
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (a LIVE lane claims it): %s" % wt, r.stdout)
        self.assertNotIn("would reap landed worktree %s" % wt, r.stdout)
        # --apply must not remove it either
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(wt.exists(), r.stdout)
        self.assertIn("claimed=1", r.stdout)

    def test_a_live_row_after_a_done_row_keeps_the_worktree(self):
        # LAST ROW WINS per key (lane, issue): the claim is live again.
        wt = self.landed_wt()
        c = self.claim_file([self.row(wt, "done"), self.row(wt, "live:reviewing")])
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (a LIVE lane claims it): %s" % wt, r.stdout)

    def test_a_done_row_does_not_keep_a_landed_worktree(self):
        # The other side of the guard: a finished lane's claim must not keep a
        # tree alive forever, or the reaper stops reaping anything.
        wt = self.landed_wt()
        c = self.claim_file([self.row(wt, "done")])
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap landed worktree %s" % wt, r.stdout)

    def test_a_live_row_after_a_done_row_for_the_same_issue_does_not_keep_it(self):
        # LAST ROW WINS: a `live` row superseded by a `done` row under the SAME
        # (lane, issue) key is NOT live. Grepping the ledger for "live" would
        # resurrect every lane that ever ran.
        wt = self.landed_wt()
        c = self.claim_file([self.row(wt, "live:producing"), self.row(wt, "done")])
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap landed worktree %s" % wt, r.stdout)

    def test_a_live_claim_does_not_keep_a_worktree_it_does_not_name(self):
        # A claim on "wt" must not protect "wt2": the guard compares whole
        # paths, it does not match prefixes.
        wt = self.landed_wt("lane-a")
        other = self.tmp / "wt" / "lane-a2"
        self.assertFalse(other.exists())
        c = self.claim_file([self.row(other, "live:producing")])
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap landed worktree %s" % wt, r.stdout)


class GcRootScopeTest(_GcBase):
    """fix #10278: the --root scope consults the claims ledger.

    A git WORKTREE created inside the main checkout is an untracked directory
    to `git status`, so the root scope's EPHEMERAL-BY-NAME pattern
    (`scratch_*`, `probe*`, `tmp_*`, ...) matches it and the quarantine MOVES
    it — while a live lane is working in it. The scope never consulted the
    claims ledger, so no live-claim evidence could save the tree.

    The scope is exercised in a DRY-RUN only: `--apply` would move the entry
    into the machine-wide quarantine directory
    (/var/tmp/bezel-scratch/root-quarantine/<ts>), and the scope's self-purge
    step reads that directory. A dry-run writes nothing and moves nothing.
    """

    def nested_wt(self, name="scratch_nested"):
        """A worktree nested INSIDE the main checkout, aged past the root
        scope's 48 h window — the shape the scope quarantines."""
        path = self.repo.root / name
        self.repo.git("worktree", "add", "-q", "-b", name, str(path), "main")
        _old(path, 5 * 24)
        return path

    def claim_file(self, rows):
        p = self.tmp / "claims.tsv"
        p.write_text("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n" + "".join(rows))
        return p

    def row(self, wt, status):
        return ("1234\tr44-x\tr44-x\t%s\tscripts/gc_scratch.sh\t2026-12-05T00:06:20+13:00\t%s\n"
                % (wt, status))

    def gc_root(self, *args, claims=None):
        env = dict(self.env)
        env.pop("BEZEL_STAGING_REF", None)
        env["BEZEL_STATUS_CLAIMS"] = str(claims) if claims else str(self.tmp / "no-claims.tsv")
        return subprocess.run(["bash", str(GC), "--root"] + list(args),
                              cwd=str(self.repo.root), env=env,
                              capture_output=True, text=True)

    def test_a_live_lane_claim_keeps_a_nested_worktree(self):
        """THE REGRESSION (#10278): the root scope quarantined a nested
        worktree even while a live lane claimed it — the scope never
        consulted the claims ledger at all, so the claim made no difference
        (measured: identical output with a live claim, with a done claim and
        with no claim). A claimed worktree is kept, exactly as the worktree
        scope keeps it."""
        wt = self.nested_wt()
        c = self.claim_file([self.row(wt, "live:producing")])
        r = self.gc_root(claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (a LIVE lane claims it): %s" % wt, r.stdout)
        self.assertNotIn("would quarantine root scratch 'scratch_nested'", r.stdout)
        # and the CONTROL, in the same method: the same shape with NO live
        # claim is still quarantined — the guard must not disable the scope.
        r = self.gc_root()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would quarantine root scratch 'scratch_nested'", r.stdout)

    def test_a_done_row_does_not_keep_a_nested_worktree(self):
        # The other side of the guard: a FINISHED lane's claim must not keep
        # a nested worktree out of the quarantine for ever, or the root scope
        # stops reclaiming anything.
        wt = self.nested_wt()
        c = self.claim_file([self.row(wt, "done")])
        r = self.gc_root(claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would quarantine root scratch 'scratch_nested'", r.stdout)


class GcLaneBuildsTest(_GcBase):
    """fix #2919: the lane build trees on the fast disk, and their guards.

    `scripts/lane_setup.sh` symlinks a lane worktree's build/ out to
    /mnt/fast/lane-builds/<name>; `git worktree remove` then deletes only the
    SYMLINK and orphans the tree. The scope that reaps those trees lives in
    gc_scratch.sh --builds.

    ⚠ THE REAL ROOT IS NEVER TOUCHED BY THIS TEST. Every run points
    BEZEL_LANE_BUILD_ROOT at a directory inside the test's own temp dir, and
    the script skips the mountpoint check for an explicitly-overridden root
    (that is what makes the block testable at all). The reaper is NEVER run
    against /mnt/fast/lane-builds with --apply from a test.
    """

    def build_root(self):
        root = self.tmp / "lane-builds"
        root.mkdir()
        return root

    def tree(self, root, name, owner=None, cmake=True, hours=240):
        """A lane build tree, aged past every age floor (the default floor is
        24 h; 240 h is well past it)."""
        d = root / name
        d.mkdir()
        if cmake:
            (d / "CMakeCache.txt").write_text("# cache\n")
        if owner is not None:
            (d / ".lane-worktree").write_text(str(owner))
        _old(d, hours)
        for p in d.rglob("*"):
            _old(p, hours)
        return d

    def gc_builds(self, root, *args, claims=None):
        env = dict(self.env, BEZEL_LANE_BUILD_ROOT=str(root))
        env["BEZEL_STATUS_CLAIMS"] = str(claims) if claims else str(self.tmp / "no-claims.tsv")
        return subprocess.run(["bash", str(GC), "--builds"] + list(args), cwd=str(self.repo.root),
                              env=env, capture_output=True, text=True)

    def claims(self, rows):
        p = self.tmp / "claims.tsv"
        p.write_text("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n" + "".join(rows))
        return p

    def row(self, wt, status):
        return ("1234\tr44-x\tr44-x\t%s\tscripts/gc_scratch.sh\t2026-12-04T20:54:05+13:00\t%s\n"
                % (wt, status))

    def test_an_orphaned_lane_build_tree_is_reaped(self):
        root = self.build_root()
        dead = self.tree(root, "dead-lane-00000000", owner=self.tmp / "gone" / "lane")
        r = self.gc_builds(root)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap orphaned lane build tree %s" % dead, r.stdout)
        # and --apply really removes it
        r = self.gc_builds(root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertFalse(dead.exists(), r.stdout)

    def test_a_lane_build_tree_of_a_registered_worktree_is_kept(self):
        root = self.build_root()
        self.repo.git("branch", "lane-b-ref", "main")
        self.add_wt("lane-b", "lane-b-ref")
        live = self.tree(root, "lane-b")
        r = self.gc_builds(root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("would reap orphaned lane build tree %s" % live, r.stdout)
        self.assertTrue(live.exists(), r.stdout)

    def test_a_space_in_the_worktree_path_keeps_its_lane_build_tree(self):
        """THE REGRESSION (#10342), guard (1) of the lane-builds scope, `--apply`.

        `live_wts` — the list of still-registered worktrees — was built with
        `awk '/^worktree /{print $2}'`. `$2` is WHITESPACE-SPLIT, so a worktree
        path containing a space was truncated at the first one, and BOTH values
        guard (1) derives were computed from the truncated string: the bare
        basename (`grep -qxF`) and the 8-hex digest. `lane_setup.sh` digests the
        FULL canonical path, so the tree name the reaper looked for was never
        the tree name on disk — the guard missed, and `--apply` reaped the lane
        build tree of a worktree that is still registered. Measured: stderr
        empty, rc 0.

        The tree is named exactly the way `lane_setup.sh` names it, from the
        FULL path, so the row reads the data the fix handles rather than a
        constant name."""
        root = self.build_root()
        self.repo.git("branch", "lane-sp-ref", "main")
        wt = self.add_wt("lane sp", "lane-sp-ref")
        crc = subprocess.run(["cksum"], input=str(wt),
                             capture_output=True, text=True).stdout.split()[0]
        live = self.tree(root, "lane sp-%08x" % int(crc))
        r = self.gc_builds(root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("reap orphaned lane build tree %s" % live, r.stdout)
        self.assertTrue(live.exists(),
                        "a REGISTERED worktree's lane build tree must survive a "
                        "space in its path:\n" + r.stdout)

    def test_a_trailing_space_in_the_worktree_path_keeps_its_lane_build_tree(self):
        """THE SECOND HALF of #10342 — the token the issue's suggested fix misses.

        `substr($0,10)` alone is NOT enough: the line then goes through
        `while read -r _wtpath`, and `read` with the DEFAULT IFS strips leading
        and trailing IFS whitespace. A path ENDING in a space therefore arrived
        one byte short even with the awk side fixed, so the digest still differed
        from `lane_setup.sh`'s and `--apply` still reaped the tree. Measured on a
        scratch copy carrying `substr($0,10)` and nothing else: REAPED.

        So the fix is two tokens — `substr($0,10)` AND `IFS= read -r` — and this
        row is red on the base, red on a `substr`-only variant, and green only on
        both together."""
        root = self.build_root()
        self.repo.git("branch", "lane-tr-ref", "main")
        wt = self.add_wt("lane-trail ", "lane-tr-ref")
        crc = subprocess.run(["cksum"], input=str(wt),
                             capture_output=True, text=True).stdout.split()[0]
        live = self.tree(root, "lane-trail -%08x" % int(crc))
        r = self.gc_builds(root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("reap orphaned lane build tree %s" % live, r.stdout)
        self.assertTrue(live.exists(),
                        "a REGISTERED worktree's lane build tree must survive a "
                        "TRAILING space in its path:\n" + r.stdout)

    def test_a_lane_build_tree_a_live_lane_claims_is_kept(self):
        # The lane's worktree is NOT a registered worktree of this repo (a
        # cross-repo lane) and the tree has NO backref, so the registered-
        # worktree and backref guards both say "orphan". The claims ledger is
        # the evidence that the lane is live.
        root = self.build_root()
        other_wt = self.tmp / "elsewhere" / "wt"
        other_wt.mkdir(parents=True)
        tree = self.tree(root, "wt-deadbeef")
        c = self.claims([self.row(other_wt, "live:producing")])
        r = self.gc_builds(root, claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (a LIVE lane claims its worktree): %s" % tree, r.stdout)
        self.assertNotIn("would reap orphaned lane build tree %s" % tree, r.stdout)
        # --apply must not remove it either
        r = self.gc_builds(root, "--apply", claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(tree.exists(), r.stdout)

    def test_a_lane_build_tree_a_live_lane_claims_through_a_symlink_is_kept(self):
        """THE REGRESSION (#10298): the lane-build guard (0) keyed on the
        CLAIMED PATH's basename, so a claim naming the worktree through a
        SYMLINK whose basename differs from the worktree's real one escaped
        the guard — and --apply deleted the tree of a lane that was
        demonstrably live.

        The tree is keyed on the CANONICAL path: lane_setup.sh digests
        `git rev-parse --show-toplevel`, which resolves every symlink. The
        digest below is computed the same way, from the canonical path, so the
        row reads the data the fix handles rather than a constant name."""
        root = self.build_root()
        real = self.tmp / "elsewhere" / "wt-real"
        real.mkdir(parents=True)
        link = self.tmp / "elsewhere" / "link-wt"
        link.symlink_to(real)
        crc = subprocess.run(["cksum"], input=str(real),
                             capture_output=True, text=True).stdout.split()[0]
        tree = self.tree(root, "wt-real-%08x" % int(crc))
        c = self.claims([self.row(link, "live:producing")])
        r = self.gc_builds(root, "--apply", claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (a LIVE lane claims its worktree): %s" % tree, r.stdout)
        self.assertNotIn("would reap orphaned lane build tree %s" % tree, r.stdout)
        # --apply must not remove it either
        self.assertTrue(tree.exists(), r.stdout)

    def test_a_lane_build_tree_of_a_finished_lane_is_reaped(self):
        # The other side of the guard: a `done` claim must not keep a tree
        # alive, or the fast disk fills up again.
        root = self.build_root()
        other_wt = self.tmp / "elsewhere" / "wt"
        other_wt.mkdir(parents=True)
        tree = self.tree(root, "wt-deadbeef")
        c = self.claims([self.row(other_wt, "done")])
        r = self.gc_builds(root, claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("would reap orphaned lane build tree %s" % tree, r.stdout)

    def test_a_directory_that_is_not_a_build_tree_is_kept(self):
        # An unrecognised directory is never deleted, whatever its name.
        root = self.build_root()
        other = self.tree(root, "not-a-build-tree", cmake=False)
        r = self.gc_builds(root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("not a configured build tree", r.stdout)
        self.assertTrue(other.exists(), r.stdout)

    def test_a_lane_build_tree_with_a_live_process_in_it_is_kept(self):
        root = self.build_root()
        busy = self.tree(root, "busy-lane-12345678")
        self.procs.append(subprocess.Popen(["sleep", "120"], cwd=str(busy)))
        time.sleep(0.2)
        r = self.gc_builds(root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("live process cwd inside", r.stdout)
        self.assertTrue(busy.exists(), r.stdout)

    def test_a_lane_build_tree_with_a_live_process_in_it_is_kept_through_a_symlinked_root(self):
        """THE REGRESSION (#10299): guard (2) compared the SPELLED tree path
        against /proc/*/cwd, and the kernel resolves /proc/<pid>/cwd to a
        CANONICAL path. A symlinked lane-build root made the two differ, the
        guard was silently inert, and --apply deleted a tree a live process
        was sitting in.

        The CONTROL is the row above it: the same tree, the same live
        process, and a CANONICAL root — the guard holds there. Only the
        symlinked spelling of the SAME tree defeated it."""
        root = self.build_root()
        link_root = self.tmp / "lane-builds-link"
        link_root.symlink_to(root)
        busy = self.tree(root, "busy-lane-12345678")
        self.procs.append(subprocess.Popen(["sleep", "120"], cwd=str(busy)))
        time.sleep(0.2)
        r = self.gc_builds(link_root, "--apply")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("live process cwd inside", r.stdout)
        self.assertNotIn("would reap orphaned lane build tree %s" % busy, r.stdout)
        # --apply must not remove it either
        self.assertTrue(busy.exists(), r.stdout)

    def git_wrapper(self, tree, pidfile):
        """A `git` on PATH that, when the reaper runs `git worktree prune`
        (the LAST git call of the worktree scope — i.e. AFTER that scope's
        /proc snapshot), cds into `tree` and forks a helper THERE. The
        helper's cwd is therefore the tree, and the helper exists only AFTER
        the snapshot: exactly the condition guard (2) has to survive.

        Every git call the reaper makes passes `-C <root>`, so the wrapper's
        own cwd changes nothing any of them sees."""
        bindir = self.tmp / "fakebin"
        bindir.mkdir(exist_ok=True)
        g = bindir / "git"
        g.write_text(
            "#!/usr/bin/env bash\n"
            "for a in \"$@\"; do\n"
            "  if [ \"$a\" = prune ]; then\n"
            "    cd %s || exit 1\n"
            # the helper must NOT hold the reaper's stdout/stderr: it would
            # keep the captured pipe open and the caller would wait for it.
            "    ( exec sleep 60 ) >/dev/null 2>&1 &\n"
            "    echo $! > %s\n"
            "  fi\n"
            "done\n"
            "exec %s \"$@\"\n"
            % (shlex.quote(str(tree)), shlex.quote(str(pidfile)),
               shlex.quote(shutil.which("git") or "/usr/bin/git")))
        g.chmod(0o755)
        return bindir

    def kill_pidfile(self, pidfile):
        """Kill the helper the git wrapper forked — by PID, never by pattern."""
        try:
            pid = int(pidfile.read_text().strip())
        except (OSError, ValueError):
            return
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass

    def tearDown(self):
        # The helper the git wrapper forked is killed BEFORE the temp dir goes
        # away: its pid lives in a file inside it. (A cleanup registered with
        # addCleanup would run after tearDown, by which time the file is
        # gone.)
        for _pf in self.tmp.glob("helper*.pid"):
            self.kill_pidfile(_pf)
        super().tearDown()

    def test_a_lane_build_tree_a_process_cd_into_after_the_worktree_snapshot_is_kept(self):
        """THE REGRESSION (rev-n30's blocking defect on #10299): guard (2)
        compared against the script's CACHED `live_scan` snapshot, which the
        WORKTREE scope had already taken — before the whole worktree loop.
        A process that cd's into a lane-build tree AFTER that snapshot was
        invisible to the guard, and --apply deleted the tree the process was
        sitting in.

        That is FEWER trees kept than the BASE kept (the base re-ran
        `ls -l /proc/*/cwd` for every tree), and it is reachable from the
        gate's own push script, which runs `--landed-only --builds --root
        --shard-logs --apply`: its worktree scope caches the scan before the
        lane-build scope runs.

        The helper process is started AFTER the worktree scope's snapshot, and
        DETERMINISTICALLY so: the wrapper above fires on `git worktree prune`,
        the last git call of the worktree scope."""
        root = self.build_root()
        busy = self.tree(root, "zzz-revn30-00000000")
        pidfile = self.tmp / "helper.pid"
        bindir = self.git_wrapper(busy, pidfile)
        env = dict(self.env, BEZEL_LANE_BUILD_ROOT=str(root))
        env["BEZEL_STATUS_CLAIMS"] = str(self.tmp / "no-claims.tsv")
        env["PATH"] = str(bindir) + os.pathsep + env["PATH"]
        self.addCleanup(self.kill_pidfile, pidfile)
        r = subprocess.run(["bash", str(GC), "--worktrees", "--builds", "--apply"],
                           cwd=str(self.repo.root), env=env,
                           capture_output=True, text=True, timeout=180)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("live process cwd inside", r.stdout)
        self.assertNotIn("would reap orphaned lane build tree %s" % busy, r.stdout)
        # --apply must not remove it either
        self.assertTrue(busy.exists(), r.stdout)

    def test_a_backslash_in_the_lane_build_tree_name_keeps_a_tree_a_live_lane_claims(self):
        """THE REGRESSION (#10337) on the lane-builds live-claim guard (0): its
        needle is the TREE's basename, handed to awk through `-v`, so a
        backslash in that basename was escape-processed and the guard missed —
        `--apply` then reaped a tree a demonstrably live lane claims.

        The claimed path is not a registered worktree of this repo and the tree
        has no backref, so the registered-worktree and backref guards both say
        "orphan": the claims ledger is the only evidence, exactly as in
        test_a_lane_build_tree_a_live_lane_claims_is_kept."""
        root = self.build_root()
        other_wt = self.tmp / "elsewhere" / "wt-a\\tb"
        other_wt.mkdir(parents=True)
        tree = self.tree(root, "wt-a\\tb")
        c = self.claims([self.row(other_wt, "live:producing")])
        r = self.gc_builds(root, "--apply", claims=c)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("KEEP (a LIVE lane claims its worktree): %s" % tree, r.stdout)
        self.assertNotIn("reap orphaned lane build tree %s" % tree, r.stdout)
        self.assertTrue(tree.exists(),
                        "a tree a live lane claims must survive a backslash in its "
                        "own name:\n" + r.stdout)

class GcClaimsLedgerTest(_GcBase):
    """fix #10302: the claims-ledger READ was FAIL-OPEN for a directory.

    A ledger is a REGULAR FILE. The old selection tested `[ -r "$path" ]`,
    which is TRUE for a DIRECTORY: awk cannot read a directory, its error was
    swallowed by 2>/dev/null, its exit status was thrown away by the process
    substitution, and the script then printed "claims ledger <dir>: 0 live
    claim(s)" — a FALSE report of a successful read — with every live-claim
    guard inert (#4668, #2919, #10278). A live lane's tree was deleted.

    The three states are now kept apart: ABSENT (no ledger at all — the
    pre-#4668 behaviour, the process-cwd guard is then the only liveness
    evidence), MALFORMED (a candidate exists but cannot be READ — every scope
    that depends on the ledger reaps NOTHING and says why) and READ.
    """

    def row(self, wt, status):
        return ("1234\tr44-x\tr44-x\t%s\tscripts/gc_scratch.sh\t2026-12-05T10:00:00+13:00\t%s\n"
                % (wt, status))

    def dir_ledger(self, wt):
        """A ledger path that is a DIRECTORY — the shape that defeated the old
        read. The live claim is still there, one level inside it."""
        d = self.tmp / "claims-dir"
        d.mkdir()
        (d / "claims.tsv").write_text(
            "issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n" + self.row(wt, "live:producing"))
        return d

    def landed_wt(self, name="lane-a"):
        """A clean worktree whose branch is landed in origin/main by patch-id,
        with its git index aged past the idle threshold — the shape the
        live-claim guard exists for."""
        sha = self.lane(name, "a.txt", "a\n")
        self.pick_onto("main", sha)
        self.repo.git("update-ref", "refs/remotes/origin/main", "main")
        wt = self.add_wt(name, name)
        gitdir = pathlib.Path(self.repo.out("-C", str(wt), "rev-parse", "--absolute-git-dir"))
        old = time.time() - 86400
        os.utime(gitdir / "index", (old, old))
        return wt

    def build_root(self):
        root = self.tmp / "lane-builds"
        root.mkdir()
        return root

    def test_a_claims_ledger_that_is_a_directory_refuses_the_worktree_scope(self):
        """THE REGRESSION (#10302): the read reported "0 live claim(s)" for a
        directory it had never read, and the scope reaped the tree of a lane
        that was demonstrably live."""
        wt = self.landed_wt()
        c = self.dir_ledger(wt)
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("would reap landed worktree %s" % wt, r.stdout)
        # --apply must not remove it either
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(wt.exists(), r.stdout)

    def test_a_claims_ledger_that_is_a_directory_refuses_the_lane_build_scope(self):
        """The same, for the lane-build scope's guard (0) — the one that says
        "no LIVE lane claims the worktree it belongs to"."""
        root = self.build_root()
        other_wt = self.tmp / "elsewhere" / "wt"
        other_wt.mkdir(parents=True)
        tree = root / "wt-deadbeef"
        tree.mkdir()
        (tree / "CMakeCache.txt").write_text("# cache\n")
        _old(tree, 240)
        c = self.dir_ledger(other_wt)
        env = dict(self.env, BEZEL_LANE_BUILD_ROOT=str(root))
        env["BEZEL_STATUS_CLAIMS"] = str(c)
        r = subprocess.run(["bash", str(GC), "--builds", "--apply"], cwd=str(self.repo.root),
                           env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("would reap orphaned lane build tree %s" % tree, r.stdout)
        self.assertTrue(tree.exists(), r.stdout)

    def test_a_missing_claims_ledger_is_not_a_refusal(self):
        """The CONTROL: a MISSING ledger keeps the pre-#4668 behaviour — the
        scope RUNS, and the process-cwd guard is the only liveness evidence.
        The refusal is for a ledger that cannot be READ, not for one that is
        not there: refusing on absence would stop the reaper for ever."""
        wt = self.landed_wt()
        r = self.gc("--worktrees", idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("REFUSED", r.stdout)
        self.assertIn("would reap landed worktree %s" % wt, r.stdout)

    def test_a_claims_ledger_that_is_a_directory_refuses_the_root_scope(self):
        """The --root scope's claim guard (fix #10278) DEPENDS on this read, so
        a ledger that cannot be read must stop it too: otherwise the scope
        quarantines the worktree of a lane that is live."""
        nested = self.repo.root / "scratch_nested"
        self.repo.git("worktree", "add", "-q", "-b", "scratch_nested", str(nested), "main")
        _old(nested, 5 * 24)
        c = self.dir_ledger(nested)
        env = dict(self.env)
        env.pop("BEZEL_STAGING_REF", None)
        env["BEZEL_STATUS_CLAIMS"] = str(c)
        r = subprocess.run(["bash", str(GC), "--root"], cwd=str(self.repo.root), env=env,
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("would quarantine root scratch 'scratch_nested'", r.stdout)

    @unittest.skipIf(os.geteuid() == 0, "root reads a mode-000 file: the shape cannot be built")
    def test_an_unreadable_claims_ledger_refuses_the_scope(self):
        """The SECOND shape rev-n30 found for #10302: a mode-000 ledger. The
        base read it as "none found" — the live-claim guards were silently
        inert and the scope reaped a live lane's tree. A ledger that cannot be
        READ must REFUSE."""
        root = self.build_root()
        other_wt = self.tmp / "elsewhere" / "wt"
        other_wt.mkdir(parents=True)
        tree = root / "wt-deadbeef"
        tree.mkdir()
        (tree / "CMakeCache.txt").write_text("# cache\n")
        _old(tree, 240)
        c = self.tmp / "claims-mode000.tsv"
        c.write_text("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                     + self.row(other_wt, "live:producing"))
        c.chmod(0o000)
        # no chmod-back: the temp dir's cleanup unlinks the file with the
        # DIRECTORY's write permission, which it has.
        env = dict(self.env, BEZEL_LANE_BUILD_ROOT=str(root))
        env["BEZEL_STATUS_CLAIMS"] = str(c)
        r = subprocess.run(["bash", str(GC), "--builds", "--apply"], cwd=str(self.repo.root),
                           env=env, capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("would reap orphaned lane build tree %s" % tree, r.stdout)
        self.assertTrue(tree.exists(), r.stdout)

    def test_a_fifo_claims_ledger_refuses_the_scope(self):
        """The THIRD shape rev-n30 found for #10302: a FIFO. The base handed it
        to awk, which BLOCKS on a FIFO for ever — the reaper HUNG (rc=124
        under a timeout). A ledger that is not a regular file must be REFUSED,
        and refused at once."""
        root = self.build_root()
        other_wt = self.tmp / "elsewhere" / "wt"
        other_wt.mkdir(parents=True)
        tree = root / "wt-deadbeef"
        tree.mkdir()
        (tree / "CMakeCache.txt").write_text("# cache\n")
        _old(tree, 240)
        c = self.tmp / "claims-fifo.tsv"
        os.mkfifo(str(c))
        env = dict(self.env, BEZEL_LANE_BUILD_ROOT=str(root))
        env["BEZEL_STATUS_CLAIMS"] = str(c)
        # start_new_session so the whole group can be killed if the reaper
        # hangs — a leftover reader would block on the FIFO for ever.
        p = subprocess.Popen(["bash", str(GC), "--builds", "--apply"], cwd=str(self.repo.root),
                             env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             text=True, start_new_session=True)
        try:
            out, err = p.communicate(timeout=30)
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGKILL)
            p.communicate()
            self.fail("the reaper HUNG on a FIFO ledger — it must refuse it")
        self.assertEqual(p.returncode, 0, out + err)
        self.assertIn("REFUSED (the claims ledger is unusable)", out)
        self.assertNotIn("would reap orphaned lane build tree %s" % tree, out)
        self.assertTrue(tree.exists(), out)

    # ── fix #10313: the ledger must DECODE before its rows are trusted ──────
    #
    # awk reads BYTES and exits 0 on ANY byte sequence, so the exit status the
    # #10302 fix keys on is evidence that the ledger was READ, never that it
    # DECODES. A ledger that is not valid UTF-8 was parsed anyway: ONE corrupt
    # byte in the worktree column mangles the protected path, the mangled path
    # matches no worktree, and the guard reads that as "no live lane claims
    # it" — fail-OPEN on a protection lookup — and --apply then DELETES a live
    # lane's tree. That is the #4668 harm class, from one byte.
    #
    # The --apply arm needs the worktree's git INDEX aged past the idle
    # threshold AND no dry run in between (a dry run refreshes the index, and
    # the "active within 120m" guard then spares the tree), so `landed_wt`
    # ages it and each arm builds its OWN root.

    def corrupt_ledger(self, wt):
        """A ledger with ONE 0xff byte inside the worktree column, so the
        claimed path no longer names the worktree it protects."""
        p = self.tmp / "claims-corrupt.tsv"
        data = ("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                + self.row(wt, "live:producing")).encode()
        i = data.index(("/" + wt.name).encode()) + 1
        p.write_bytes(data[:i] + b"\xff" + data[i:])
        return p

    def test_a_corrupt_claims_ledger_refuses_the_apply_arm(self):
        """THE REGRESSION (#10313), on the arm that DESTROYS: with the index
        aged and no dry run first, the base reaped the tree of a lane that was
        demonstrably live ("reap landed worktree …", summary `reaped=1 …
        claimed=0`) and the tree was GONE afterwards."""
        wt = self.landed_wt("lane-apply")
        c = self.corrupt_ledger(wt)
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    def test_a_corrupt_claims_ledger_refuses_the_dry_run_arm(self):
        """The same shape on the dry-run arm: the base flipped
        "KEEP (a LIVE lane claims it)" into "would reap landed worktree" while
        the ledger line still read "1 live claim(s)" — a false report of a
        successful read, with the guard inert."""
        wt = self.landed_wt("lane-dry")
        c = self.corrupt_ledger(wt)
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("would reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("KEEP (a LIVE lane claims it)", r.stdout)

    # ── fix #10318: a NUL byte in the ledger DELETED a live lane's worktree ──
    #
    # A NUL is U+0000, so it is VALID UTF-8 and the #10313 decode guard above
    # accepts it BY DESIGN. It is still a byte the transport cannot carry: gawk
    # PRESERVES it (the parse emits `/tmp/wt/\0ane-nu`) and the bash command
    # substitution that reads awk's output silently DROPS it (bash sees
    # `/tmp/wt/ane-nu`), so the path the guard compares is not the path the
    # ledger names. A NUL that REPLACES a byte of the worktree column shortens
    # the claimed path until it names no worktree, `claimed_by_live_lane`
    # returns false, and --apply DELETES a live lane's tree while the ledger
    # line still reads "1 live claim(s)".
    #
    # Both rows below run the --apply arm with the index aged and NO dry run in
    # between: a dry run refreshes the index and the "active within 120m" guard
    # then spares the tree, so a dry-run-only row would have missed this.

    def nul_ledger(self, wt):
        """A ledger whose WORKTREE column carries a NUL in place of the first
        byte of the basename — valid UTF-8, so the decode guard accepts it, and
        short enough once bash drops the NUL that the claimed path names no
        worktree."""
        p = self.tmp / "claims-nul.tsv"
        data = ("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                + self.row(wt, "live:producing")).encode()
        path = str(wt).encode()
        i = data.index(path) + len(path) - len(wt.name.encode())
        p.write_bytes(data[:i] + b"\x00" + data[i + 1:])
        return p

    def nul_status_ledger(self, wt):
        """The QUIETER shape: a NUL in place of the first byte of the STATUS
        column. awk's `st[k] ~ /^live/` then fails, so the claim is not printed
        at all — the tree is deleted and the report is a FALSE "0 live
        claim(s)", with nothing on stderr (the shell's null-byte warning only
        fires on output it actually carries)."""
        p = self.tmp / "claims-nul-status.tsv"
        data = ("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                + self.row(wt, "live:producing")).encode()
        i = data.index(b"live:producing")
        p.write_bytes(data[:i] + b"\x00" + data[i + 1:])
        return p

    def test_a_nul_in_the_claims_ledger_refuses_the_apply_arm(self):
        """THE REGRESSION (#10318), on the arm that DESTROYS: with the index
        aged and no dry run first, the base reaped the tree of a lane that was
        demonstrably live ("reap landed worktree …", summary `reaped=1 …
        claimed=0`) and the tree was GONE afterwards."""
        wt = self.landed_wt("lane-nul")
        c = self.nul_ledger(wt)
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    def test_a_nul_in_the_ledger_status_column_refuses_the_apply_arm(self):
        """The status-column placement: the claim is DROPPED inside awk, so the
        base printed "0 live claim(s)" — a false report of a successful read —
        with nothing at all on stderr, and then deleted the tree."""
        wt = self.landed_wt("lane-nul-status")
        c = self.nul_status_ledger(wt)
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("0 live claim(s)", r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    # ── fix #10330: an LF in the ledger DELETED a live lane's worktree ──────
    #
    # An LF is U+000A, so it is VALID UTF-8 — the #10313 decode guard accepts it
    # BY DESIGN — and it is not a NUL, so the #10318 guard accepts it BY DESIGN.
    # It is still a byte the parse cannot carry, because it is awk's RECORD
    # SEPARATOR: the row is split into two records, silently, with nothing on
    # stderr (unlike a NUL, bash's command substitution carries an LF fine).
    #
    # MEASURED on the base, `--worktrees --apply`, aged index, no dry run:
    #   * an LF inside the STATUS column leaves a 7-field head whose `$NF` is
    #     `l`, so `st[k] ~ /^live/` FAILS and the claim is DROPPED — the report
    #     is a FALSE "0 live claim(s)" and the tree of a demonstrably live lane
    #     is DELETED;
    #   * an LF inside the WORKTREE column instead hands the guard a FABRICATED
    #     path (the tail record's `$4` is the status word), so the ledger line
    #     reads "1 live claim(s)" while the summary reads `claimed=0`.
    # Both are the #4668 harm class: a garbled read of the protection source
    # read as "nothing is protected".
    #
    # The guard is a ROW-SHAPE check (`ledger_rows_wellformed`), because a
    # byte-level scan cannot refuse an LF — LF is the legitimate record
    # separator. It exempts the LAST record from the field count, which is what
    # keeps `truncated-last-line` accepted; an LF in the last row is still
    # caught, because the head record it leaves behind is NOT the last record.
    # Those acceptance controls are in the lane's `probes/corpus-candidates/`,
    # not here: a row that is green on the base pins nothing.

    def lf_status_ledger(self, wt):
        """A ledger whose STATUS column carries an LF after its first byte, so
        the head record's `$NF` is `l` and `st[k] ~ /^live/` fails."""
        p = self.tmp / "claims-lf-status.tsv"
        data = ("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                + self.row(wt, "live:producing")).encode()
        i = data.index(b"live:producing") + 1
        p.write_bytes(data[:i] + b"\n" + data[i:])
        return p

    def lf_worktree_ledger(self, wt):
        """A ledger whose WORKTREE column carries an LF inside the basename: the
        claim is dropped and the tail record's `$4` (the status word) is handed
        to the guard as if it were a claimed path."""
        p = self.tmp / "claims-lf-worktree.tsv"
        data = ("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                + self.row(wt, "live:producing")).encode()
        path = str(wt).encode()
        i = data.index(path) + len(path) - len(wt.name.encode()) + 1
        p.write_bytes(data[:i] + b"\n" + data[i:])
        return p

    def tab_status_ledger(self, wt):
        """The same harm from an INSERTED TAB rather than an LF: the row keeps
        one record, but `$NF` is now `producing`, so `st[k] ~ /^live/` fails
        exactly as it does for an LF — the claim is dropped, the report is a
        FALSE "0 live claim(s)" and the tree is deleted."""
        p = self.tmp / "claims-tab-status.tsv"
        data = ("issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"
                + self.row(wt, "live:producing")).encode()
        i = data.index(b"live:producing") + len(b"live:")
        p.write_bytes(data[:i] + b"\t" + data[i:])
        return p

    def test_an_lf_in_the_ledger_status_column_refuses_the_apply_arm(self):
        """THE REGRESSION (#10330), on the arm that DESTROYS: with the index
        aged and no dry run first, the base reaped the tree of a lane that was
        demonstrably live ("reap landed worktree …", summary `reaped=1 …
        claimed=0`) behind a FALSE "0 live claim(s)" and an EMPTY stderr."""
        wt = self.landed_wt("lane-lf-status")
        c = self.lf_status_ledger(wt)
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("0 live claim(s)", r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    def test_an_lf_in_the_ledger_worktree_column_refuses_the_apply_arm(self):
        """The worktree-column placement: the base counted a FABRICATED path, so
        the ledger line read "1 live claim(s)" while the summary read
        `claimed=0` and the tree was deleted."""
        wt = self.landed_wt("lane-lf-worktree")
        c = self.lf_worktree_ledger(wt)
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("1 live claim(s)", r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    def test_a_stray_tab_in_the_ledger_status_column_refuses_the_apply_arm(self):
        """The same harm from an INSERTED TAB in the last row's status column —
        the placement the row-shape guard's "last record may have FEWER fields"
        exemption would otherwise let through."""
        wt = self.landed_wt("lane-tab-status")
        c = self.tab_status_ledger(wt)
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("0 live claim(s)", r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    def test_an_lf_in_the_ledger_status_column_refuses_the_dry_run_arm(self):
        """The same shape on the dry-run arm: the base flipped
        "KEEP (a LIVE lane claims it)" into "would reap landed worktree" — the
        guard inert, with nothing on stderr."""
        wt = self.landed_wt("lane-lf-dry")
        c = self.lf_status_ledger(wt)
        r = self.gc("--worktrees", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("would reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("KEEP (a LIVE lane claims it)", r.stdout)

    # ── fix #10340: a HEADERLESS ledger's FIRST record DELETED a live tree ───
    #
    # The row-shape guard takes the expected field count from RECORD 1
    # (`NR == 1 { ref = NF }`), so a ledger with NO header row whose FIRST (and
    # only) record carries an inserted TAB makes the rule ADAPT to the
    # corruption: `ref` becomes eight, the last record is exempt, and nothing
    # refuses. Rule 2 inspects only `$NF`, which a TAB in the issue/lane/branch
    # column leaves intact (the status word), while `$4` — the path the
    # live-claim guard is handed — becomes the branch/lane/issue value.
    #
    # MEASURED on the base, `--worktrees --apply`, aged index, no dry run:
    #   * a TAB in the LANE column: the ledger line reads "1 live claim(s)" with
    #     a FABRICATED path (the split lane value), the summary reads
    #     `claimed=0`, stderr is EMPTY, the exit status is 0, and the tree of a
    #     demonstrably live lane is DELETED;
    #   * a TAB in the STATUS column: the claim is DROPPED inside awk, so the
    #     report is a FALSE "0 live claim(s)" and the tree is DELETED.
    #
    # The fix is to stop deriving the shape from the FILE: the expected width
    # is a property of the FORMAT (seven columns), so no record can adapt it.

    def headerless_tab_ledger(self, wt, needle):
        """A ledger with NO header row and ONE record whose column carrying
        `needle` has an inserted TAB two bytes into it."""
        p = self.tmp / "claims-headerless-tab.tsv"
        d = self.row(wt, "live:producing").encode()
        i = d.index(needle.encode()) + 2
        p.write_bytes(d[:i] + b"\t" + d[i:])
        return p

    def test_a_tab_in_the_first_row_of_a_headerless_ledger_refuses_the_apply_arm(self):
        """THE REGRESSION (#10340), the FABRICATED-path placement: the base
        counted a claim that named the split LANE value instead of the
        worktree, printed "1 live claim(s)", kept its stderr EMPTY, and
        deleted the tree of a lane that was demonstrably live."""
        wt = self.landed_wt("lane-headerless-tab-lane")
        c = self.headerless_tab_ledger(wt, "r44-x")
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("live claim(s)", r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)

    def test_a_tab_in_the_status_column_of_a_headerless_ledger_refuses_the_apply_arm(self):
        """The neighbouring placement: the claim is DROPPED inside awk, so the
        base printed a FALSE "0 live claim(s)" — and deleted the tree."""
        wt = self.landed_wt("lane-headerless-tab-status")
        c = self.headerless_tab_ledger(wt, "live:producing")
        r = self.gc("--worktrees", "--apply", claims=c, idle_min="120")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REFUSED (the claims ledger is unusable)", r.stdout)
        self.assertNotIn("reap landed worktree %s" % wt, r.stdout)
        self.assertNotIn("0 live claim(s)", r.stdout)
        self.assertTrue(wt.exists(), r.stdout + r.stderr)


class ReapStaleTest(unittest.TestCase):
    """End to end against the live process table, as a DRY-RUN. The processes
    are this test's own, tagged with a unique marker; anything else the box is
    running is listed too and ignored."""

    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="reap-stale-")
        cls.tmp = pathlib.Path(cls._tmp.name).resolve()
        mk = "reaptest%d" % os.getpid()
        cls.mk = mk
        (cls.tmp / "lanewt").mkdir()
        # Two more protected cwds whose PATHS carry the bytes the protect
        # parser used to truncate (#10346): a '#' in the name, and a name
        # ending in a blank.  A cwd's path is read VERBATIM from
        # /proc/<pid>/cwd, so a truncated protect entry loses the EXEMPTION
        # and the process can be reaped.
        (cls.tmp / "with#hash").mkdir()
        (cls.tmp / "lanewt ").mkdir()
        # A cwd outside every worktree: reap_stale.sh protects the worktree it
        # runs from, and this test file lives in one.
        (cls.tmp / "elsewhere").mkdir()
        cls.protect = cls.tmp / "protect.txt"
        cls.protect.write_text("%s\n%s\n%s\n" % (cls.tmp / "lanewt",
                                                 cls.tmp / "with#hash",
                                                 cls.tmp / "lanewt "))

        def spawn(script, cwd=None):
            return subprocess.Popen(["bash", "-c", script], cwd=cwd or str(cls.tmp / "elsewhere"),
                                    start_new_session=True,
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # argv carries `agent_check.sh`, so each one matches the HEAVY pattern.
        cls.busy_parent = spawn(": agent_check.sh %s-busy; while :; do :; done & wait" % mk)
        cls.idle_parent = spawn(": agent_check.sh %s-idle; sleep 300 & wait" % mk)
        cls.protected = spawn(": agent_check.sh %s-prot; sleep 300 & wait" % mk,
                              cwd=str(cls.tmp / "lanewt"))
        # the same shape, in a cwd whose path carries a '#' / a trailing blank
        cls.hash_protected = spawn(": agent_check.sh %s-hash; sleep 300 & wait" % mk,
                                   cwd=str(cls.tmp / "with#hash"))
        cls.blank_protected = spawn(": agent_check.sh %s-blank; sleep 300 & wait" % mk,
                                    cwd=str(cls.tmp / "lanewt "))
        # Self-matching waiter: its own `pgrep -f` sees its own argv.
        cls.blind = spawn("while pgrep -f %s-target >/dev/null; do sleep 100; done" % mk)
        # r39-rev-reaper B1: waiters whose target is ALIVE. Older than --age 30,
        # neither may be STALE: `while kill -0` is a probe-only shape, and the
        # `until test -f` one (an aged shape) is decided WAITING, hence exempt.
        cls.live_target = spawn("exec sleep 600")
        cls.kill0 = spawn("while kill -0 %d 2>/dev/null; do sleep 100; done" % cls.live_target.pid)
        cls.until_missing = spawn("until test -f %s/never-%s; do sleep 100; done" % (cls.tmp, mk))
        # ── fix #10355: a LOCKED worktree whose path ends in a BLANK ───────────
        #
        # reap_stale.sh reads the LOCKED-worktree list of the repo the SCRIPT
        # lives in (`repo="$HERE/.."`), so this needs a COPY of the script in a
        # throwaway repo: THREE LOCKED worktrees — one whose path ends in a
        # blank, one whose path ends in a TAB, and one whose path does not
        # (the control). `read -r` with the DEFAULT IFS strips the path's
        # trailing blank, so the protected root was SHORTENED while the cwd is
        # read VERBATIM from /proc — and the comparison is a PREFIX test, so
        # the two could never match: the process was listed STALE tier=B, i.e.
        # reapable, and `--kill` would have killed it.
        #
        # The NEIGHBOUR of that case is here too — a path that ends in a TAB —
        # because the base's read strips the IFS whitespace (SPACE and TAB) at
        # the END of the line, and git prints the worktree path ABSOLUTE, so
        # the line's leading edge is never whitespace: the trailing edge is
        # the ONLY edge of a worktree path the base could shorten.
        cls.locked_root = cls.tmp / "lockedroot"
        (cls.locked_root / "scripts").mkdir(parents=True)
        for _f in ("reap_stale.sh", "reap_waiter_target.py"):
            shutil.copy2(SCRIPTS / _f, cls.locked_root / "scripts" / _f)
        cls.locked_repo = Repo(cls.locked_root, git_env(cls.tmp))
        cls.locked_blank = cls.tmp / "lockedwt" / "locked "
        cls.locked_plain = cls.tmp / "lockedwt" / "locked"
        cls.locked_tab = cls.tmp / "lockedwt" / "locked\t"
        # fix #10364: a LOCKED worktree whose path carries a NEWLINE.  git
        # prints the path RAW (it does not C-quote it), so the path spans TWO
        # LINES and the line-oriented read kept only its FIRST: the protected
        # root became a PREFIX of the real path, which cannot match the cwd
        # (read VERBATIM from /proc) because the prefix has no `/` boundary
        # inside it.  The exemption was LOST and the process was STALE
        # tier=B, i.e. reapable.
        cls.locked_nl = cls.tmp / "lockedwt" / "nl\nhere"
        cls.locked_blank.parent.mkdir(parents=True, exist_ok=True)
        for _p, _b in ((cls.locked_blank, "wtblank"), (cls.locked_plain, "wtplain"),
                       (cls.locked_tab, "wttab"), (cls.locked_nl, "wtnl")):
            cls.locked_repo.git("worktree", "add", "-q", str(_p), "-b", _b)
            cls.locked_repo.git("worktree", "lock", str(_p))
        cls.locked_blank_proc = spawn(": agent_check.sh %s-lblank; sleep 300 & wait" % mk,
                                      cwd=str(cls.locked_blank))
        cls.locked_plain_proc = spawn(": agent_check.sh %s-lplain; sleep 300 & wait" % mk,
                                      cwd=str(cls.locked_plain))
        cls.locked_tab_proc = spawn(": agent_check.sh %s-ltab; sleep 300 & wait" % mk,
                                    cwd=str(cls.locked_tab))
        cls.locked_nl_proc = spawn(": agent_check.sh %s-lnl; sleep 300 & wait" % mk,
                                   cwd=str(cls.locked_nl))
        cls.procs = [cls.busy_parent, cls.idle_parent, cls.protected, cls.blind,
                     cls.live_target, cls.kill0, cls.until_missing,
                     cls.hash_protected, cls.blank_protected,
                     cls.locked_blank_proc, cls.locked_plain_proc,
                     cls.locked_tab_proc, cls.locked_nl_proc]
        time.sleep(32)  # every candidate must be >= 30 s old
        cls.env = dict(os.environ, BEZEL_GATE_PIDFILE=str(cls.tmp / "no-gate.pid"))

    @classmethod
    def tearDownClass(cls):
        for p in cls.procs:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            p.wait()
        cls._tmp.cleanup()

    def reap(self, *args):
        return subprocess.run(["bash", str(REAP), "--settle", "3"] + list(args),
                              env=self.env, capture_output=True, text=True, timeout=300)

    def reap_locked(self, *args):
        """The same, against the COPY of the script in the throwaway repo — so
        `repo="$HERE/.."` is that repo and its LOCKED worktrees are the ones
        the reaper reads."""
        return subprocess.run(["bash", str(self.locked_root / "scripts" / "reap_stale.sh"),
                               "--settle", "3"] + list(args),
                              env=self.env, capture_output=True, text=True, timeout=300)

    @staticmethod
    def stale_line(out, pid):
        for l in out.splitlines():
            if l.startswith("STALE ") and (" pid=%d " % pid) in l:
                return l
        return None

    def test_tiers_with_a_low_age_bar(self):
        r = self.reap("--age", "30", "--orphan-age", "30", "--no-exclude-working",
                      "--protect", str(self.protect))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        # control: an idle parent of an idle child IS stale (the run saw our pids)
        self.assertIsNotNone(self.stale_line(r.stdout, self.idle_parent.pid), r.stdout)
        # an idle parent of a WORKING child is exempt (measured 2026-11-05)
        self.assertIsNone(self.stale_line(r.stdout, self.busy_parent.pid), r.stdout)
        self.assertIn("working-tree pid=%d " % self.busy_parent.pid, r.stdout)
        # cwd inside a --protect path: exempt
        self.assertIsNone(self.stale_line(r.stdout, self.protected.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.protected.pid, r.stdout)

    def test_a_hash_in_a_protected_path_is_exempt(self):
        """THE REGRESSION (#10346): a `--protect` path carrying a '#' is not
        shortened to a prefix that matches nothing.

        The protect parser stripped everything from the FIRST '#', so the
        entry for a cwd whose path carries a '#' became a prefix that matches
        no cwd — and a process whose cwd is inside a protected path is
        exempt from reaping ONLY if the protect entry names it.  The
        exemption was therefore lost and the process was listed STALE, i.e.
        reapable, with nothing on stderr.

        A cwd's path is read VERBATIM from /proc/<pid>/cwd, so this is where
        the truncation costs a PROCESS, not a tree.
        """
        r = self.reap("--age", "30", "--orphan-age", "30", "--no-exclude-working",
                      "--protect", str(self.protect))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        # control: an ordinary protected cwd is exempt
        self.assertIsNone(self.stale_line(r.stdout, self.protected.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.protected.pid, r.stdout)
        # the cwd's path carries a '#': the operator's path must be honoured
        self.assertIsNone(self.stale_line(r.stdout, self.hash_protected.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.hash_protected.pid, r.stdout)

    def test_a_blank_at_the_end_of_a_protected_path_is_exempt(self):
        """The other half of the same truncation (#10346): the parser also
        TRIMMED the blanks, so a protect path ending in a blank was
        shortened — and a cwd whose path ends in a blank lost its exemption
        and was listed STALE.

        In gc_scratch.sh this shape is masked: the worktree loop's own read
        of `git worktree list --porcelain` strips the trailing blank too, so
        the tree is reported PRUNABLE and never deleted.  Here the cwd is
        read from /proc, which keeps every byte.
        """
        r = self.reap("--age", "30", "--orphan-age", "30", "--no-exclude-working",
                      "--protect", str(self.protect))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIsNone(self.stale_line(r.stdout, self.blank_protected.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.blank_protected.pid, r.stdout)

    def test_a_locked_worktree_whose_path_ends_in_a_blank_is_exempt(self):
        """THE REGRESSION (#10355): the LOCKED-worktree list is read with the
        DEFAULT IFS, so a locked path's trailing blank is STRIPPED — while the
        cwd is read VERBATIM from /proc/<pid>/cwd and the comparison is a
        PREFIX test, so the two can never match.

        A process whose cwd is inside a LOCKED worktree (the warm pool, the
        staging tree) is exempt from reaping ONLY if the locked list names it.
        The exemption was therefore lost and the process was listed STALE
        tier=B — i.e. reapable — with nothing on stderr, and `--kill` would
        have SIGTERM/SIGKILLed it.  Harm class #4668.

        The reaper reads the LOCKED list of the repo the SCRIPT lives in
        (`repo="$HERE/.."`), so this runs a COPY of the script in a throwaway
        repo whose worktrees are the ones under test.
        """
        r = self.reap_locked("--age", "30", "--orphan-age", "30", "--no-exclude-working")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        # control: an ordinary locked worktree is exempt
        self.assertIsNone(self.stale_line(r.stdout, self.locked_plain_proc.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.locked_plain_proc.pid, r.stdout)
        # the locked path ends in a BLANK: the operator's tree must be spared
        self.assertIsNone(self.stale_line(r.stdout, self.locked_blank_proc.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.locked_blank_proc.pid, r.stdout)

    def test_a_locked_worktree_whose_path_ends_in_a_tab_is_exempt(self):
        """The NEIGHBOUR of the same defect (#10355): the base's read strips
        the IFS whitespace at the END of the line — SPACE and TAB — so a locked
        path that ENDS in a TAB lost its exemption exactly as the trailing
        blank did.  Two shapes, one mechanism, so the fix covers the class and
        not just the reported case.

        (A blank in the MIDDLE of a path is NOT a shape of this defect: git
        prints the worktree path ABSOLUTE, so the line's leading edge is `/`
        and the base's read never shortened it.  Measured: such a path was
        exempt on the base too, so it is not asserted here — a row that is
        green on the base pins nothing.)

        (A NEWLINE inside the path is a DIFFERENT byte class and a DIFFERENT
        site — the record parse used to truncate it before any reading of the
        line existed.  It has its own row: fix #10364.)
        """
        r = self.reap_locked("--age", "30", "--orphan-age", "30", "--no-exclude-working")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        # control
        self.assertIsNone(self.stale_line(r.stdout, self.locked_plain_proc.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.locked_plain_proc.pid, r.stdout)
        # a locked path that ENDS in a TAB
        self.assertIsNone(self.stale_line(r.stdout, self.locked_tab_proc.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.locked_tab_proc.pid, r.stdout)

    def test_a_locked_worktree_whose_path_carries_a_newline_is_exempt(self):
        """THE REGRESSION (#10364): the LOCKED-worktree list was read
        LINE-ORIENTED, and `git worktree list --porcelain` prints a worktree
        path RAW — it does not C-quote it — so a path carrying a NEWLINE
        spans TWO LINES and the read kept only the FIRST.

        The protected root was therefore a PREFIX of the real path, while
        the cwd is read VERBATIM from /proc/<pid>/cwd and the comparison is a
        PREFIX test (`in_tree`), so the two could never match: the exemption
        was LOST and the process was listed STALE tier=B — i.e. reapable —
        with nothing on stderr, and `--kill` would have SIGTERM/SIGKILLed it.
        Harm class #4668.

        The reaper reads the LOCKED list of the repo the SCRIPT lives in
        (`repo="$HERE/.."`), so this runs a COPY of the script in a throwaway
        repo whose worktrees are the ones under test.

        (A path ENDING in a newline is a different shape and it was never
        harmed: BOTH sides of the comparison drop a trailing newline —
        `canon` and `readlink` are read through a command substitution, which
        strips trailing newlines — so the two still agree.  MEASURED: that
        shape is exempt on the base and on this fix, so it is not asserted
        here — a row that is green on the base pins nothing.)
        """
        r = self.reap_locked("--age", "30", "--orphan-age", "30", "--no-exclude-working")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        # control: an ordinary locked worktree is exempt
        self.assertIsNone(self.stale_line(r.stdout, self.locked_plain_proc.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.locked_plain_proc.pid, r.stdout)
        # the locked path carries a NEWLINE: the operator's tree must be spared
        self.assertIsNone(self.stale_line(r.stdout, self.locked_nl_proc.pid), r.stdout)
        self.assertIn("protected pid=%d " % self.locked_nl_proc.pid, r.stdout)

    def test_a_waiter_on_a_live_target_is_never_aged_stale(self):
        r = self.reap("--age", "30", "--orphan-age", "30", "--no-exclude-working")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIsNotNone(self.stale_line(r.stdout, self.idle_parent.pid), r.stdout)  # control
        self.assertIsNone(self.stale_line(r.stdout, self.kill0.pid), r.stdout)
        self.assertIsNone(self.stale_line(r.stdout, self.until_missing.pid), r.stdout)
        self.assertIn("waiting pid=%d " % self.until_missing.pid, r.stdout)

    def test_self_matching_waiter_is_tier_w_at_any_age(self):
        r = self.reap("--age", "3600", "--orphan-age", "3600")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        line = self.stale_line(r.stdout, self.blind.pid)
        self.assertIsNotNone(line, r.stdout)
        self.assertIn("tier=W ", line)
        self.assertIn("reason=waiter-target-satisfied", line)
        # under a 3600 s bar, nothing of ours is tier A/B
        self.assertIsNone(self.stale_line(r.stdout, self.idle_parent.pid), r.stdout)

    def test_self_test_passes(self):
        r = subprocess.run(["bash", str(REAP), "--self-test"], env=self.env,
                           capture_output=True, text=True, timeout=300)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("self-test: PASS", r.stdout)


class WaiterTargetTest(unittest.TestCase):
    """scripts/reap_waiter_target.py on live synthetic waiters. Tier W must be
    PROVABLE: any process other than the waiter itself and its own pgrep/grep
    poll that matches the pattern is a live target, so the verdict is WAITING
    (r39-rev-reaper B2)."""

    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="reap-wt-")
        cls.tmp = pathlib.Path(cls._tmp.name).resolve()
        mk = "wtgt%d" % os.getpid()

        def spawn(script):
            return subprocess.Popen(["bash", "-c", script], cwd=str(cls.tmp), start_new_session=True,
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # control: blind, nothing else matches -> SATISFIED
        cls.blind = spawn("while pgrep -f %s-gone >/dev/null; do sleep 100; done" % mk)
        # W1: the target is the waiter's OWN background child (and the waiter
        # itself does not match): it exits once the child dies.
        cls.w1 = spawn('( exec -a %s-w1 sleep 600 ) & while pgrep -f "^%s-w[1]" >/dev/null; '
                       'do sleep 100; done' % (mk, mk))
        # W2: a live target whose argv mentions `pgrep` and the pattern.
        cls.w2_target = spawn("sleep 600; : pgrep %s-t2" % mk)
        cls.w2 = spawn("while pgrep -f %s-t2 >/dev/null; do sleep 100; done" % mk)
        # W4: the target is the waiter's ANCESTOR (a script polling for itself).
        cls.w4_outer = spawn(": %s-a4; bash -c 'while pgrep -f %s-a4 >/dev/null; do sleep 100; done' & wait"
                             % (mk, mk))
        cls.procs = [cls.blind, cls.w1, cls.w2_target, cls.w2, cls.w4_outer]
        time.sleep(1.5)
        kids = subprocess.run(["pgrep", "-P", str(cls.w4_outer.pid)], capture_output=True,
                              text=True).stdout.split()
        cls.w4 = int(kids[0]) if kids else None

    @classmethod
    def tearDownClass(cls):
        for p in cls.procs:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            p.wait()
        cls._tmp.cleanup()

    def verdict(self, pid):
        r = subprocess.run(["python3", str(SCRIPTS / "reap_waiter_target.py"), str(pid)],
                           capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.split("\t")[1], r.stdout

    def test_blind_waiter_with_no_target_is_satisfied(self):
        v, out = self.verdict(self.blind.pid)
        self.assertEqual(v, "SATISFIED", out)

    def test_target_is_the_waiters_own_background_child(self):
        v, out = self.verdict(self.w1.pid)
        self.assertEqual(v, "WAITING", out)

    def test_target_argv_mentions_pgrep_and_the_pattern(self):
        v, out = self.verdict(self.w2.pid)
        self.assertEqual(v, "WAITING", out)

    def test_target_is_the_waiters_ancestor(self):
        self.assertIsNotNone(self.w4)
        v, out = self.verdict(self.w4)
        self.assertEqual(v, "WAITING", out)


if __name__ == "__main__":
    unittest.main()
