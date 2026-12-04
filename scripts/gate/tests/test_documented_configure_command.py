"""fix #10297 — the DOCUMENTED build command failed, and four sites outside
`scripts/` taught a retired configure spelling.

THE DEFECT (#10297). `scripts/gate/tests/test_cmake_configure_determinism.py`
pins that every script configures a build tree through
`scripts/cmake_configure.sh` (#2293). Its scan set is `scripts/`, so four live
sites OUTSIDE that scope still taught a stale configure spelling — and the two
that matter most are the commands a new contributor is told to run:

  * `README.md` "From source" and `CONTRIBUTING.md` "Building" said
        cmake -B build -DCMAKE_CXX_COMPILER=clang++
    which pins NO build type, so `CMakeLists.txt`'s #3013 guard REFUSES it.
    MEASURED (rev-n26, and re-measured here): rc=1, "CMAKE_BUILD_TYPE is not
    set". The first thing a new contributor is told to do did not work.
  * `CMakeLists.txt`'s own #3013 error message spelled
        cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
    which pins the build type and NOT the generator, so a tree configured from
    the message lands on CMake's DEFAULT generator (Unix Makefiles) instead of
    the repo's declared Ninja: a DIFFERENT build from the gate's.
  * `tests/run_parallel.sh`'s "configure first" hint spelled the same retired
    command.

THE FIX. All four sites now state or compose the repo's canonical configure
command, and the command they state is the repo's DECLARED build: the
`CMakePresets.json` configure preset whose settings ARE
`scripts/cmake_configure.sh`'s. The canonical command is therefore DERIVED
here from the helper and the preset — never hardcoded — so these rows cannot
drift from the source of truth they protect.

THE PIN QUESTION (#10297 asked the coordinator to decide). The drift pin's
scan set was NOT extended to the docs, and that is the point of this file:
the pin's rule is "no script SPELLS a configure"; a markdown file legitimately
STATES one, so extending the scan set would flag the canonical command
itself — a manufactured false positive, and rev-n26 measured that the pin's
exemption set is exactly two justified classes that must not grow. Instead
these rows pin the DOCUMENTED command specifically: every configure spelling
in the four sites must BE the canonical one, and the canonical one must
actually configure a tree.

WHAT IS BUILD-FREE AND WHAT IS NOT. The rows that read files and run bash are
build-free (the gate's selftest phase must stay free of compilers). The three
rows that actually configure a tree run `cmake` against a THROWAWAY build
directory and build nothing: `cmake` is already spawned by
`scripts/gate/tests/test_lane_setup_configure.py` in this same corpus.
"""

import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
REPO = SCRIPTS.parent
HELPER = SCRIPTS / "cmake_configure.sh"
PRESETS = REPO / "CMakePresets.json"

README = REPO / "README.md"
CONTRIBUTING = REPO / "CONTRIBUTING.md"
CMAKE_LISTS = REPO / "CMakeLists.txt"
RUN_PARALLEL = REPO / "tests" / "run_parallel.sh"
DANGLING = SCRIPTS / "check_dangling_capture.py"

# The four live sites of #10297, outside the drift pin's scan set.
DOC_SITES = (README, CONTRIBUTING, CMAKE_LISTS, RUN_PARALLEL)

# A line that NAMES cmake. `cmake`, `cmake3`.
_NAMES_CMAKE = re.compile(r"(?<![\w.-])cmake[0-9]*(?![\w-])")

# A CONFIGURE flag: -S/-B name the source and the build tree, --preset names
# the declared build, -G names the generator, and the -DCMAKE_* spellings are
# the settings this repo pins.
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


def _helper_settings():
    """The helper's canonical settings, read by sourcing it."""
    proc = subprocess.run(
        ["bash", "-c",
         '. "$1"\n'
         'printf "%s\\n" "$BEZEL_CMAKE_GENERATOR" "$BEZEL_CMAKE_BUILD_TYPE" '
         '"$BEZEL_CMAKE_C_COMPILER" "$BEZEL_CMAKE_CXX_COMPILER"\n',
         "helper-settings", str(HELPER)],
        capture_output=True, text=True, timeout=60)
    if proc.returncode != 0:
        raise AssertionError("sourcing %s failed: %r" % (HELPER, proc.stderr))
    lines = proc.stdout.splitlines()
    if len(lines) != 4:
        raise AssertionError("%s must define the four canonical settings; got %r"
                             % (HELPER, lines))
    return dict(zip(("generator", "build_type", "c_compiler", "cxx_compiler"),
                    lines))


def _declared_preset():
    """The configure preset whose settings ARE the helper's settings.

    `scripts/cmake_configure.sh` MIRRORS the repo's declared build — the
    `CMakePresets.json` configure preset — and
    test_cmake_configure_determinism.py pins that equality. So the preset
    found here IS the canonical build, and naming it is how a site states the
    canonical command without spelling the settings out.
    """
    s = _helper_settings()
    with open(PRESETS) as fh:
        presets = json.load(fh)
    for p in presets.get("configurePresets", []):
        cv = p.get("cacheVariables", {})
        if (p.get("generator") == s["generator"]
                and cv.get("CMAKE_BUILD_TYPE") == s["build_type"]
                and cv.get("CMAKE_C_COMPILER") == s["c_compiler"]
                and cv.get("CMAKE_CXX_COMPILER") == s["cxx_compiler"]):
            return p["name"]
    raise AssertionError("CMakePresets.json has NO configure preset whose "
                         "settings are the helper's: %r" % (s,))


def _canonical_command():
    """The repo's canonical configure command, derived — never hardcoded."""
    return "cmake --preset %s" % _declared_preset()


def _configure_lines(text):
    """The lines of `text` that SPELL a configure command.

    A line spells a configure when it names cmake AND carries a configure
    flag. PROSE is not a command: a `#` comment talks about a configure, and
    a reader does not copy a comment out of its prose without deliberately
    lifting it out. (The drift pin makes the same distinction; see
    test_cmake_configure_determinism.py's _prose_lines.) Everything else — a
    runtime string, a message, a code block — is a command a reader might
    copy, and those are seen.
    """
    out = []
    for i, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("#"):
            continue
        if not _NAMES_CMAKE.search(line):
            continue
        if not _CONFIGURE_FLAG.search(line):
            continue
        out.append((i, line))
    return out


def _command_text(line):
    """The command in `line`, without a trailing `#` comment."""
    cut = line.find(" #")
    if cut >= 0:
        line = line[:cut]
    return line.strip()


def _sh_fence_blocks(text):
    """The ```sh code blocks of a markdown file, as (lineno, text) pairs.

    A markdown document STATES commands; its prose TALKS about them. The
    command a document teaches lives in a code block, so that is where the
    scan looks — the same reason the drift pin treats a `#` comment and a
    Python docstring as prose rather than as commands.
    """
    blocks = []
    in_block = False
    start = 0
    buf = []
    for i, line in enumerate(text.splitlines(), 1):
        stripped = line.strip()
        if not in_block:
            if stripped.startswith("```"):
                in_block = True
                start = i
                buf = []
            continue
        if stripped.startswith("```"):
            blocks.append((start, "\n".join(buf)))
            in_block = False
            continue
        buf.append(line)
    return blocks


def _redirect_build_dir(cmd, bdir):
    """`cmd` with its build tree pointed at `bdir`.

    A documented command may name its build tree with -B or leave it to the
    preset; both are handled, so the row configures a THROWAWAY tree and
    never touches the repo's own build/.
    """
    parts = shlex.split(cmd)
    out = []
    i = 0
    saw_b = False
    while i < len(parts):
        p = parts[i]
        if p == "-B" and i + 1 < len(parts):
            out += ["-B", bdir]
            saw_b = True
            i += 2
            continue
        out.append(p)
        i += 1
    if not saw_b:
        out += ["-B", bdir]
    return out


def _documented_commands(md_path):
    """Every configure command a markdown file teaches, in its code blocks."""
    text = md_path.read_text(encoding="utf-8")
    out = []
    for start, block in _sh_fence_blocks(text):
        for i, line in enumerate(block.splitlines(), start + 1):
            if _NAMES_CMAKE.search(line) and _CONFIGURE_FLAG.search(line):
                out.append((i, _command_text(line)))
    return out


def _assert_declared_build(case, text, what):
    """`text` must carry the repo's DECLARED build.

    The settings are read from the helper, so the row cannot drift from the
    source of truth. A command that NAMES the declared preset is accepted as
    well: naming the preset IS stating the declared build, because the
    preset's settings are the helper's (pinned by
    test_cmake_configure_determinism.py).
    """
    s = _helper_settings()
    named_preset = _canonical_command()
    if named_preset in text:
        return
    for key, flag in (("generator", "-G "), ("build_type", "-DCMAKE_BUILD_TYPE="),
                      ("c_compiler", "-DCMAKE_C_COMPILER="),
                      ("cxx_compiler", "-DCMAKE_CXX_COMPILER=")):
        want = flag + str(s[key])
        case.assertIn(want, text,
                      "%s must carry the repo's declared %s (%s) or name the "
                      "declared preset (%s):\n%s"
                      % (what, key, want, named_preset, text))


class DocumentedCommandTest(unittest.TestCase):
    """README.md and CONTRIBUTING.md teach the canonical command."""

    def test_the_readme_teaches_the_canonical_command(self):
        """README.md's "From source" block must state the canonical command."""
        cmds = _documented_commands(README)
        self.assertTrue(cmds, "README.md must show how to build from source")
        canonical = _canonical_command()
        for lineno, line in cmds:
            self.assertIn(canonical, line,
                          "README.md:%d teaches a configure command of its own; "
                          "it must state the repo's canonical command (%s): %s"
                          % (lineno, canonical, line))

    def test_contributing_teaches_the_canonical_command(self):
        """CONTRIBUTING.md's "Building" block must state the canonical one."""
        cmds = _documented_commands(CONTRIBUTING)
        self.assertTrue(cmds, "CONTRIBUTING.md must show how to build")
        canonical = _canonical_command()
        for lineno, line in cmds:
            self.assertIn(canonical, line,
                          "CONTRIBUTING.md:%d teaches a configure command of its "
                          "own; it must state the repo's canonical command "
                          "(%s): %s" % (lineno, canonical, line))

    def test_the_documented_command_configures_a_tree(self):
        """The command README.md teaches must actually configure a tree.

        This is the row that pins the defect: on the base, README.md taught
        `cmake -B build -DCMAKE_CXX_COMPILER=clang++`, which CMakeLists.txt's
        #3013 guard REFUSES outright (rc=1, "CMAKE_BUILD_TYPE is not set"), so
        the documented build command did not work at all.
        """
        cmds = _documented_commands(README)
        self.assertTrue(cmds, "README.md must show how to build from source")
        canonical = _canonical_command()
        taught = [line for _, line in cmds if canonical in line]
        self.assertTrue(taught,
                        "README.md must teach the canonical command (%s)"
                        % canonical)
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="documented-cmd-"))
        try:
            bdir = str(tmp / "build")
            argv = _redirect_build_dir(taught[0], bdir)
            # The row must not touch the repo's OWN build tree, even if a
            # future cmake stopped honouring -B beside --preset: the mtime
            # of the repo's cache is checked afterwards, so a configure that
            # escaped into build/ is LOUD rather than silent.
            repo_cache = REPO / "build" / "CMakeCache.txt"
            before = repo_cache.stat().st_mtime_ns if repo_cache.exists() else None
            proc = subprocess.run(argv, cwd=str(REPO), capture_output=True,
                                  text=True, timeout=600)
            self.assertEqual(proc.returncode, 0,
                             "the command README.md documents must configure a "
                             "tree; it failed (rc=%d):\n%s\n%s"
                             % (proc.returncode, proc.stdout, proc.stderr))
            if before is not None:
                self.assertEqual(repo_cache.stat().st_mtime_ns, before,
                                 "the documented command must configure the "
                                 "THROWAWAY tree, not the repo's own build/")
            cache = (tmp / "build" / "CMakeCache.txt")
            self.assertTrue(cache.exists(),
                            "the documented command configured no cache")
            values = {}
            for line in cache.read_text(encoding="utf-8",
                                        errors="replace").splitlines():
                if ":" not in line:
                    continue
                k, _, v = line.partition(":")
                values[k] = v.split("=", 1)[1] if "=" in v else v
            s = _helper_settings()
            self.assertEqual(values.get("CMAKE_BUILD_TYPE"), s["build_type"],
                             "the documented command must configure the repo's "
                             "declared build type: %r" % values.get(
                                 "CMAKE_BUILD_TYPE"))
            self.assertEqual(values.get("CMAKE_GENERATOR"),
                             s["generator"],
                             "the documented command must configure the repo's "
                             "declared generator: %r"
                             % values.get("CMAKE_GENERATOR"))
            for key, cache_key in (("c_compiler", "CMAKE_C_COMPILER"),
                                   ("cxx_compiler", "CMAKE_CXX_COMPILER")):
                got = values.get(cache_key, "")
                self.assertTrue(
                    os.path.basename(got).startswith(s[key]),
                    "the documented command must configure the repo's declared "
                    "%s (%s): %r" % (key, s[key], got))
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class CmakeListsHintTest(unittest.TestCase):
    """CMakeLists.txt's #3013 error message names the canonical command."""

    def test_the_error_message_names_the_canonical_command(self):
        """A configure without a build type must point at the canonical one.

        The message is what a reader copies after hitting the error, so the
        command it teaches must be the repo's declared build. On the base it
        taught a spelling that pinned the build type and NOT the generator, so
        the tree it produced was a DIFFERENT build from the gate's.
        """
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="cmakelists-hint-"))
        try:
            proc = subprocess.run(
                ["cmake", "-S", str(REPO), "-B", str(tmp / "build")],
                capture_output=True, text=True, timeout=600)
            self.assertNotEqual(proc.returncode, 0,
                                "a configure without a build type must be "
                                "REFUSED (#3013):\n%s" % proc.stdout)
            err = proc.stderr + proc.stdout
            self.assertIn("CMAKE_BUILD_TYPE is not set", err, err)
            canonical = _canonical_command()
            self.assertIn(canonical, err,
                          "the #3013 error message must name the repo's "
                          "canonical configure command (%s):\n%s"
                          % (canonical, err))
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    def test_the_error_message_states_no_retired_spelling(self):
        """The message must not teach the retired spelling any more."""
        text = CMAKE_LISTS.read_text(encoding="utf-8")
        canonical = _canonical_command()
        for lineno, line in _configure_lines(text):
            self.assertIn(canonical, line,
                          "CMakeLists.txt:%d spells a configure command of its "
                          "own; it must name the repo's canonical command "
                          "(%s): %s" % (lineno, canonical, line.strip()))


class SuiteRunnerHintTest(unittest.TestCase):
    """tests/run_parallel.sh's "configure first" hint composes the canonical
    command."""

    def test_the_missing_manifest_hint_is_the_repo_configure_command(self):
        """The suite runner's hint must be the repo's canonical command.

        The script is copied into a THROWAWAY tree together with the helper
        it sources, so the "manifest not found" path fires and nothing in the
        real tree is touched.
        """
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="run-parallel-hint-"))
        try:
            (tmp / "tests").mkdir()
            (tmp / "scripts").mkdir()
            shutil.copy2(RUN_PARALLEL, tmp / "tests" / "run_parallel.sh")
            shutil.copy2(HELPER, tmp / "scripts" / "cmake_configure.sh")
            proc = subprocess.run(
                [str(tmp / "tests" / "run_parallel.sh")],
                capture_output=True, text=True, timeout=120)
            self.assertEqual(proc.returncode, 2, proc.stdout + proc.stderr)
            self.assertIn("manifest not found", proc.stderr,
                          proc.stdout + proc.stderr)
            _assert_declared_build(self, proc.stderr,
                                   "tests/run_parallel.sh's configure hint")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class DanglingCaptureFallbackTest(unittest.TestCase):
    """check_dangling_capture.py's fallback covers EVERY way the helper can
    fail — the claim it used to make and did not keep."""

    def test_a_missing_bash_does_not_replace_the_friendly_message(self):
        """With no bash on PATH the hint must still be the friendly message.

        The claim was "if that fails for any reason the hint falls back".
        It did not: with bash absent from PATH, subprocess.run raised
        FileNotFoundError and the operator got a traceback instead of the
        rc=2 message the message was for.
        """
        tmp = pathlib.Path(tempfile.mkdtemp(prefix="dangling-nobash-"))
        try:
            (tmp / "scripts").mkdir()
            shutil.copy2(DANGLING, tmp / "scripts" / "check_dangling_capture.py")
            shutil.copy2(HELPER, tmp / "scripts" / "cmake_configure.sh")
            env = dict(os.environ)
            env["PATH"] = str(tmp / "no-such-bin")
            proc = subprocess.run(
                [sys.executable,
                 str(tmp / "scripts" / "check_dangling_capture.py")],
                capture_output=True, text=True, env=env, timeout=120)
            out = proc.stdout + proc.stderr
            self.assertNotIn("Traceback", out,
                             "a missing bash must not produce a traceback:\n"
                             + out)
            self.assertEqual(proc.returncode, 2, out)
            self.assertIn("no compile database", out, out)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class NoSiteSpellsItsOwnConfigureTest(unittest.TestCase):
    """No site outside `scripts/` may spell a configure of its own.

    This is the row that pins the DOCUMENTED command specifically, in place
    of extending the drift pin's scan set: the pin's rule is "no script
    SPELLS a configure", and a markdown file legitimately STATES one, so
    widening the scan set would flag the canonical command itself.
    """

    def test_no_documented_site_spells_a_configure_command(self):
        offenders = []
        canonical = _canonical_command()
        for path in DOC_SITES:
            text = path.read_text(encoding="utf-8", errors="replace")
            for lineno, line in _configure_lines(text):
                # The composed hint in tests/run_parallel.sh carries no
                # literal spelling (it is built at runtime from the helper),
                # so it is not a spelling at all; the behavioural row above
                # covers it.
                if canonical in line:
                    continue
                offenders.append("%s:%d: %s"
                                 % (path.relative_to(REPO).as_posix(),
                                    lineno, line.strip()))
        self.assertEqual(offenders, [],
                         "these sites spell a configure command of their own; "
                         "they must state or compose the repo's canonical "
                         "command (%s) (#10297):\n  %s"
                         % (canonical, "\n  ".join(offenders)))


if __name__ == "__main__":
    unittest.main()
