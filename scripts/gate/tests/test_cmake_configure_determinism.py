"""fix #2293 — every script that configures a build tree spelled its own cmake
command, so a lane's tree and the gate's tree could be configured differently.

THE DEFECT (issue #2293). `scripts/agent_check.sh`, `scripts/gate.sh`,
`scripts/shared_build.sh` and `scripts/asan_sweep.sh` each configured with
their own spelling of the RETIRED command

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
are written down (generator, build type, toolchain), sourced by all five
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
     that keeps (1) true as the tree grows.

fix #10292 — THE PIN WAS BLIND IN THREE PLACES. Row 5 is the drift pin, and
it could not see a configure site in either of these shapes:

  a. A QUOTED STRING. The pin skipped a match inside a quoted string, on the
     reasoning that "scripts/run-tests.sh prints the command as a HINT to the
     user, and that is not an invocation". But a hint IS the drift: a human
     copy-pastes it, and the tree they get is then a DIFFERENT build from the
     gate's. Three live sites taught a stale spelling that way:
     scripts/dev_heavy.sh's "Or configure it" abort hint (the #10292 site),
     scripts/run-tests.sh's "configure first" hint, and
     scripts/check_dangling_capture.py's "no compile database" hint. The
     exemption is GONE: every literal configure spelling is drift, wherever it
     sits.
  b. A NON-SHELL FILE. The scan set was `*.sh`, so a configure site in a
     PYTHON script was invisible — which is exactly how
     scripts/check_dangling_capture.py's hint survived. The scan set is now
     EVERY script under scripts/, whatever its language.

The sites that taught a stale spelling now COMPOSE their command from the
helper (scripts/cmake_configure.sh grew `bezel_cmake_configure_cmd` for
exactly that), so no script spells a configure of its own and the pin can be
total over the scan set.

What the pin still does not see, and why that is not a blind spot:
  * scripts/gate/tests/ — the gate's own self-test corpus. Its command
    strings are DATA (the build-guard hook's classifier is FED "cmake -S . -B
    build" as an input), and the pin itself lives there.

What the pin still does not see, and why that is not a blind spot:
  * PROSE — a `#` comment and a Python docstring. Neither is a command, and
    a comment cannot be copy-pasted as one without the reader deliberately
    lifting it out of its prose. (A runtime string IS a command: a human
    copy-pastes it. That is the difference, and it is why the quoted-string
    exemption is gone.)

Stdlib only (json/re/subprocess/tempfile/unittest) — no build, no cmake, no
bezelc. Runs inside the #3415 gate-selftest phase
(`python3 -m unittest discover -s scripts/gate/tests`).
"""

import ast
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
# lane/gate settings. Paths are relative to SCRIPTS.
EXEMPT = {
    "cmake_configure.sh",      # the helper itself
    "release_static.sh",       # a Release tree, static runtime
    "release_musl_bezelc.sh",  # a Release tree, musl toolchain
}

# The gate's own self-test corpus. Its command strings are DATA — the
# build-guard hook's classifier is FED "cmake -S . -B build" as an input, and
# the pin itself lives here — not configure invocations.
EXEMPT_DIRS = ("gate/tests",)

# The scan set: EVERY script under scripts/, whatever its language. It used
# to be `*.sh` only, so a configure site in a PYTHON script was invisible
# (#10292: scripts/check_dangling_capture.py's hint). A file with no suffix
# counts as a script when it starts with a shebang (scripts/hooks/*).
SCRIPT_SUFFIXES = (".sh", ".bash", ".py", ".js", ".mjs", ".pl", ".rb")

# A cmake invocation of any spelling: `cmake`, `cmake3`, `"cmake"`, `$CMAKE`.
_CMAKE_WORD = re.compile(r"(?<![\w.-])(?:cmake[0-9]*|CMAKE(?:_CMD|_BIN)?)(?![\w-])")

# A CONFIGURE flag. -S/-B/--preset name the source and the build tree; -G
# names the generator; the -DCMAKE_* spellings are settings this repo pins.
# Any of them on a line that names a cmake is a CONFIGURE that spells its own
# settings.
#
# The flag need NOT be the first cmake argument: `cmake -G Ninja -S .` is a
# configure too, and the old regex (which demanded -S/-B/--preset right
# after `cmake`) could not see it.
_CONFIGURE_FLAG = re.compile(
    r"(?:^|\s)(?:"
    r"-S(?=[\s=\"']|$)"
    r"|-B(?=[\s=\"']|$)"
    r"|--preset(?=[\s=\"']|$)"
    r"|-G(?=[\s=\"']|$)"
    r"|-DCMAKE_BUILD_TYPE="
    r"|-DCMAKE_C_COMPILER="
    r"|-DCMAKE_CXX_COMPILER="
    r")")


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


def _cmd(src, bdir):
    """The one-line configure COMMAND the helper composes for (src, bdir)."""
    proc = _sh('. "%s"\n'
               'bezel_cmake_configure_cmd "%s" "%s"\n' % (HELPER, src, bdir))
    if proc.returncode != 0:
        raise AssertionError("bezel_cmake_configure_cmd failed: %r" % proc.stderr)
    return proc.stdout.strip()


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


def _is_script(path):
    """True when `path` is a script the pin must look at."""
    if path.suffix in SCRIPT_SUFFIXES:
        return True
    try:
        with path.open("rb") as fh:
            return fh.read(2) == b"#!"
    except OSError:
        return False


def _prose_lines(text):
    """Line numbers of `text` that are PROSE, not a command.

    PROSE is a `#` comment (shell or Python) and a Python DOCSTRING. Neither
    is a command, and a comment cannot be copy-pasted as one without the
    reader deliberately lifting it out of its prose.

    Everything else — a runtime string, a heredoc, a shell array, a Python
    expression — is a COMMAND the reader might copy, and the pin sees it.
    """
    out = set()
    for i, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("#"):
            out.add(i)
    try:
        tree = ast.parse(text)
    except SyntaxError:
        return out
    for node in ast.walk(tree):
        if not isinstance(node, (ast.Module, ast.ClassDef, ast.FunctionDef,
                                 ast.AsyncFunctionDef)):
            continue
        body = getattr(node, "body", None) or []
        if not body:
            continue
        first = body[0]
        if not isinstance(first, ast.Expr):
            continue
        if not isinstance(first.value, (ast.Constant, ast.JoinedStr)):
            continue
        if isinstance(first.value, ast.Constant) and \
                not isinstance(first.value.value, str):
            continue
        end = getattr(first, "end_lineno", None) or first.lineno
        for ln in range(first.lineno, end + 1):
            out.add(ln)
    return out


def _under(rel, prefix):
    """True when the relative path `rel` is under the directory `prefix`."""
    parts = prefix.split("/")
    return rel.parts[:len(parts)] == tuple(parts)


def find_stray_configures(root, exempt_files=(), exempt_dirs=()):
    """Every script under `root` that spells a configure command of its own.

    Returns one "<path>:<lineno>: <line>" string per offending line, with
    `path` relative to `root`. `root` is normally SCRIPTS; the parameter
    exists so the pin's own blindness can be tested on a fixture tree
    (#10292).

    A line is offending when it names a cmake AND carries a configure flag.
    The quoted-string exemption the pin used to have is GONE: a hint is a
    drift, because a human copy-pastes it.
    """
    root = pathlib.Path(root)
    offenders = []
    for p in sorted(root.rglob("*")):
        if not p.is_file() or "__pycache__" in p.parts:
            continue
        if not _is_script(p):
            continue
        rel = p.relative_to(root)
        if rel.as_posix() in exempt_files:
            continue
        if any(_under(rel, d) for d in exempt_dirs):
            continue
        try:
            text = p.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        prose = _prose_lines(text)
        for i, line in enumerate(text.splitlines(), 1):
            if i in prose:
                continue        # prose is not a command
            if not _CMAKE_WORD.search(line):
                continue
            if not _CONFIGURE_FLAG.search(line):
                continue
            offenders.append("%s:%d: %s" % (rel.as_posix(), i, line.strip()))
    return offenders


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


class ComposedCommandTest(unittest.TestCase):
    """`bezel_cmake_configure_cmd` composes the ONE configure command.

    This is what a script that must TELL A HUMAN how to configure a tree
    prints, instead of spelling a cmake command of its own (#10292).
    """

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="cmake-configure-cmd-")
        self.src = os.path.join(self.tmp, "src")
        os.makedirs(self.src)

    def tearDown(self):
        import shutil
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_a_fresh_tree_composes_the_declared_build(self):
        """A fresh tree's command carries the generator and the toolchain."""
        cmd = _cmd(self.src, os.path.join(self.tmp, "fresh"))
        s = _helper_settings()
        self.assertTrue(cmd.startswith("cmake "), cmd)
        self.assertIn("-G %s" % s["generator"], cmd,
                      "a fresh tree must be configured with the declared "
                      "generator: %s" % cmd)
        self.assertIn("-DCMAKE_BUILD_TYPE=%s" % s["build_type"], cmd, cmd)
        self.assertIn("-DCMAKE_C_COMPILER=%s" % s["c_compiler"], cmd, cmd)
        self.assertIn("-DCMAKE_CXX_COMPILER=%s" % s["cxx_compiler"], cmd, cmd)

    def test_a_warm_tree_composes_no_generator(self):
        """A configured tree keeps its generator: no -G in its command."""
        bdir = os.path.join(self.tmp, "configured")
        os.makedirs(bdir)
        with open(os.path.join(bdir, "CMakeCache.txt"), "w") as f:
            f.write("CMAKE_BUILD_TYPE:STRING=RelWithDebInfo\n")
        cmd = _cmd(self.src, bdir)
        self.assertNotIn("-G ", cmd,
                         "a warm tree must not be re-generated: %s" % cmd)
        self.assertIn("-DCMAKE_BUILD_TYPE=", cmd, cmd)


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

    def test_no_script_configures_outside_the_helper(self):
        """Every cmake configure goes through scripts/cmake_configure.sh."""
        offenders = find_stray_configures(SCRIPTS, EXEMPT, EXEMPT_DIRS)
        self.assertEqual(offenders, [],
                         "these scripts configure a build tree with their own "
                         "spelling — route them through "
                         "scripts/cmake_configure.sh (#2293):\n  %s"
                         % "\n  ".join(offenders))

    def test_a_quoted_configure_is_still_a_configure(self):
        """A configure inside a quoted string is a configure (#10292).

        The pin used to skip quoted strings, on the reasoning that a hint is
        not an invocation. It is: a human copy-pastes the hint, and the tree
        they get is a different build from the gate's.
        """
        with tempfile.TemporaryDirectory(prefix="cmake-quoted-") as tmp:
            p = pathlib.Path(tmp) / "hint.sh"
            p.write_text('#!/bin/sh\necho "  Or configure it: cmake -S . -B build '
                         '-DCMAKE_BUILD_TYPE=RelWithDebInfo"\n')
            offenders = find_stray_configures(tmp)
            self.assertEqual(len(offenders), 1,
                             "a configure inside a quoted string must be "
                             "reported: %r" % offenders)

    def test_a_configure_in_a_python_script_is_a_configure(self):
        """A configure in a .py script is a configure (#10292).

        The pin's scan set used to be `*.sh` only, so scripts/
        check_dangling_capture.py's hint was invisible to it.
        """
        with tempfile.TemporaryDirectory(prefix="cmake-python-") as tmp:
            p = pathlib.Path(tmp) / "checker.py"
            p.write_text("#!/usr/bin/env python3\n"
                         "print('run `cmake -S . -B build` first')\n")
            offenders = find_stray_configures(tmp)
            self.assertEqual(len(offenders), 1,
                             "a configure in a .py script must be reported: %r"
                             % offenders)

    def test_a_configure_in_a_script_without_a_suffix_is_a_configure(self):
        """A configure in a suffix-less script is a configure (#10292).

        scripts/hooks/post-checkout and scripts/hooks/pre-commit have no file
        extension; they are scripts because they start with a shebang.
        """
        with tempfile.TemporaryDirectory(prefix="cmake-nosuffix-") as tmp:
            p = pathlib.Path(tmp) / "post-checkout"
            p.write_text("#!/usr/bin/env bash\necho 'cmake -S . -B build'\n")
            offenders = find_stray_configures(tmp)
            self.assertEqual(len(offenders), 1,
                             "a configure in a suffix-less script must be "
                             "reported: %r" % offenders)

    def test_a_build_is_not_a_configure(self):
        """`cmake --build` is a build, not a configure: it must not be flagged."""
        with tempfile.TemporaryDirectory(prefix="cmake-build-") as tmp:
            p = pathlib.Path(tmp) / "build.sh"
            p.write_text('#!/bin/sh\ncmake --build "$BUILD_DIR" -j4 '
                         '--target bezelc\n')
            self.assertEqual(find_stray_configures(tmp), [],
                             "a build is not a configure")


if __name__ == "__main__":
    unittest.main()
