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

THE LABEL (#10323). `fix #10297` established the convention that a retired
spelling may be QUOTED, provided the quotation says what is quoted is
retired — the marker that commit introduced is "the RETIRED spelling".
Inside `scripts/` the convention is honoured for free, because a `#` comment
is PROSE and the drift pin never sees prose as a command; a markdown document
has no `#`, so the same convention was NOT honoured outside `scripts/`, and a
correctly-labelled quotation in README.md or CONTRIBUTING.md went RED — with
the obvious "fix" for a contributor being to DELETE the quotation, which is
exactly the falsification the convention exists to prevent. The rows below
honour the convention for the markdown sites, and honour nothing else: an
UNLABELLED retired spelling is still drift.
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


# ---------------------------------------------------------------------------
# The RETIREMENT LABEL (#10323).
#
# `fix #10297` established the convention that a retired spelling may be
# QUOTED, provided the quotation says what is quoted is retired: the marker
# that commit introduced is "the RETIRED spelling", and `r44-n35-documented-
# configure` judged the remaining prose quotations to be historical records
# that must not be rewritten ("replacing them would falsify the history").
#
# Inside `scripts/` the convention is honoured for free: a `#` comment is
# PROSE, and the drift pin never sees prose as a command. A markdown document
# has no `#`, so the same convention was NOT honoured outside `scripts/` — a
# correctly-labelled quotation in README.md or CONTRIBUTING.md went RED, and
# the obvious "fix" for a contributor is to DELETE the quotation, which is
# exactly the falsification the convention exists to prevent (#10323).
#
# The label is EXPLICIT retirement vocabulary applied to a SPELLING, a
# COMMAND or a FORM — "the RETIRED spelling" and its equivalents. It is
# deliberately NOT "the word old alone" and NOT "any mention of cmake": the
# phrase has to say that the quoted spelling is NOT the current one, or the
# exemption would swallow real drift and the row would stop being worth
# running. "old" and "legacy" are therefore NOT accepted: they do not
# distinguish a retired spelling from a current one that is merely aged.
_LABEL = re.compile(
    r"(?i)\b(?:the\s+)?"
    r"(?:retired|obsolete|superseded|former|deprecated|historical)"
    r"[\s-]+(?:spelling|command|form)\b")

# A markdown paragraph break: a heading, a block quote and a list item each
# start their own block, as markdown does, so a label in one of them does
# not reach the next.
_PARAGRAPH_BREAK = re.compile(r"(?:[-*+]|\d+[.)])\s")


def _starts_paragraph(line):
    """True when `line` starts a new markdown paragraph."""
    s = line.lstrip()
    if s.startswith("#") or s.startswith(">"):
        return True
    return _PARAGRAPH_BREAK.match(s) is not None


def _markdown_blocks(text):
    """The markdown blocks of `text`, as (open_line, start_line, kind, lines).

    kind is "fence" for a ```-delimited code block and "para" for a
    paragraph. A paragraph is a run of non-blank lines outside a fence; a
    heading, a block quote or a list item starts a new one. A fence is ONE
    block even when it contains blank lines; `open_line` is the line of its
    opening ``` and `start_line` the line of its first content line.
    """
    blocks = []
    lines = text.splitlines()
    para = []
    para_start = 0
    i = 0
    n = len(lines)
    while i < n:
        line = lines[i]
        stripped = line.strip()
        if stripped.startswith("```"):
            if para:
                blocks.append((para_start, para_start, "para", para))
                para = []
            open_line = i + 1
            buf = []
            i += 1
            while i < n and not lines[i].strip().startswith("```"):
                buf.append(lines[i])
                i += 1
            blocks.append((open_line, open_line + 1, "fence", buf))
            i += 1                       # the closing ``` (or the end of file)
            continue
        if not stripped:
            if para:
                blocks.append((para_start, para_start, "para", para))
                para = []
            i += 1
            continue
        if para and _starts_paragraph(line):
            blocks.append((para_start, para_start, "para", para))
            para = []
        if not para:
            para_start = i + 1
        para.append(line)
        i += 1
    if para:
        blocks.append((para_start, para_start, "para", para))
    return blocks


def _spelling_spans(line):
    """The configure SPELLINGS of `line`, as (start, end) offsets into it.

    A spelling is ONE occurrence of the cmake name together with the text up
    to the next occurrence (or the end of the line), and it counts when that
    text carries a configure flag. Splitting at every name occurrence is what
    lets a label attach to ONE quotation rather than to a whole line: a
    sentence that quotes a retired spelling and then tells the reader which
    command to run today holds TWO spellings, and only the first is labelled
    (#10323).
    """
    starts = [m.start() for m in _NAMES_CMAKE.finditer(line)]
    if not starts:
        return []
    bounds = starts[1:] + [len(line)]
    return [(s, e) for s, e in zip(starts, bounds)
            if _CONFIGURE_FLAG.search(line[s:e])]


def _line_starts(text):
    """The absolute character offset at which each 1-based line starts."""
    out = [0]
    for line in text.splitlines(keepends=True):
        out.append(out[-1] + len(line))
    return out


def _labelled_spellings(text):
    """The (lineno, column) of every spelling of `text` that a LABEL excuses.

    A label excuses the spelling it LABELS and nothing else: each label
    occurrence attaches to exactly ONE spelling — the nearest one in its
    scope, measured by the amount of text between the two — and a spelling is
    exempt only when some label picked it. So a label in a paragraph cannot
    excuse a SECOND, unlabelled spelling in that same paragraph, and a label
    in a fenced block cannot excuse a SECOND command in that same fence. That
    is the boundary #10323 asks for ("the exemption must be narrow enough that
    an unlabelled drift still goes red").

    SCOPE. A label inside a fenced code block reaches the spellings of that
    fence. A label in a paragraph reaches the spellings of that paragraph
    and, when the block immediately after it is a fence, the spellings of that
    fence — the shape the convention took in `scripts/cmake_configure.sh`,
    where the label sits immediately above the quoted command. Nothing else
    reaches: a label in one block never reaches a block it does not introduce.

    The canonical command is never EXEMPT (see `_is_exempt`), but it is a
    candidate for ATTACHMENT, so a label whose nearest spelling is the
    canonical command excuses nothing at all.
    """
    blocks = _markdown_blocks(text)
    starts = _line_starts(text)
    block_spellings = []
    block_labels = []
    for _open_line, start_line, _kind, lines in blocks:
        spellings = []
        labels = []
        for off, line in enumerate(lines):
            lineno = start_line + off
            if not 0 < lineno < len(starts):
                continue
            origin = starts[lineno - 1]
            for s, e in _spelling_spans(line):
                spellings.append((lineno, s, origin + s, origin + e))
            for m in _LABEL.finditer(line):
                labels.append((origin + m.start(), origin + m.end()))
        block_spellings.append(spellings)
        block_labels.append(labels)

    exempt = set()
    for i, (_open_line, _start_line, kind, _lines) in enumerate(blocks):
        if not block_labels[i]:
            continue
        scope = list(block_spellings[i])
        if kind == "para" and i + 1 < len(blocks) and blocks[i + 1][2] == "fence":
            # a fence may also be labelled by the paragraph that INTRODUCES
            # it — the nearest following block, when that block is a fence.
            scope += block_spellings[i + 1]
        for label_start, label_end in block_labels[i]:
            best = None
            for lineno, col, sp_start, sp_end in scope:
                if sp_end <= label_start:
                    # the spelling PRECEDES the label; on a tie the label
                    # prefers the quotation that follows it.
                    key = (label_start - sp_end, 1)
                elif sp_start >= label_end:
                    # the spelling FOLLOWS the label.
                    key = (sp_start - label_end, 0)
                else:
                    # the label sits in the text that TRAILS this spelling
                    # ("`cmd` is the RETIRED spelling; today use `cmd2`"), so
                    # it describes THIS spelling and never a later one. Two
                    # quotations on one line therefore need two labels each
                    # next to its own quotation; a label is never re-pointed
                    # at a spelling further on, which would hide a drift.
                    key = (0, 1)
                if best is None or key < best[0]:
                    best = (key, lineno, col)
            if best is not None:
                exempt.add((best[1], best[2]))
    return exempt


def _is_exempt(lineno, raw, line, canonical, exempt):
    """True when a label excuses EVERY configure spelling of one line.

    `raw` is the document's own line — the offsets in `exempt` are taken in
    it — and `line` the value the scan reports for that line. The canonical
    command is NEVER hidden by a label: a label excuses a QUOTATION, and the
    canonical command is not a quotation.
    """
    if canonical in line:
        return False
    spans = _spelling_spans(raw)
    if not spans:
        # the configure flag precedes the cmake name, so the line-level scan
        # sees one spelling that no chunk holds: treat the line as ONE
        # spelling rather than silently exempting it.
        spans = [(0, len(raw))]
    return all((lineno, s) in exempt for s, _ in spans)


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


def _documented_commands(text):
    """Every configure command a markdown TEXT teaches, in its code blocks."""
    out = []
    for start, block in _sh_fence_blocks(text):
        for i, line in enumerate(block.splitlines(), start + 1):
            if _NAMES_CMAKE.search(line) and _CONFIGURE_FLAG.search(line):
                out.append((i, _command_text(line)))
    return out


def _prose_spellings(text, canonical, markdown):
    """Every configure spelling the PROSE scan sees, as (lineno, line).

    This is the scan `NoSiteSpellsItsOwnConfigureTest` uses: EVERY line of
    the document that spells a configure command. A labelled quotation is
    not drift, so it is not returned — that is the exemption #10323 adds,
    and it is per SPELLING: a line is dropped only when a label excuses
    every spelling it carries.

    The canonical command is NEVER hidden by a label: a label excuses a
    QUOTATION, and the canonical command is not a quotation, so a label
    beside it must not stop a document from teaching it.
    """
    exempt = _labelled_spellings(text) if markdown else frozenset()
    raw_lines = text.splitlines()
    out = []
    for i, line in _configure_lines(text):
        raw = raw_lines[i - 1] if i - 1 < len(raw_lines) else line
        if not _is_exempt(i, raw, line, canonical, exempt):
            out.append((i, line))
    return out


def _documented_spellings(text, canonical):
    """Every configure command a fenced code block teaches, as (lineno, cmd).

    A labelled quotation is not drift, so it is not returned (#10323); the
    exemption is per SPELLING, and the canonical command is never hidden by a
    label, as in `_prose_spellings`.
    """
    exempt = _labelled_spellings(text)
    raw_lines = text.splitlines()
    out = []
    for i, line in _documented_commands(text):
        raw = raw_lines[i - 1] if i - 1 < len(raw_lines) else line
        if not _is_exempt(i, raw, line, canonical, exempt):
            out.append((i, line))
    return out


def _prose_drift(text, canonical, markdown=True):
    """The PROSE-scan spellings that are drift: not canonical, not labelled."""
    return [(i, line)
            for i, line in _prose_spellings(text, canonical, markdown)
            if canonical not in line]


def _block_drift(text, canonical):
    """The code-block spellings that are drift: not canonical, not labelled."""
    return [(i, line) for i, line in _documented_spellings(text, canonical)
            if canonical not in line]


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
        text = README.read_text(encoding="utf-8")
        canonical = _canonical_command()
        cmds = _documented_spellings(text, canonical)
        self.assertTrue(cmds, "README.md must show how to build from source")
        taught = [line for _, line in cmds if canonical in line]
        self.assertTrue(taught,
                        "README.md must teach the canonical command (%s): %s"
                        % (canonical, cmds))
        for lineno, line in cmds:
            self.assertIn(canonical, line,
                          "README.md:%d teaches a configure command of its own; "
                          "it must state the repo's canonical command (%s): %s"
                          % (lineno, canonical, line))

    def test_contributing_teaches_the_canonical_command(self):
        """CONTRIBUTING.md's "Building" block must state the canonical one."""
        text = CONTRIBUTING.read_text(encoding="utf-8")
        canonical = _canonical_command()
        cmds = _documented_spellings(text, canonical)
        self.assertTrue(cmds, "CONTRIBUTING.md must show how to build")
        taught = [line for _, line in cmds if canonical in line]
        self.assertTrue(taught,
                        "CONTRIBUTING.md must teach the canonical command "
                        "(%s): %s" % (canonical, cmds))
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
        cmds = _documented_spellings(README.read_text(encoding="utf-8"),
                                     _canonical_command())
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
            # A markdown document may QUOTE a retired spelling, provided the
            # quotation says what is quoted is retired (#10323): that is the
            # convention `fix #10297` established and `scripts/` honours for
            # free, because a `#` comment is prose there. The other two sites
            # are scripts, and their quotations are `#` comments too, so the
            # prose rule already covers them; a labelled spelling in a
            # runtime string is still a hint a human copy-pastes — a drift.
            markdown = path.suffix == ".md"
            for lineno, line in _prose_spellings(text, canonical, markdown):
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


class LabelledQuotationTest(unittest.TestCase):
    """A CORRECTLY-LABELLED quotation of a retired spelling is not drift.

    `fix #10297` established the convention that a retired spelling may be
    QUOTED, provided the quotation says what is quoted is retired — the
    marker that commit introduced is "the RETIRED spelling". Inside
    `scripts/` the convention is honoured for free, because a `#` comment is
    PROSE and the drift pin never sees prose as a command; a markdown
    document has no `#`, so the same convention was NOT honoured outside
    `scripts/`, and a labelled quotation in README.md or CONTRIBUTING.md
    went RED — with the obvious "fix" for a contributor being to DELETE the
    quotation, which falsifies the history the convention exists to keep
    (#10323).

    THE FOUR DIRECTIONS. A labelled quotation must NOT be flagged; an
    UNLABELLED retired spelling still MUST be; a label must excuse only the
    spelling it labels and not a second one in the same block; and the
    canonical command must still not be flagged. Each row is red when the
    rule is wrong in its own direction.
    """

    def test_a_labelled_quotation_is_not_a_drift(self):
        """A labelled quotation must not be flagged, in prose or in a block.

        The three shapes a labelled quotation takes are the ones the
        convention took in `scripts/`: quoted inline in prose, quoted in a
        code block under a comment that says what is quoted, and quoted in a
        code block that a labelled paragraph introduces.
        """
        canonical = _canonical_command()
        for src in (README, CONTRIBUTING):
            text = src.read_text(encoding="utf-8") + _LABELLED_QUOTATION
            self.assertEqual(
                _prose_drift(text, canonical), [],
                "%s: a labelled quotation is not drift (#10323)" % src.name)
            self.assertEqual(
                _block_drift(text, canonical), [],
                "%s: a labelled quotation is not drift (#10323)" % src.name)
        # the tree's OWN labels, verbatim: the convention `fix #10297`
        # established and `r44-n35-documented-configure` applied
        for phrase in ("the RETIRED spelling", "the retired spelling",
                       "the RETIRED command",
                       "their own spelling of the RETIRED command"):
            self.assertIsNotNone(
                _LABEL.search(phrase),
                "the label rule must accept the tree's own label: %r" % phrase)

    def test_the_unlabelled_shapes_are_drift_and_the_labelled_ones_are_not(self):
        """The exemption is the LABEL and nothing else — both directions.

        The document carries BOTH fragments: the three UNLABELLED shapes and
        the three LABELLED ones. Every unlabelled spelling must be flagged
        (`assertIn`) and no labelled one may be (`assertNotIn`), which is what
        pins that a label excuses itself and nothing else. The third
        unlabelled shape carries a NEAR-MISS label ("the old compiler flag"),
        which names neither a spelling nor a command, so it must not exempt.

        This row is RED with the exemption removed — the `assertNotIn` half
        is what the base's scan cannot satisfy, because the base flags a
        labelled quotation too. It is therefore a second fail-without row,
        not a boundary control.
        """
        canonical = _canonical_command()
        un_prose, un_blocks = _spellings(_UNLABELLED_QUOTATION)
        lb_prose, lb_blocks = _spellings(_LABELLED_QUOTATION)
        for src in (README, CONTRIBUTING):
            base = src.read_text(encoding="utf-8")
            text = base + _UNLABELLED_QUOTATION + _LABELLED_QUOTATION
            first = len(base.splitlines()) + 1      # the unlabelled fragment
            labelled = first + len(_UNLABELLED_QUOTATION.splitlines())
            prose = [i for i, _ in _prose_drift(text, canonical)]
            blocks = [i for i, _ in _block_drift(text, canonical)]
            for offsets, seen, what in ((un_prose, prose, "prose"),
                                        (un_blocks, blocks, "code block")):
                for n in offsets:
                    self.assertIn(first + n, seen,
                                  "%s: an unlabelled retired spelling (%s) is "
                                  "drift (#10323)" % (src.name, what))
            for offsets, seen, what in ((lb_prose, prose, "prose"),
                                        (lb_blocks, blocks, "code block")):
                for n in offsets:
                    self.assertNotIn(labelled + n, seen,
                                     "%s: a labelled quotation (%s) is not "
                                     "drift (#10323)" % (src.name, what))

    def test_a_label_excuses_only_the_spelling_it_labels(self):
        """A label beside a SECOND spelling does not excuse that one too.

        The exemption attaches to the QUOTATION, not to the block: one label
        excuses ONE spelling. `_MIXED_QUOTATION` puts a label and an
        UNLABELLED retired spelling in the SAME block — in one paragraph on
        one line, in one paragraph over two lines, in a fence a labelled
        paragraph introduces, and in a fence under a label comment — and the
        unlabelled spelling must still be drift in every one of them. This is
        the case the block-scoped rule got wrong: it excused every spelling in
        a labelled block, so planting the retired spelling #10297 was filed
        about beside a retirement label went green.
        """
        canonical = _canonical_command()
        frag = _MIXED_QUOTATION.splitlines()
        prose_offs, block_offs = _spellings(_MIXED_QUOTATION)
        for src in (README, CONTRIBUTING):
            base = src.read_text(encoding="utf-8")
            text = base + _MIXED_QUOTATION
            first = len(base.splitlines()) + 1
            prose = [i for i, _ in _prose_drift(text, canonical)]
            blocks = [i for i, _ in _block_drift(text, canonical)]
            for seen, offs, what in ((prose, prose_offs, "prose"),
                                     (blocks, block_offs, "code block")):
                for n in offs:
                    lineno = first + n
                    line = frag[n]
                    if (_RETIRED_LABELLED in line
                            and _RETIRED_UNLABELLED in line):
                        # ONE line, TWO spellings: the label excuses the first
                        # and the second is drift, so the LINE is an offender —
                        # the label does not excuse the whole line it sits in.
                        self.assertIn(lineno, seen,
                                      "%s:%d (%s): an unlabelled retired "
                                      "spelling beside a label in the same "
                                      "paragraph is drift (#10323)"
                                      % (src.name, lineno, what))
                    elif _RETIRED_LABELLED in line:
                        self.assertNotIn(lineno, seen,
                                         "%s:%d (%s): the labelled quotation "
                                         "is not drift (#10323)"
                                         % (src.name, lineno, what))
                    elif _RETIRED_UNLABELLED in line:
                        self.assertIn(lineno, seen,
                                      "%s:%d (%s): an unlabelled retired "
                                      "spelling beside a label is drift "
                                      "(#10323)" % (src.name, lineno, what))

    def test_the_canonical_command_is_not_a_drift(self):
        """The canonical command must still be recognised as the taught one.

        The boundary control for the other direction: a rule that exempted a
        whole block, or that hid the canonical command behind a label, would
        let a document stop teaching the canonical command without any row
        noticing. A labelled quotation BESIDE the canonical command must not
        swallow it.
        """
        canonical = _canonical_command()
        for src in (README, CONTRIBUTING):
            text = src.read_text(encoding="utf-8")
            self.assertEqual(_prose_drift(text, canonical), [],
                             "%s teaches the canonical command" % src.name)
            taught = [line for _, line in _documented_spellings(text, canonical)
                      if canonical in line]
            self.assertTrue(taught,
                            "%s must teach the canonical command (%s)"
                            % (src.name, canonical))
        # a labelled quotation in the SAME block as the canonical command
        # must not stop the document from teaching it
        text = "```sh\n%s\n%s\n```\n" % (
            "# the RETIRED spelling, quoted for the history only:",
            canonical)
        taught = [line for _, line in _documented_spellings(text, canonical)
                  if canonical in line]
        self.assertTrue(taught,
                        "a labelled quotation must not hide the canonical "
                        "command (%s)" % canonical)
        self.assertEqual(_block_drift(text, canonical), [],
                         "a labelled quotation beside the canonical command "
                         "is not drift")


# The shapes a CORRECTLY-LABELLED quotation of a retired spelling takes in a
# markdown document: quoted inline in prose, quoted in a code block that a
# labelled paragraph introduces, and quoted in a code block under a comment
# that says what is quoted.
_LABELLED_QUOTATION = """

## History

The command this replaced - the RETIRED spelling, quoted here only to say what was retired - was `cmake -B build -DCMAKE_CXX_COMPILER=clang++`.

The RETIRED spelling was:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
```

```sh
# the RETIRED spelling, quoted for the history only:
cmake -B build -DCMAKE_CXX_COMPILER=clang++
```
"""

# The same three shapes WITHOUT a label, plus a near-miss label that names
# neither a spelling nor a command ("the old compiler flag"), so the row
# pins that the phrase must be explicit retirement vocabulary.
_UNLABELLED_QUOTATION = """

## History

The command this replaced was `cmake -B build -DCMAKE_CXX_COMPILER=clang++`.

The spelling was:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
```

```sh
# a note about the old compiler flag:
cmake -B build -DCMAKE_CXX_COMPILER=clang++
```
"""

# The two retired spellings the quotations above quote: the one the labels
# attach to, and the one that sits BESIDE a label and must stay drift.
_RETIRED_LABELLED = "cmake -B build -DCMAKE_CXX_COMPILER=clang++"
_RETIRED_UNLABELLED = "cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo"

# The boundary a LABEL must not cross (#10323: "the exemption must be narrow
# enough that an unlabelled drift still goes red"). Every shape below carries
# ONE label and TWO spellings in the SAME block — the labelled quotation, and
# beside it an UNLABELLED retired spelling a reader is told to run today. The
# label excuses the spelling it labels and nothing else, so the second one
# must still be flagged.
_MIXED_QUOTATION = """

## History

The command this replaced - the RETIRED spelling, quoted here only to say what was retired - was `cmake -B build -DCMAKE_CXX_COMPILER=clang++`. To build today, use `cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo` instead.

The command this replaced - the RETIRED spelling, quoted here only to say what was retired - was `cmake -B build -DCMAKE_CXX_COMPILER=clang++`.
To build today, use `cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo` instead.

The RETIRED spelling was:

```sh
cmake -B build -DCMAKE_CXX_COMPILER=clang++
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
```

```sh
# the RETIRED spelling, quoted for the history only:
cmake -B build -DCMAKE_CXX_COMPILER=clang++
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
```
"""


def _spellings(fragment):
    """The offsets within `fragment` of the spellings it adds.

    Returns (prose_offsets, block_offsets): the offsets the PROSE scan and
    the CODE-BLOCK scan see, 0-based within the fragment.
    """
    prose = []
    for i, line in enumerate(fragment.splitlines()):
        if line.lstrip().startswith("#"):
            continue
        if _NAMES_CMAKE.search(line) and _CONFIGURE_FLAG.search(line):
            prose.append(i)
    blocks = [i - 1 for i, _ in _documented_commands(fragment)]
    return prose, blocks


if __name__ == "__main__":
    unittest.main()
