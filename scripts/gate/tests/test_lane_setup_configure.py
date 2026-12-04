"""fix #7176: a NEVER-CONFIGURED build/ must not fail with CMake's bare
one-liner.

WHAT WAS MEASURED (coordinator, 2026-10-25; re-measured here). scripts/
lane_setup.sh creates build/ and — before this fix — leaves it UNCONFIGURED, so
the first bare `cmake --build build` a lane ran died with CMake's own message:
"Error: not a CMake build directory (missing CMakeCache.txt)" on the cmake
4.3.0 on this box, "Error: could not load cache" on cmake 3.x. That message
names neither the CAUSE (this tree was never configured) nor the FIX, and it
reads exactly like a real build failure: the reviewer who hit it first blamed
ccache (#7176), which the message never mentioned.

The ccache attribution was a misdiagnosis, and the issue says so: the message
is CMAKE's. Measured here: `strings /usr/bin/cmake | grep -c "could not load
cache"` is 0 on cmake 4.3.0 (it prints "not a CMake build directory" instead)
and `strings /usr/bin/ccache | grep -c "could not load cache"` is 0 too — so
NEITHER binary carries that string and the state of ccache is irrelevant to
the symptom. The fix is to CONFIGURE BEFORE BUILDING, and to say so.

TWO HALVES, both pinned here:
  lane_setup.sh  configures the build tree it creates, so a bare
                 `cmake --build build` works after it;
  dev_heavy.sh   refuses a `cmake --build <dir>` whose tree was never
                 configured, and NAMES THE CAUSE instead of passing CMake's
                 one-liner on.

Everything here runs against THROWAWAY trees: a temp git repo under /dev/shm
(a mount point, so lane_setup takes its fast-disk path) and temp build dirs.
No real worktree and no real build tree is touched, and no compiler runs.
"""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS, Repo, git_env, run

SHM = "/dev/shm"
DEV_HEAVY_SH = SCRIPTS / "dev_heavy.sh"

# A minimal CMakeLists.txt: lane_setup.sh only configures a tree whose source
# dir has one, and the configure must SUCCEED for the cache to appear.
CMAKE_MIN = ("cmake_minimum_required(VERSION 3.16)\n"
             "project(lane_setup_configure_probe C)\n")


def _is_mount(p):
    return subprocess.run(["mountpoint", "-q", p]).returncode == 0


@unittest.skipUnless(os.path.isdir(SHM) and _is_mount(SHM),
                     "/dev/shm is not a mount point on this host")
class LaneSetupConfiguresTheBuildTest(unittest.TestCase):
    """lane_setup.sh must leave a CONFIGURED build tree behind: the whole
    point of the script is that a lane's first build works."""

    def setUp(self):
        self._slow = tempfile.TemporaryDirectory(prefix="lane-configure-")
        self._fast = tempfile.mkdtemp(prefix="bezel-lane-configure-", dir=SHM)
        self.env = git_env(self._slow.name)
        self.fast_root = self._fast + "-lane-builds"   # parent = /dev/shm (a mount)
        self.env.update(BEZEL_LANE_BUILD_ROOT=self.fast_root,
                        BEZEL_AOT_FAST_ROOT=self._slow.name + "/nofast")

    def tearDown(self):
        self._slow.cleanup()
        shutil.rmtree(self._fast, ignore_errors=True)
        shutil.rmtree(self.fast_root, ignore_errors=True)

    def test_lane_setup_configures_the_build_tree_it_creates(self):
        repo = Repo(self._fast + "/repo", self.env)
        repo.write("CMakeLists.txt", CMAKE_MIN)
        repo.commit("add CMakeLists", ["CMakeLists.txt"])
        r = run("lane_setup.sh", cwd=repo.root, env=self.env)
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        cache = repo.root / "build" / "CMakeCache.txt"
        self.assertTrue(cache.exists(),
                        "lane_setup.sh must CONFIGURE the build tree it creates: "
                        "a bare `cmake --build build` on an unconfigured tree "
                        "fails with CMake's bare one-liner (#7176)\n" + r.stdout)
        self.assertIn("configuring", r.stdout)
        # …and the tree it configured is usable: cmake reads the cache back.
        c = subprocess.run(["cmake", "--build", str(repo.root / "build"),
                            "--target", "help"],
                           capture_output=True, text=True, timeout=120)
        self.assertNotIn("not a CMake build directory", c.stdout + c.stderr,
                         c.stdout + c.stderr)

    def test_a_configured_tree_is_left_alone(self):
        """Idempotence: a rerun must not reconfigure a warm tree (that would
        throw away the cached objects and confuse cmake)."""
        repo = Repo(self._fast + "/repo", self.env)
        repo.write("CMakeLists.txt", CMAKE_MIN)
        repo.commit("add CMakeLists", ["CMakeLists.txt"])
        run("lane_setup.sh", cwd=repo.root, env=self.env)
        cache = repo.root / "build" / "CMakeCache.txt"
        self.assertTrue(cache.exists())
        stamp = cache.stat().st_mtime
        r = run("lane_setup.sh", cwd=repo.root, env=self.env)
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        self.assertIn("already warm", r.stdout)
        self.assertEqual(cache.stat().st_mtime, stamp,
                         "a configured tree must not be reconfigured")


class DevHeavyUnconfiguredBuildTest(unittest.TestCase):
    """dev_heavy.sh must NAME THE CAUSE when the build tree was never
    configured, instead of letting CMake's one-liner be the whole story."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="dev-heavy-unconfigured-")
        self.tmp = pathlib.Path(self._tmp.name).resolve()

    def tearDown(self):
        self._tmp.cleanup()

    def _run(self, argv, path_prefix=None):
        env = dict(os.environ)
        env["BEZEL_ALLOW_TMPFS_CCACHE"] = "1"   # the unrelated tmpfs guard
        env["BEZEL_JOBSERVER"] = "off"
        for k in ("MAKEFLAGS", "CMAKE_BUILD_PARALLEL_LEVEL"):
            env.pop(k, None)
        if path_prefix:
            env["PATH"] = str(path_prefix) + os.pathsep + env["PATH"]
        return subprocess.run([str(DEV_HEAVY_SH), "build"] + list(argv),
                              capture_output=True, text=True, env=env,
                              timeout=120)

    def test_an_unconfigured_build_dir_is_refused_with_a_named_cause(self):
        d = self.tmp / "build"
        d.mkdir()
        r = self._run(["cmake", "--build", str(d)])
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("not configured", r.stderr,
                      "the cause must be named:\n" + r.stdout + r.stderr)
        self.assertIn("lane_setup.sh", r.stderr,
                      "the fix must be named:\n" + r.stdout + r.stderr)
        self.assertNotIn("could not load cache", r.stderr,
                         "CMake's bare one-liner must not be the whole story")

    def test_a_missing_build_dir_is_refused_with_a_named_cause(self):
        d = self.tmp / "no-such-build"
        r = self._run(["cmake", "--build", str(d)])
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("lane_setup.sh", r.stderr,
                      "the fix must be named:\n" + r.stdout + r.stderr)

    def test_a_configured_build_dir_is_not_refused(self):
        d = self.tmp / "build"
        d.mkdir()
        (d / "CMakeCache.txt").write_text("# configured\n")
        # A stub `cmake`, so the exec that follows the check cannot build
        # anything real.
        stub_dir = self.tmp / "bin"
        stub_dir.mkdir()
        stub = stub_dir / "cmake"
        stub.write_text("#!/bin/sh\necho STUB_CMAKE_RAN \"$@\"\n")
        stub.chmod(0o755)
        r = self._run(["cmake", "--build", str(d)], path_prefix=stub_dir)
        self.assertNotIn("ABORT", r.stderr, r.stdout + r.stderr)
        self.assertNotIn("not configured", r.stderr, r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
