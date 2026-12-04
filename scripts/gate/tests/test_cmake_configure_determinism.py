"""fix #2293 — every script that configures a build tree spelled its own cmake
command, so a lane's tree and the gate's tree could be configured differently.

THE DEFECT (issue #2293). `scripts/agent_check.sh`, `scripts/gate.sh`,
`scripts/shared_build.sh` and `scripts/asan_sweep.sh` each configured with
their own spelling of

    cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

In a FRESH worktree (no CMake cache) that picks CMake's DEFAULT generator —
Unix Makefiles on this box — while the repo's own CMakePresets.json declares
Ninja, and the four spellings could drift apart. The build type was already
pinned (#3013); the GENERATOR was not, and the generator decides whether
CMake re-globs the test sources: tests/CMakeLists.txt says CONFIGURE_DEPENDS
is reliable under the Ninja preset, so under Makefiles a NEW test .cpp could
go unnoticed in a worktree — exactly the failure mode gate.sh's explicit
reconfigure step exists to prevent.

THE FIX: scripts/cmake_configure.sh — ONE place where the configure settings
are written down (generator, build type, toolchain), sourced by all four
sites. The settings MIRROR CMakePresets.json's `default` configure preset,
so the preset and the scripts cannot drift.

HOW THE PIN WORKS. The helper is a shell function, so the test SOURCES it
under bash and reads back the argument vector it produces — no cmake, no
build, no compiler: the gate's selftest phase must stay build-free (a
`cmake` process is a "builder" to scripts/no_builders.sh, which is the
gate's zero-builders precondition). The rows:

  1. two different build dirs produce the SAME argument vector apart from
     the paths — the "same cache variables everywhere" claim;
  2. a FRESH tree pins the generator, the build type and the toolchain;
  3. an EXISTING cache keeps its generator (CMake REFUSES to change the
     generator of a configured tree) but still pins the build type;
  4. the helper's settings EQUAL CMakePresets.json's `default` preset — the
     drift pin between the preset and the scripts;
  5. NO script configures a build tree outside the helper — the drift pin
     that keeps (1) true as the tree grows. The two RELEASE scripts are
     exempt and say why: they build a release tree (Release, a static or musl
     toolchain), which is a different build by design.

Stdlib only (json/re/subprocess/tempfile/unittest) — no build, no cmake, no
bezelc. Runs inside the #3415 gate-selftest phase
(`python3 -m unittest discover -s scripts/gate/tests`).
"""

import json
import os
import pathlib
import re
import subprocess
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
HELPER = SCRIPTS / "cmake_configure.sh"
PRESETS = SCRIPTS.parent / "CMakePresets.json"

# The release trees are a DIFFERENT build by design (Release, a static or musl
# toolchain), so they configure themselves and are not covered by the shared
# lane/gate settings.
EXEMPT = {
    "cmake_configure.sh",      # the helper itself
    "release_static.sh",       # a Release tree, static runtime
    "release_musl_bezelc.sh",  # a Release tree, musl toolchain
}

# A cmake invocation that CONFIGURES a build tree. The match must not sit
# inside a quoted string: scripts/run-tests.sh prints the command as a HINT
# to the user, and that is not an invocation.
_INVOKE = re.compile(r"cmake\s+(?:-S\b|-B\b|--preset\b)")


def _inside_string(text):
    """True when `text` ends inside a quoted string (an odd number of
    quotes). Used to tell an invocation from a quoted HINT."""
    return text.count('"') % 2 == 1 or text.count("'") % 2 == 1


def _sh(script, timeout=30):
    proc = subprocess.run(["bash", "-c", script], capture_output=True,
                          text=True, timeout=timeout)
    return proc


def _helper_settings():
    """The helper's canonical settings, read by sourcing it."""
    proc = _sh('. "%s"\n'
               'printf "%%s\\n" "$BEZEL_CMAKE_GENERATOR" "$BEZEL_CMAKE_BUILD_TYPE" '
               '"$BEZEL_CMAKE_C_COMPILER" "$BEZEL_CMAKE_CXX_COMPILER"\n' % HELPER)
    if proc.returncode != 0:
        raise AssertionError("sourcing %s failed: %r" % (HELPER, proc.stderr))
    lines = proc.stdout.splitlines()
    if len(lines) != 4:
        raise AssertionError("%s must define the four canonical settings; got %r"
                             % (HELPER, lines))
    return dict(zip(("generator", "build_type", "c_compiler", "cxx_compiler"),
                    lines))


def _args(src, bdir):
    """The cmake argument vector the helper produces for (src, bdir)."""
    proc = _sh('. "%s"\n'
               'bezel_cmake_configure_args "%s" "%s"\n'
               'printf "%%s\\n" "${BEZEL_CMAKE_CONFIGURE_ARGS[@]}"\n'
               % (HELPER, src, bdir))
    if proc.returncode != 0:
        raise AssertionError("bezel_cmake_configure_args failed: %r" % proc.stderr)
    return proc.stdout.splitlines()


def _without_paths(args):
    """The argument vector with the source/build paths removed — the part
    that must be identical for every build dir."""
    out = []
    skip = False
    for a in args:
        if skip:
            skip = False
            continue
        if a in ("-S", "-B"):
            skip = True
            continue
        out.append(a)
    return out


class SameSettingsEverywhereTest(unittest.TestCase):
    """Two build dirs are configured the same way."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="cmake-configure-")
        self.src = os.path.join(self.tmp, "src")
        os.makedirs(self.src)

    def tearDown(self):
        import shutil
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_two_build_dirs_get_the_same_settings(self):
        """The only difference between two build dirs' args is the path."""
        a = _args(self.src, os.path.join(self.tmp, "b1"))
        b = _args(self.src, os.path.join(self.tmp, "b2"))
        self.assertEqual(_without_paths(a), _without_paths(b),
                         "two build dirs must be configured identically; "
                         "args differ: %r vs %r" % (a, b))

    def test_fresh_tree_pins_generator_build_type_and_toolchain(self):
        """A fresh tree gets the generator, the build type and the compilers."""
        args = _args(self.src, os.path.join(self.tmp, "fresh"))
        s = _helper_settings()
        self.assertIn("-G", args, "the generator must be pinned: %r" % args)
        self.assertEqual(args[args.index("-G") + 1], s["generator"],
                         "the pinned generator must be the canonical one")
        self.assertIn("-DCMAKE_BUILD_TYPE=%s" % s["build_type"], args,
                      "the build type must be pinned (#3013): %r" % args)
        self.assertIn("-DCMAKE_C_COMPILER=%s" % s["c_compiler"], args,
                      "the C compiler must be pinned: %r" % args)
        self.assertIn("-DCMAKE_CXX_COMPILER=%s" % s["cxx_compiler"], args,
                      "the C++ compiler must be pinned: %r" % args)

    def test_existing_cache_keeps_its_generator(self):
        """A configured tree keeps its generator; the build type stays pinned."""
        bdir = os.path.join(self.tmp, "configured")
        os.makedirs(bdir)
        with open(os.path.join(bdir, "CMakeCache.txt"), "w") as f:
            f.write("CMAKE_BUILD_TYPE:STRING=RelWithDebInfo\n")
        args = _args(self.src, bdir)
        s = _helper_settings()
        self.assertNotIn("-G", args,
                         "CMake REFUSES to change the generator of a configured "
                         "tree, so -G must not be passed for one: %r" % args)
        self.assertIn("-DCMAKE_BUILD_TYPE=%s" % s["build_type"], args,
                      "the build type must still be pinned: %r" % args)


class PresetAgreementTest(unittest.TestCase):
    """The helper's settings are the preset's settings."""

    def test_helper_matches_the_default_preset(self):
        """CMakePresets.json's `default` preset == the helper's settings."""
        with open(PRESETS) as f:
            presets = json.load(f)
        default = None
        for p in presets.get("configurePresets", []):
            if p.get("name") == "default":
                default = p
        self.assertIsNotNone(default,
                             "CMakePresets.json must keep a `default` configure "
                             "preset")
        s = _helper_settings()
        self.assertEqual(default.get("generator"), s["generator"],
                         "the preset's generator and the helper's must agree")
        cv = default.get("cacheVariables", {})
        self.assertEqual(cv.get("CMAKE_BUILD_TYPE"), s["build_type"],
                         "the preset's build type and the helper's must agree")
        self.assertEqual(cv.get("CMAKE_C_COMPILER"), s["c_compiler"],
                         "the preset's C compiler and the helper's must agree")
        self.assertEqual(cv.get("CMAKE_CXX_COMPILER"), s["cxx_compiler"],
                         "the preset's C++ compiler and the helper's must agree")


class NoStrayConfigureTest(unittest.TestCase):
    """No script configures a build tree outside the helper."""

    def _scripts(self):
        for p in sorted(SCRIPTS.rglob("*.sh")):
            if p.name in EXEMPT:
                continue
            yield p

    def test_no_script_configures_outside_the_helper(self):
        """Every cmake configure goes through scripts/cmake_configure.sh."""
        offenders = []
        for p in self._scripts():
            for i, line in enumerate(p.read_text().splitlines(), 1):
                stripped = line.lstrip()
                if stripped.startswith("#"):
                    continue
                m = _INVOKE.search(line)
                if not m:
                    continue
                if _inside_string(line[:m.start()]):
                    continue        # a quoted HINT, not an invocation
                offenders.append("%s:%d: %s" % (p.name, i, stripped))
        self.assertEqual(offenders, [],
                         "these scripts configure a build tree with their own "
                         "spelling — route them through "
                         "scripts/cmake_configure.sh (#2293):\n  %s"
                         % "\n  ".join(offenders))


if __name__ == "__main__":
    unittest.main()
