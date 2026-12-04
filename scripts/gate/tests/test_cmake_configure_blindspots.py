"""fix #10292 — the configure drift pin was BLIND in three places, and the
three sites it could not see taught a stale configure spelling.

THE DEFECT. scripts/gate/tests/test_cmake_configure_determinism.py pins that
NO script configures a build tree outside scripts/cmake_configure.sh. It was
blind in three places, and each of them was LIVE:

  1. scripts/dev_heavy.sh's "Or configure it" abort hint (#10292 itself) —
     the spelling sat inside a quoted string, and the pin skipped quoted
     strings.
  2. scripts/run-tests.sh's "configure first" hint — same quoted-string
     blind spot. It pinned the C++ compiler but NOT the build type, NOT the
     generator and NOT the C compiler.
  3. scripts/check_dangling_capture.py's "no compile database" hint — the
     pin's scan set was `*.sh` only, so a PYTHON script was invisible to it
     even before the quoted-string rule. It pinned NOTHING at all.

All three teach the operator a DIFFERENT build from the gate's: the retired
spelling pins the build type only, so a tree configured from it lands on
CMake's DEFAULT generator (Unix Makefiles on this box) instead of the repo's
declared Ninja — and the run-tests.sh spelling, which pins no build type at
all, cannot produce a tree at all (CMakeLists.txt REFUSES an unpinned build
type, #3013).

THE FIX. The three sites no longer SPELL a configure: they COMPOSE it from
scripts/cmake_configure.sh, which grew `bezel_cmake_configure_cmd` for
exactly that purpose. The settings are written down in ONE place, so a hint
cannot drift from it.

THE ROWS HERE. Each one runs the site and asserts that what it prints is the
repo's DECLARED build — read from CMakePresets.json's `default` preset, not
hardcoded, so the rows cannot drift from the preset either. Every row is RED
without the fix: on the base, each site prints a spelling that carries no
generator and no toolchain.

Stdlib only — no cmake, no compiler, no build: the gate's selftest phase must
stay build-free (a `cmake` process is a "builder" to scripts/no_builders.sh).
"""
import json
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
REPO = SCRIPTS.parent
PRESETS = REPO / "CMakePresets.json"

# A literal configure spelling: `cmake` followed by a configure flag. The
# retired spelling and the canonical one BOTH look like this — which is why
# the rows below assert on the SETTINGS the hint carries, not on its shape.
SPELLS_A_CONFIGURE = re.compile(r"cmake[0-9]*\s+(?:-S\b|-B\b|--preset\b)")


def _declared_build():
    """CMakePresets.json's `default` preset: the repo's declared build."""
    with open(PRESETS) as f:
        presets = json.load(f)
    default = None
    for p in presets.get("configurePresets", []):
        if p.get("name") == "default":
            default = p
    if default is None:
        raise AssertionError("CMakePresets.json must keep a `default` preset")
    cv = default.get("cacheVariables", {})
    return {
        "generator": default.get("generator"),
        "build_type": cv.get("CMAKE_BUILD_TYPE"),
        "c_compiler": cv.get("CMAKE_C_COMPILER"),
        "cxx_compiler": cv.get("CMAKE_CXX_COMPILER"),
    }


def _assert_declared_build(case, text, what):
    """The text must carry the repo's declared generator, build type and
    toolchain — i.e. it must be the ONE configure command, not a spelling of
    its own."""
    d = _declared_build()
    for key, flag in (("generator", "-G "), ("build_type", "-DCMAKE_BUILD_TYPE="),
                      ("c_compiler", "-DCMAKE_C_COMPILER="),
                      ("cxx_compiler", "-DCMAKE_CXX_COMPILER=")):
        want = flag + str(d[key])
        case.assertIn(want, text,
                       "%s must carry the repo's declared %s (%s):\n%s"
                       % (what, key, want, text))


class DevHeavyHintTest(unittest.TestCase):
    """dev_heavy.sh's "Or configure it" hint must be the repo's command."""

    def test_the_abort_hint_is_the_repo_configure_command(self):
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="dev-heavy-hint-"))
        try:
            build = tmp / "build"
            build.mkdir()
            env = dict(os.environ)
            env["BEZEL_ALLOW_TMPFS_CCACHE"] = "1"   # the unrelated tmpfs guard
            env["BEZEL_JOBSERVER"] = "off"
            for k in ("MAKEFLAGS", "CMAKE_BUILD_PARALLEL_LEVEL"):
                env.pop(k, None)
            r = subprocess.run([str(SCRIPTS / "dev_heavy.sh"), "build", "cmake",
                                "--build", str(build)],
                               capture_output=True, text=True, env=env,
                               timeout=120)
            self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
            _assert_declared_build(self, r.stderr,
                                   "dev_heavy.sh's configure hint")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class RunTestsHintTest(unittest.TestCase):
    """run-tests.sh's "configure first" hint must be the repo's command."""

    def test_the_missing_build_dir_hint_is_the_repo_configure_command(self):
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="run-tests-hint-"))
        try:
            missing = tmp / "no-such-build"
            env = dict(os.environ)
            env["BUILD_DIR"] = str(missing)
            r = subprocess.run([str(SCRIPTS / "run-tests.sh")],
                               capture_output=True, text=True, env=env,
                               cwd=str(tmp), timeout=120)
            self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
            _assert_declared_build(self, r.stderr,
                                   "run-tests.sh's configure hint")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class DanglingCaptureHintTest(unittest.TestCase):
    """check_dangling_capture.py's hint must be the repo's command.

    The script computes ROOT from its own path, so the row runs it from a
    THROWAWAY tree: the script and the helper are copied into <tmp>/scripts/,
    so <tmp>/build/compile_commands.json does not exist and the error path
    fires. Nothing in the real tree is touched.
    """

    def test_the_no_compile_database_hint_is_the_repo_configure_command(self):
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="dangling-hint-"))
        try:
            scripts = tmp / "scripts"
            scripts.mkdir()
            shutil.copy2(SCRIPTS / "check_dangling_capture.py", scripts)
            shutil.copy2(SCRIPTS / "cmake_configure.sh", scripts)
            r = subprocess.run([os.environ.get("PYTHON", "python3"),
                                str(scripts / "check_dangling_capture.py")],
                               capture_output=True, text=True, timeout=120)
            self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
            self.assertIn("no compile database", r.stderr, r.stdout + r.stderr)
            _assert_declared_build(self, r.stderr,
                                   "check_dangling_capture.py's configure hint")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class NoSiteSpellsItsOwnConfigureTest(unittest.TestCase):
    """No hint site may SPELL a configure: it must compose one.

    This is the positive control for the rows above: they assert that the
    hint CARRIES the declared build, this asserts that no site spells a
    configure command of its own — which is what made the pin blind in the
    first place.
    """

    SITES = ("dev_heavy.sh", "run-tests.sh", "check_dangling_capture.py")

    def test_no_hint_site_spells_a_configure_command(self):
        offenders = []
        for name in self.SITES:
            p = SCRIPTS / name
            text = p.read_text(encoding="utf-8", errors="replace")
            for i, line in enumerate(text.splitlines(), 1):
                if SPELLS_A_CONFIGURE.search(line):
                    offenders.append("%s:%d: %s" % (name, i, line.strip()))
        self.assertEqual(offenders, [],
                         "these sites SPELL a configure command; they must "
                         "COMPOSE one from scripts/cmake_configure.sh "
                         "(#10292):\n  %s" % "\n  ".join(offenders))


if __name__ == "__main__":
    unittest.main()
