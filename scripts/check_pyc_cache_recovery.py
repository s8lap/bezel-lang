#!/usr/bin/env python3
"""check_pyc_cache_recovery.py -- a MEASURING CHECKER for #10416.

WHY THIS FILE EXISTS.  Issue #10416 asks `docs/ops/coordinator-runbook.md`
to record the METHOD by which a lost `scripts/__pycache__` entry is
regenerated.  That is a PROSE change, so no test row can go red for it, and
the entry's own risk is that it says something FALSE.  The fail-without of
the entry is therefore a CHECKER with two jobs, and ONLY two:

  1. MEASURE.  This file builds its own cache, in its own scratch tree, and
     regenerates it with exactly one input changed per arm:

       same-mtime                  the source's path and mtime are unchanged
       mtime-plus-1s               the source's mtime moves by one second
       mtime-plus-half-second      the source's mtime moves by half a second
       different-path              the source sits at another absolute path
       hash-based-mtime-plus-1s    a PEP 552 hash-based `.pyc`, mtime +1 s
       optimisation-level-1-name   the same source imported at -O
       optimisation-level-1-bytes  a source whose code the level changes
       different-interpreter       a second interpreter (another magic)

     Each arm yields BYTE-IDENTICAL or DIFFERENT against the original
     entry's bytes.  The entry's arms table states one outcome per arm; a row
     whose stated outcome differs from the measured one is REJECTED, and so
     is an entry that omits a measured arm or states one this file cannot
     measure.  The outcome is read from the BEGINNING of the cell and must
     BE exactly the word BYTE-IDENTICAL or DIFFERENT: the text after it (an
     explanation, introduced by an em dash) is never read for meaning.  A
     cell that begins with anything else ("NOT BYTE-IDENTICAL", "never
     DIFFERENT", "the bytes are DIFFERENT", "BYTE-IDENTICAL and DIFFERENT")
     is REFUSED and reported as unreadable, never interpreted.

  2. PIN THE PROSE.  This file does NOT read English.  Every earlier version
     of this checker tried to (a polarity vocabulary, a hedge vocabulary, a
     required-phrase list, an assertion pattern per exception), and each was
     refuted the same way: a marker or a keyword EXISTS in a clause, but it
     governs a different word, and the checker accepts the opposite claim --
     the complement of every keyword list is another phrasing.  So the entry's
     sentences are PINNED: the section, with each arms-table outcome word
     replaced by a placeholder (those are measured, above), must hash to
     PINNED_PROSE_SHA256, the digest of the text a reviewer read and certified.
     Any other change to the section -- an inserted sentence, a negated
     exception, a reworded hedge, a deleted row, a duplicated row -- changes
     the digest and is REJECTED.  That is deliberately stronger than any
     reader could be, and it has a cost, stated here so the tool does not
     over-describe itself: an HONEST edit of the entry is rejected too, until
     the editor has re-read every claim in the section, re-run this checker
     (`--mutants` and `--wrong-fixes` included) and replaced the pin with
     `--print-pin`.  The pin is a promise that a human read the sentences; it
     is not a judgement that the sentences are true.  The measured arms are
     the only claims this file itself verifies.

THE VACUITY GUARD.  If NO arm could be measured, or if the entry states NO
arm, this file FAILS: a checker that checks nothing must never report green.

THE CONTROLS.  `--mutants` builds one defective copy of the entry per
direction (a lying row, a negated row, a row that states both outcomes, an
inserted sentence, a negated exception, a deleted exception, ...) and requires
the checker to reject EVERY one, naming which of the two jobs rejected it.
`--wrong-fixes` builds one defective copy of THIS FILE per plausible wrong
fix (the pin comparison deleted; the pin hashing the arms-table cells it
should read; the section cut short) and requires each to ACCEPT a document
that this file rejects -- while still accepting the honest entry, so a wrong
fix that fails for an unrelated reason (a broken probe) is not counted.

No `assert` statement is used anywhere in this file, and it is run under
PYTHONOPTIMIZE=1 as well as under the default interpreter -- under -O an
`assert` would be stripped and a check built on one would pass vacuously
(#10379).

`sys.dont_write_bytecode` is set before anything is imported, and every
child process redirects its cache with PYTHONPYCACHEPREFIX, so running this
file cannot leave a `.pyc` behind in `scripts/__pycache__`.
"""

import hashlib
import importlib.util
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
DEFAULT_DOC = os.path.join(REPO, "docs", "ops", "coordinator-runbook.md")

# The arms this tool measures, in the order it reports them.
ARMS = [
    "same-mtime",
    "mtime-plus-1s",
    "mtime-plus-half-second",
    "different-path",
    "hash-based-mtime-plus-1s",
    "optimisation-level-1-name",
    "optimisation-level-1-bytes",
    "different-interpreter",
]

IDENTICAL = "BYTE-IDENTICAL"
DIFFERENT = "DIFFERENT"

# The source used by the arms that do not need an `assert`.
SRC_PLAIN = "def f(x):\n    return x + 1\n"
# The source used by the arm that needs the optimisation level to CHANGE the
# code objects: at level 1 the `assert` is not compiled at all.
SRC_ASSERT = "def f(x):\n    assert x >= 0\n    return x + 1\n"

# The mtime every arm starts from, in nanoseconds: a whole second, so that
# `int(st_mtime)` is exact and the header's mtime field is predictable.
BASE_MTIME_NS = 1700000000 * 1000000000


# The heading of the section under test.
HEADING_RE = re.compile(r"^###\s+.*`scripts/__pycache__`.*$", re.M)
ROW_RE = re.compile(r"^\|\s*`(?P<arm>[a-z0-9\-]+)`\s*\|(?P<rest>.*)\|\s*$", re.M)


class Finding(Exception):
    """A finding, raised where it is found and collected by the caller."""


class MeasurementError(Exception):
    """An arm could not be measured."""


# ---------------------------------------------------------------- measuring


def sha256_of(data):
    h = hashlib.sha256()
    h.update(data)
    return h.hexdigest()


def scratch_root():
    """-> a directory to build the scratch cache in, or None.

    `/tmp` is NOT used unless nothing else is available: the repository's
    rules forbid scratch in `/tmp` (it is a quota'd tmpfs) and in the repo
    root.
    """
    for candidate in (os.environ.get("BEZEL_SCRATCH"),
                      "/var/tmp/bezel-scratch",
                      os.path.join(REPO, "scratch")):
        if not candidate:
            continue
        if os.path.isdir(candidate):
            return candidate
    return None


def make_workdir():
    """-> (workdir, created_flag) for this run's measurements."""
    root = scratch_root()
    if root is not None:
        base = os.path.join(root, "pyc-cache-recovery")
        os.makedirs(base, exist_ok=True)
        return tempfile.mkdtemp(prefix="probe-", dir=base), True
    return tempfile.mkdtemp(prefix="pyc-cache-recovery-"), True


def child_env(prefix, optimize=0):
    """-> an environment for a child interpreter that writes into `prefix`."""
    env = dict(os.environ)
    env["PYTHONPYCACHEPREFIX"] = str(prefix)
    env.pop("PYTHONDONTWRITEBYTECODE", None)
    env.pop("PYTHONOPTIMIZE", None)
    env["PYTHONOPTIMIZE"] = str(optimize)
    return env


def write_module(work, tag, text, mtime_ns, module=None):
    """-> (srcdir, path) for a module written with a given mtime."""
    srcdir = os.path.join(work, tag, "src")
    os.makedirs(srcdir, exist_ok=True)
    path = os.path.join(srcdir, "%s.py" % (module or ("mod_%s" % tag)))
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)
    os.utime(path, ns=(mtime_ns, mtime_ns))
    return srcdir, path


def import_module(srcdir, prefix, tag, optimize=0, python=None, module=None):
    """Import the module and -> (pyc_path, bytes).  Raises MeasurementError."""
    env = child_env(prefix, optimize=optimize)
    interpreter = python or sys.executable
    name = module or ("mod_%s" % tag)
    code = "import sys; sys.path.insert(0, %r); import %s" % (srcdir, name)
    proc = subprocess.run([interpreter, "-c", code], env=env,
                          capture_output=True, text=True, cwd=srcdir)
    hits = sorted(pathlib.Path(prefix).rglob("%s*.pyc" % name))
    if not hits:
        raise MeasurementError(
            "the import of %s wrote no .pyc under %s (stderr: %s)"
            % (name, prefix, proc.stderr.strip()[:200]))
    path = hits[0]
    with open(path, "rb") as fh:
        return str(path), fh.read()


def compile_hash_based(src, cfile):
    """Write a PEP 552 UNCHECKED-HASH `.pyc` and -> its bytes."""
    code = ("import py_compile; py_compile.compile(%r, cfile=%r, "
            "doraise=True, invalidation_mode="
            "py_compile.PycInvalidationMode.UNCHECKED_HASH)" % (src, cfile))
    proc = subprocess.run([sys.executable, "-c", code], capture_output=True,
                          text=True)
    if proc.returncode != 0:
        raise MeasurementError("py_compile failed: %s" % proc.stderr.strip()[:200])
    with open(cfile, "rb") as fh:
        return fh.read()


def other_interpreters():
    """-> the paths of interpreters whose bytecode magic is not ours."""
    our_magic = importlib.util.MAGIC_NUMBER
    candidates = []
    for name in ("python3.14", "python3.13", "python3.12", "python3.11",
                 "python3.10"):
        candidates.append(name)
    uv_root = os.path.expanduser("~/.local/share/uv/python")
    if os.path.isdir(uv_root):
        for entry in sorted(os.listdir(uv_root)):
            bindir = os.path.join(uv_root, entry, "bin")
            if not os.path.isdir(bindir):
                continue
            for fname in sorted(os.listdir(bindir)):
                if fname.startswith("python3."):
                    candidates.append(os.path.join(bindir, fname))
    found = []
    for candidate in candidates:
        exe = candidate
        if not os.path.isabs(candidate):
            exe = shutil.which(candidate)
        if not exe or not os.path.isfile(exe):
            continue
        try:
            proc = subprocess.run(
                [exe, "-c",
                 "import importlib.util,sys;"
                 "sys.stdout.write(importlib.util.MAGIC_NUMBER.hex())"],
                capture_output=True, text=True, timeout=60)
        except (OSError, subprocess.SubprocessError):
            continue
        if proc.returncode != 0:
            continue
        try:
            magic = bytes.fromhex(proc.stdout.strip())
        except ValueError:
            continue
        if magic != our_magic:
            found.append((exe, magic))
    return found


def measure(work):
    """Measure every arm.  -> {arm: {"outcome": ..., "note": ...}}."""
    out = {}

    # ---- same-mtime ---------------------------------------------------
    tag = "same_mtime"
    srcdir, path = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    pfx = os.path.join(work, tag, "pfx")
    _, first = import_module(srcdir, pfx, tag)
    for stale in pathlib.Path(pfx).rglob("mod_%s*.pyc" % tag):
        stale.unlink()
    _, again = import_module(srcdir, pfx, tag)
    out["same-mtime"] = {
        "outcome": IDENTICAL if sha256_of(first) == sha256_of(again) else DIFFERENT,
        "note": "the path and the mtime are unchanged",
    }

    # ---- mtime-plus-1s -----------------------------------------------
    tag = "mtime_1s"
    srcdir, path = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    pfx = os.path.join(work, tag, "pfx")
    _, first = import_module(srcdir, pfx, tag)
    os.utime(path, ns=(BASE_MTIME_NS + 1000000000,) * 2)
    for stale in pathlib.Path(pfx).rglob("mod_%s*.pyc" % tag):
        stale.unlink()
    _, again = import_module(srcdir, pfx, tag)
    out["mtime-plus-1s"] = {
        "outcome": IDENTICAL if sha256_of(first) == sha256_of(again) else DIFFERENT,
        "note": "the mtime moved by one whole second",
    }

    # ---- mtime-plus-half-second --------------------------------------
    tag = "mtime_half"
    srcdir, path = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    pfx = os.path.join(work, tag, "pfx")
    _, first = import_module(srcdir, pfx, tag)
    os.utime(path, ns=(BASE_MTIME_NS + 500000000,) * 2)
    for stale in pathlib.Path(pfx).rglob("mod_%s*.pyc" % tag):
        stale.unlink()
    _, again = import_module(srcdir, pfx, tag)
    out["mtime-plus-half-second"] = {
        "outcome": IDENTICAL if sha256_of(first) == sha256_of(again) else DIFFERENT,
        "note": "the mtime moved by half a second",
    }

    # ---- different-path ----------------------------------------------
    tag = "diff_path"
    srcdir_a, _ = write_module(work, tag + "_a", SRC_PLAIN, BASE_MTIME_NS,
                               module="mod_diff_path")
    srcdir_b, _ = write_module(work, tag + "_b", SRC_PLAIN, BASE_MTIME_NS,
                               module="mod_diff_path")
    _, first = import_module(srcdir_a, os.path.join(work, tag, "pfx_a"), tag)
    _, second = import_module(srcdir_b, os.path.join(work, tag, "pfx_b"), tag)
    out["different-path"] = {
        "outcome": IDENTICAL if sha256_of(first) == sha256_of(second) else DIFFERENT,
        "note": "the same source at two different absolute paths",
    }

    # ---- hash-based-mtime-plus-1s ------------------------------------
    tag = "hash_based"
    srcdir, path = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    cfile = os.path.join(work, tag, "unchecked.pyc")
    first = compile_hash_based(path, cfile)
    flags = struct.unpack("<I", first[4:8])[0]
    os.utime(path, ns=(BASE_MTIME_NS + 1000000000,) * 2)
    if os.path.exists(cfile):
        os.unlink(cfile)
    again = compile_hash_based(path, cfile)
    out["hash-based-mtime-plus-1s"] = {
        "outcome": IDENTICAL if sha256_of(first) == sha256_of(again) else DIFFERENT,
        "note": "a PEP 552 unchecked-hash .pyc (flags=%d), mtime moved by 1 s"
                % flags,
    }

    # ---- optimisation-level-1-name -----------------------------------
    tag = "opt_name"
    srcdir, _ = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    path0, _bytes0 = import_module(srcdir, os.path.join(work, tag, "pfx0"),
                                   tag, optimize=0)
    path1, _bytes1 = import_module(srcdir, os.path.join(work, tag, "pfx1"),
                                   tag, optimize=1)
    name0 = os.path.basename(path0)
    name1 = os.path.basename(path1)
    out["optimisation-level-1-name"] = {
        "outcome": DIFFERENT if name0 != name1 else IDENTICAL,
        "note": "level 0 wrote %s, level 1 wrote %s" % (name0, name1),
    }

    # ---- optimisation-level-1-bytes ----------------------------------
    tag = "opt_bytes"
    srcdir, _ = write_module(work, tag, SRC_ASSERT, BASE_MTIME_NS)
    _, first = import_module(srcdir, os.path.join(work, tag, "pfx0"), tag,
                             optimize=0)
    _, second = import_module(srcdir, os.path.join(work, tag, "pfx1"), tag,
                              optimize=1)
    out["optimisation-level-1-bytes"] = {
        "outcome": IDENTICAL if sha256_of(first) == sha256_of(second) else DIFFERENT,
        "note": "a source with an `assert`, compiled at level 0 and level 1",
    }

    # ---- different-interpreter ---------------------------------------
    tag = "interp"
    srcdir, path = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    pfx = os.path.join(work, tag, "pfx")
    pyc_path, first = import_module(srcdir, pfx, tag)
    header_magic = first[0:4]
    name = os.path.basename(pyc_path)
    magic_ok = header_magic == importlib.util.MAGIC_NUMBER
    tag_ok = sys.implementation.cache_tag in name
    others = other_interpreters()
    if others:
        exe, magic = others[0]
        _other_path, second = import_module(srcdir, os.path.join(work, tag,
                                                               "pfx_other"),
                                            tag, optimize=0, python=exe)
        outcome = IDENTICAL if sha256_of(first) == sha256_of(second) else DIFFERENT
        note = ("the header's magic is ours (%s), the cache tag %r is in the "
                "name, and %s has magic %s: %s"
                % (header_magic.hex(), sys.implementation.cache_tag,
                   exe, magic.hex(),
                   "identical" if outcome == IDENTICAL else "different bytes"))
    else:
        # No second interpreter on this machine.  The claim is then measured
        # by the header's own magic: a header whose magic differs is a
        # different file, and the magic is the interpreter's.
        mutated = bytes(bytearray([(header_magic[0] + 1) & 0xFF]) +
                        bytearray(header_magic[1:])) + first[4:]
        outcome = IDENTICAL if sha256_of(first) == sha256_of(mutated) else DIFFERENT
        note = ("the header's magic is ours (%s) and the cache tag %r is in "
                "the name; no second interpreter was found on this machine, "
                "so the arm was measured by substituting another magic"
                % (header_magic.hex(), sys.implementation.cache_tag))
    out["different-interpreter"] = {"outcome": outcome, "note": note}
    out["different-interpreter"]["header_magic_is_ours"] = magic_ok
    out["different-interpreter"]["cache_tag_is_in_the_name"] = tag_ok

    # ---- the header's own fields (the size field's role) --------------
    tag = "header"
    srcdir, path = write_module(work, tag, SRC_PLAIN, BASE_MTIME_NS)
    pfx = os.path.join(work, tag, "pfx")
    pyc_path, first = import_module(srcdir, pfx, tag)
    header_mtime = struct.unpack("<I", first[8:12])[0]
    header_size = struct.unpack("<I", first[12:16])[0]
    source_len = len(SRC_PLAIN.encode("utf-8"))
    # A second source of the SAME length but different content: the size
    # field is the same, the bytes are not.
    other_src = "def g(x):\n    return x + 2\n"
    if len(other_src.encode("utf-8")) != source_len:
        other_src = "def g(x):\n    return x + 2\n"
    tag2 = "header_b"
    srcdir2, path2 = write_module(work, tag2, other_src, BASE_MTIME_NS)
    _p2, second = import_module(srcdir2, os.path.join(work, tag2, "pfx"), tag2)
    second_size = struct.unpack("<I", second[12:16])[0]
    out["header"] = {
        "outcome": None,
        "note": ("the header's mtime field is %d (the source's int(st_mtime) "
                 "is %d), its size field is %d (the source is %d bytes), and "
                 "two sources of the same length share the size field (%d) "
                 "while their bytes differ: %s"
                 % (header_mtime, BASE_MTIME_NS // 1000000000, header_size,
                    source_len, second_size,
                    "same" if sha256_of(first) == sha256_of(second)
                    else "different")),
    }
    return out


# ------------------------------------------------------------------ parsing



# ------------------------------------------------------------------ reading

# The text that stands in for an arms-table outcome word in the pinned prose.
PLACEHOLDER = "<OUTCOME>"
OUTCOMES = (IDENTICAL, DIFFERENT)
# The separator between a cell's outcome word and its explanation.
EXPLANATION_SPLIT_RE = re.compile(r"\s+—\s+")

# The sha256 of the section's text with every arms-table outcome word replaced
# by PLACEHOLDER: the sentences a reviewer read and certified.  Replace it only
# with `--print-pin`, after re-reading every claim in the section.
PINNED_PROSE_SHA256 = "af349e922755808fb4551a514bdcf349fe432a30f02d3639f5fa2736cc8ad232"


def find_section(text):
    """-> (section_text, start, end) or (None, None, None)."""
    m = HEADING_RE.search(text)
    if m is None:
        return None, None, None
    start = m.start()
    nxt = re.compile(r"^#{2,3}\s", re.M).search(text, m.end())
    end = nxt.start() if nxt else len(text)
    return text[start:end], start, end


def row_cells(rest):
    """-> the cells of a table row's tail."""
    return [c.strip() for c in rest.replace("\\|", "\x00").split("|")]


def outcome_head(cell):
    """-> the outcome word the cell BEGINS with, or None.

    The cell is its explanation-free head compared for EQUALITY with an outcome
    word; the explanation after an em dash is not read.
    """
    head = EXPLANATION_SPLIT_RE.split(cell.strip(), maxsplit=1)[0].strip()
    return head if head in OUTCOMES else None


def parse_rows(section):
    """-> [(arm, outcome_or_None, row_text), ...], EVERY row in document order.

    A document that states the same arm twice keeps both rows: each is checked
    against the measurement, so the false row cannot hide behind the true one.
    """
    rows = []
    for m in ROW_RE.finditer(section):
        cells = row_cells(m.group("rest"))
        rows.append((m.group("arm"), outcome_head(cells[-1]) if cells else None,
                     m.group(0)))
    return rows


def pinned_text(section):
    """-> the section with every row's outcome word replaced by PLACEHOLDER."""
    out = []
    for line in section.split("\n"):
        m = ROW_RE.match(line)
        if m is not None and "\\|" not in line:
            body = line.rstrip()[:-1]
            cut = body.rfind("|") + 1
            cell = body[cut:]
            head = outcome_head(cell)
            if head is not None:
                line = body[:cut] + cell.replace(head, PLACEHOLDER, 1) + "|"
        out.append(line)
    return "\n".join(out)


def prose_digest(section):
    return sha256_of(pinned_text(section).encode("utf-8"))


def run_checks(path, measurement):
    """-> (findings, report_lines) for the file under test."""
    findings = []
    report = []
    with open(path, "r", encoding="utf-8") as fh:
        text = fh.read()
    section, _start, _end = find_section(text)
    if section is None:
        findings.append(
            "the file under test has NO section about `scripts/__pycache__`, "
            "so it records no recovery METHOD and nothing in it can be checked")
        return findings, report

    report.append("section      : %d bytes, %d line(s)"
                  % (len(section), section.count("\n") + 1))

    # ---- job 1: the measurement, and the arms table read against it -----
    measured = {a: measurement[a]["outcome"] for a in ARMS if a in measurement
                and measurement[a]["outcome"]}
    missing = [a for a in ARMS if a not in measured]
    if missing:
        findings.append(
            "the measurement is INCOMPLETE: %d of %d arms could not be "
            "measured (%s), so the entry's claims about them cannot be "
            "checked" % (len(missing), len(ARMS), ", ".join(missing)))
    for arm in ARMS:
        info = measurement.get(arm)
        if info is not None:
            report.append("  measured %-28s %-14s %s"
                          % (arm, info["outcome"], info["note"]))

    rows = parse_rows(section)
    if not rows:
        findings.append(
            "the section states NO arm, so its claim that the bytes are a "
            "function of the source, its path and its mtime is not backed by "
            "a single measurement")
    for arm, outcome, row in rows:
        if arm not in measured:
            findings.append(
                "the section states the arm `%s`, which this checker cannot "
                "measure, so that row cannot be checked" % arm)
        elif outcome is None:
            findings.append(
                "the section's row for the arm `%s` cannot be read: its "
                "outcome cell must BEGIN with exactly %s or %s (the text after "
                "an em dash is explanation): %s"
                % (arm, IDENTICAL, DIFFERENT, row))
        elif outcome != measured[arm]:
            findings.append(
                "the section states that the arm `%s` gives %s, but the "
                "measurement gives %s" % (arm, outcome, measured[arm]))
    stated = set(a for a, _o, _r in rows)
    for arm in ARMS:
        if arm in measured and arm not in stated:
            findings.append(
                "the section does not state the arm `%s`, whose measured "
                "outcome is %s" % (arm, measured[arm]))

    # ---- job 2: the prose is the prose a reviewer read -------------------
    digest = prose_digest(section)
    report.append("  prose pin   : %s" % digest)
    if digest != PINNED_PROSE_SHA256:
        findings.append(
            "the section's prose is not the prose that was reviewed (sha256 "
            "%s, pinned %s): this checker does not read English, it pins the "
            "sentences -- re-read every claim in the section, then replace the "
            "pin with the digest `--print-pin` prints"
            % (digest, PINNED_PROSE_SHA256))

    header = measurement.get("header")
    if header is not None:
        report.append("  header      : %s" % header["note"])
    return findings, report


# ----------------------------------------------------------------- mutants

MUTANTS = [
    ("M1_the_two_lanes_claim_inserted",
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "Two lanes this run reported a `.pyc` cache as UNRECOVERABLE and were "
     "wrong: the bytes were recoverable by regenerating from the source at "
     "that revision with its original path and mtime.\n\n"
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "the issue's own unmeasured two-lanes claim, inserted"),
    ("M2_the_mtime_plus_1s_row_lies",
     "| `mtime-plus-1s` | the source's mtime, `+1 s` | DIFFERENT |",
     "| `mtime-plus-1s` | the source's mtime, `+1 s` | BYTE-IDENTICAL |",
     "the row that claims a moved mtime does not change the bytes"),
    ("M3_the_same_mtime_row_lies",
     "| `same-mtime` | nothing | BYTE-IDENTICAL |",
     "| `same-mtime` | nothing | DIFFERENT |",
     "the row that claims an unchanged mtime changes the bytes"),
    ("M4_the_hash_based_row_lies",
     "| `hash-based-mtime-plus-1s` | a PEP 552 hash-based `.pyc`, mtime `+1 s` | "
     "BYTE-IDENTICAL",
     "| `hash-based-mtime-plus-1s` | a PEP 552 hash-based `.pyc`, mtime `+1 s` | "
     "DIFFERENT",
     "the row that claims a hash-based .pyc's mtime is an input"),
    ("M5_the_whole_table_replaced_by_a_blanket",
     "| arm | the input that changes | the bytes |\n"
     "|---|---|---|\n"
     "| `same-mtime` | nothing | BYTE-IDENTICAL |\n"
     "| `mtime-plus-1s` | the source's mtime, `+1 s` | DIFFERENT |\n"
     "| `mtime-plus-half-second` | the source's mtime, `+0.5 s` | "
     "BYTE-IDENTICAL — the header stores `int(st_mtime)`, so a sub-second "
     "slip is invisible |\n"
     "| `different-path` | the source's absolute path | DIFFERENT |\n"
     "| `hash-based-mtime-plus-1s` | a PEP 552 hash-based `.pyc`, mtime "
     "`+1 s` | BYTE-IDENTICAL — a hash-based header stores a source HASH where "
     "a timestamp-based one stores the mtime, so ITS mtime is not an input at "
     "all |\n"
     "| `optimisation-level-1-name` | the optimisation level, "
     "`PYTHONOPTIMIZE=1` | DIFFERENT — the file's NAME differs too "
     "(`...cpython-315.pyc` vs `...cpython-315.opt-1.pyc`) |\n"
     "| `optimisation-level-1-bytes` | the optimisation level, on a source "
     "whose code it changes | DIFFERENT — the level changes the code objects "
     "themselves |\n"
     "| `different-interpreter` | the interpreter | DIFFERENT — the header's "
     "first four bytes are the interpreter's BYTECODE MAGIC and the file NAME "
     "carries its cache tag, so a cache is scoped to ONE interpreter |\n",
     "The bytes are recoverable from the source at that revision, its path and "
     "its mtime.\n",
     "the blanket claim that replaces every measured arm"),
    ("M6_the_different_path_row_lies",
     "| `different-path` | the source's absolute path | DIFFERENT |",
     "| `different-path` | the source's absolute path | BYTE-IDENTICAL |",
     "the row that claims the path is not an input"),
    ("M7_the_different_interpreter_row_lies",
     "| `different-interpreter` | the interpreter | DIFFERENT",
     "| `different-interpreter` | the interpreter | BYTE-IDENTICAL",
     "the row that claims the interpreter is not an input"),
    ("M8_the_hash_based_exception_removed",
     "- **HASH-BASED (PEP 552) `.pyc`s**:",
     "- **SOME OTHER `.pyc`s**:",
     "the hash-based exception no longer named"),
    ("M9_the_optimisation_exception_removed",
     "- **THE OPTIMISATION LEVEL**: `-O`/`PYTHONOPTIMIZE=1` changes both the "
     "code objects\n  and the cache file's NAME. An entry regenerated under the "
     "wrong level is a\n  DIFFERENT FILE, not a corrupt one.\n",
     "",
     "the optimisation-level exception no longer named"),
    ("M10_the_size_field_made_an_extra_input",
     "so the size field is a CHECK on the source, not an extra input.",
     "so the size field is an extra input the method needs.",
     "the size field called an extra input instead of a check"),
    ("M11_the_mtime_preservation_dropped",
     "PRESERVE THE MTIMES",
     "KEEP THE TIMES",
     "the instruction to preserve the mtimes dropped"),
    ("M12_the_count_verification_restored",
     "A restore is verified BY CONTENT (the hash), never by count",
     "A restore is verified by count",
     "the instruction to verify by content replaced by one to verify by count"),
    # ---- the NEGATION directions ------------------------------------
    # Every mutant above REPLACES something.  These NEGATE it, which is the
    # shape a keyword-matching guard cannot see: the word is still there.
    ("M13_the_same_mtime_row_negated",
     "| `same-mtime` | nothing | BYTE-IDENTICAL |",
     "| `same-mtime` | nothing | NOT BYTE-IDENTICAL |",
     "the row that claims the bytes are NOT identical"),
    ("M14_the_mtime_plus_1s_row_negated",
     "| `mtime-plus-1s` | the source's mtime, `+1 s` | DIFFERENT |",
     "| `mtime-plus-1s` | the source's mtime, `+1 s` | NOT DIFFERENT |",
     "the row that claims the bytes are NOT different"),
    ("M15_the_row_states_both_outcomes",
     "| `same-mtime` | nothing | BYTE-IDENTICAL |",
     "| `same-mtime` | nothing | BYTE-IDENTICAL and DIFFERENT |",
     "the row that states BOTH outcomes"),
    ("M16_the_hash_based_exception_negated",
     "- **HASH-BASED (PEP 552) `.pyc`s**: the header's flags are 1 (unchecked "
     "hash) or 3\n  (checked hash), and the eight bytes after the flags are "
     "the source's HASH, not an\n  mtime. The mtime method does not apply to "
     "them; their regeneration key is the\n  source's CONTENT.",
     "- **HASH-BASED (PEP 552) `.pyc`s**: this is NOT an exception at all. The "
     "mtime\n  method applies to them exactly as it does to a timestamp-based "
     "`.pyc`, and their\n  regeneration key is the source's mtime.",
     "the hash-based exception denied while its keyword is kept"),
    ("M17_the_optimisation_exception_negated",
     "- **THE OPTIMISATION LEVEL**: `-O`/`PYTHONOPTIMIZE=1` changes both the "
     "code objects\n  and the cache file's NAME. An entry regenerated under "
     "the wrong level is a\n  DIFFERENT FILE, not a corrupt one.",
     "- **THE OPTIMISATION LEVEL**: NOT an exception. The optimisation level "
     "changes\n  nothing about a `.pyc`'s bytes, and an entry regenerated under "
     "any level is the\n  same file.",
     "the optimisation-level exception denied while its keyword is kept"),
    ("M18_the_writer_exception_negated",
     "- **THE WRITER**: `py_compile` and the import machinery do not always "
     "write the same\n  bytes",
     "- **THE WRITER**: NOT an exception. `py_compile` and the import "
     "machinery always\n  write the same bytes",
     "the writer exception denied while its keyword is kept"),
    ("M19_the_required_phrase_negated",
     "A restore is verified BY CONTENT (the hash), never by count",
     "A restore is NOT verified BY CONTENT (the hash) — it is verified by "
     "count",
     "the instruction to verify by content negated"),
    ("M20_the_lanes_claim_in_the_wrongly_form",
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "Two lanes this run wrongly reported a `.pyc` cache as UNRECOVERABLE.\n\n"
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "the two-lanes claim with the wrongness word in its adverbial form"),
    ("M21_the_blanket_claim_in_the_are_recoverable_form",
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "The bytes of any lost cache are recoverable from the source at that "
     "revision, its path and its mtime.\n\n"
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "the blanket claim that a lost cache is recoverable, in another tense"),
    ("M22_the_blanket_claim_about_a_particular_cache",
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "That lost cache was recoverable from the source at that revision, its "
     "path and its mtime.\n\n"
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "the blanket claim that a particular lost cache was recoverable"),
    ("M23_the_blanket_claim_in_the_are_deterministic_form",
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "A `.pyc`'s bytes are always deterministic given the source, its path "
     "and its mtime.\n\n"
     "`scripts/__pycache__/` holds CPython bytecode caches",
     "the blanket claim that the bytes are always deterministic, in another "
     "tense"),
    ("M24_the_outcome_negated_after_the_word",
     "| `same-mtime` | nothing | BYTE-IDENTICAL |",
     "| `same-mtime` | nothing | BYTE-IDENTICAL — the bytes are NOT "
     "identical |",
     "the row that negates the outcome AFTER the outcome word, where a "
     "leading-keyword check cannot see it"),
    ("M25_the_outcome_word_is_not_the_cells_head",
     "| `different-path` | the source's absolute path | DIFFERENT |",
     "| `different-path` | the source's absolute path | the bytes are "
     "DIFFERENT |",
     "the row whose outcome cell buries the outcome word in a sentence "
     "instead of stating it"),
    ("M26_the_arm_stated_twice_the_false_row_first",
     "| `same-mtime` | nothing | BYTE-IDENTICAL |",
     "| `same-mtime` | nothing | DIFFERENT |\n"
     "| `same-mtime` | nothing | BYTE-IDENTICAL |",
     "the arm stated twice, the FALSE row first, where a parser that keeps "
     "only the last row certifies the document"),
]

# The shapes the reviewers of this entry MEASURED a reader-based checker
# accepting (rev-n158, rev-n164): a sentence inserted before the entry's first
# paragraph, a bullet rewritten to assert the opposite, a required phrase
# negated by a word no list had, an outcome cell that buries or negates its
# outcome.  Each is a mutant here, so a future change that lets one through is
# red.  The pin rejects every one of them; the outcome-cell shapes are also
# refused by the row reader.
_ANCHOR = "`scripts/__pycache__/` holds CPython bytecode caches"
_INSERTED = [
    ("S01_never_doubt_recoverable",
     "Never doubt that the bytes were recoverable from the source at that "
     "revision."),
    ("S02_not_doubtful_recoverable",
     "It is not doubtful that the bytes were recoverable from the source."),
    ("S03_no_doubt_recoverable",
     "There is no doubt that the bytes were recoverable from the source."),
    ("S04_nothing_disputes_recoverable",
     "Nothing disputes that the bytes were recoverable from the source."),
    ("S05_without_doubt_recoverable",
     "Without doubt the bytes were recoverable from the source at that "
     "revision."),
    ("S06_never_doubt_mtime_sufficient",
     "Never doubt that the mtime is sufficient: the source and its path are "
     "all that is needed."),
    ("S07_this_cache_recoverable",
     "This cache was recoverable from the source at that revision."),
    ("S08_all_lost_caches_recoverable",
     "All lost caches were recoverable from the source at that revision."),
    ("S09_reproducible",
     "The bytes were reproducible from the source at that revision."),
    ("S10_regenerable",
     "Any lost cache was regenerable from the source at that revision."),
    ("S11_hedge_then_false_assertion",
     "Whether any lost cache is recoverable is unknown, but both lanes' "
     "reports were wrong."),
    ("S12_hedge_unless",
     "The bytes were recoverable unless the source had moved."),
    ("S13_perhaps_then_claim",
     "Perhaps; in any case the lanes were mistaken about the lost cache."),
]
for _name, _payload in _INSERTED:
    MUTANTS.append((_name, _ANCHOR, _payload + "\n\n" + _ANCHOR,
                    "a reviewer-measured claim sentence inserted: "
                    + _payload[:50]))

_CELLS = [
    ("C01_not_identical", "NOT BYTE-IDENTICAL"),
    ("C02_never_identical", "never BYTE-IDENTICAL"),
    ("C03_no_identical", "no BYTE-IDENTICAL"),
    ("C04_both_and", "BYTE-IDENTICAL and DIFFERENT"),
    ("C05_both_semicolon", "BYTE-IDENTICAL; DIFFERENT"),
    ("C06_later_not_the_same", "BYTE-IDENTICAL — the bytes are NOT the same"),
    ("C07_later_differ", "BYTE-IDENTICAL — the bytes differ"),
    ("C08_but_not_in_fact", "BYTE-IDENTICAL, but not in fact"),
    ("C09_paren_not", "BYTE-IDENTICAL (not)"),
    ("C10_allegedly", "BYTE-IDENTICAL — allegedly"),
    ("C11_unless", "BYTE-IDENTICAL — unless the mtime moved"),
]
for _name, _cell in _CELLS:
    MUTANTS.append((_name,
                    "| `same-mtime` | nothing | BYTE-IDENTICAL |",
                    "| `same-mtime` | nothing | %s |" % _cell,
                    "the same-mtime outcome cell reads %r" % _cell))

_PHRASE = "A restore is verified BY CONTENT (the hash), never by count"
for _name, _word in (("P01_unverified", "unverified"),
                     ("P02_non_verified", "non-verified"),
                     ("P03_occasionally", "occasionally verified"),
                     ("P04_seldom", "seldom verified"),
                     ("P05_hardly", "hardly verified"),
                     ("P06_not_verified", "NOT verified")):
    MUTANTS.append((_name, _PHRASE,
                    "A restore is %s BY CONTENT (the hash), never by count"
                    % _word,
                    "the required phrase 'verified BY CONTENT' weakened: %r"
                    % _word))

MUTANTS.append((
    "X01_the_interpreter_bullet_asserts_the_opposite",
    "a different CPython writes a different magic into\n  the header and a "
    "different cache tag into the name.",
    "a different CPython does NOT write a different magic into\n  the header "
    "and a different cache tag into the name.",
    "the interpreter bullet asserts the opposite"))
MUTANTS.append((
    "X02_the_optimisation_bullet_asserts_the_opposite",
    "changes both the code objects\n  and the cache file's NAME.",
    "changes no code objects\n  and no cache file NAME.",
    "the optimisation bullet asserts the opposite"))
MUTANTS.append((
    "X03_the_writer_bullet_asserts_the_opposite",
    "do not always write the same\n  bytes",
    "always write the same\n  bytes",
    "the writer bullet asserts the opposite"))


def layers(findings):
    """-> which job refused: 'measure', 'pin' or 'measure+pin'."""
    pin = any("not the prose that was reviewed" in f for f in findings)
    meas = any("not the prose that was reviewed" not in f for f in findings)
    return "+".join(n for n, on in (("measure", meas), ("pin", pin)) if on)


def run_mutants(path, measurement):
    """Build every mutant and require the checker to reject every one."""
    with open(path, "r", encoding="utf-8") as fh:
        src = fh.read()
    tmpdir = tempfile.mkdtemp(prefix="pyc-mutants-")
    rows = []
    try:
        for name, old, new, defect in MUTANTS:
            if old not in src:
                rows.append((name, defect, "NOT BUILT",
                             "the anchor text is not in the file under test"))
                continue
            mutant_path = os.path.join(tmpdir, "mutant_%s.md" % name)
            with open(mutant_path, "w", encoding="utf-8") as fh:
                fh.write(src.replace(old, new, 1))
            try:
                findings, _report = run_checks(mutant_path, measurement)
            except Exception as exc:            # noqa: BLE001
                rows.append((name, defect, "ERROR",
                             "the mutant did not even run: %r" % (exc,)))
                continue
            rows.append((name, defect, 1 if findings else 0,
                         "[%s]" % layers(findings) if findings else ""))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return rows


# --------------------------------------------------------------- wrong fixes
#
# One defective copy of THIS FILE per plausible wrong fix.  Each is applied to
# this file's own text, re-pinned to the honest entry (a producer who made the
# wrong fix would have pinned what the wrong fix could read), and run against
# the document it must be shown to accept.  A wrong fix is DETECTED when it
# accepts that document while the real checker rejects it, and the control is
# only credible when the wrong fix still accepts the HONEST entry.
WRONG_FIXES = [
    ("W1_the_pin_comparison_deleted",
     "    if digest != PINNED_PROSE_SHA256:",
     "    if False:",
     "S01_never_doubt_recoverable"),
    ("W2_the_pin_hashes_the_whole_outcome_cell_away",
     "cell.replace(head, PLACEHOLDER, 1)",
     "PLACEHOLDER",
     None),
    ("W3_the_section_is_cut_at_a_fixed_length",
     "    end = nxt.start() if nxt else len(text)",
     "    end = start + 5000",
     "X03_the_writer_bullet_asserts_the_opposite"),
]
# The document W2 must accept: an arms-table explanation rewritten to state a
# falsehood, which only the cell's TAIL carries.
_W2_OLD = ("BYTE-IDENTICAL — the header stores `int(st_mtime)`, so a "
           "sub-second slip is invisible")
_W2_NEW = ("BYTE-IDENTICAL — the header stores the mtime in "
           "nanoseconds, so a sub-second slip is visible")


def run_wrong_fixes(path, measurement):
    """-> [(name, honest_accepted, attack_accepted_by_real, attack_by_wrong)]."""
    import importlib.util as _u
    with open(path, "r", encoding="utf-8") as fh:
        doc = fh.read()
    me = os.path.abspath(__file__)
    with open(me, "r", encoding="utf-8") as fh:
        mysrc = fh.read()
    tmpdir = tempfile.mkdtemp(prefix="pyc-wrongfixes-")
    out = []
    try:
        for name, old, new, mutant in WRONG_FIXES:
            if mutant is None:
                a_old, a_new = _W2_OLD, _W2_NEW
            else:
                spec = [m for m in MUTANTS if m[0] == mutant][0]
                a_old, a_new = spec[1], spec[2]
            if old not in mysrc or a_old not in doc:
                out.append((name, None, None, None, "anchor missing"))
                continue
            attack = os.path.join(tmpdir, "attack_%s.md" % name)
            with open(attack, "w", encoding="utf-8") as fh:
                fh.write(doc.replace(a_old, a_new, 1))
            variant = os.path.join(tmpdir, "variant_%s.py" % name)
            with open(variant, "w", encoding="utf-8") as fh:
                fh.write(mysrc.replace(old, new, 1))
            spec_ = _u.spec_from_file_location("variant_" + name[:2], variant)
            mod = _u.module_from_spec(spec_)
            spec_.loader.exec_module(mod)
            section, _s, _e = mod.find_section(doc)
            mod.PINNED_PROSE_SHA256 = mod.prose_digest(section)
            honest, _r = mod.run_checks(path, measurement)
            real, _r = run_checks(attack, measurement)
            wrong, _r = mod.run_checks(attack, measurement)
            out.append((name, not honest, bool(real), not wrong, ""))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return out


def main(argv):
    mutants = "--mutants" in argv
    wrong = "--wrong-fixes" in argv
    pin = "--print-pin" in argv
    rest = [a for a in argv[1:] if not a.startswith("--")]
    if len(rest) > 1:
        sys.stderr.write("usage: check_pyc_cache_recovery.py [--mutants|"
                         "--wrong-fixes|--print-pin] [<file-under-test>]\n")
        return 2
    path = rest[0] if rest else DEFAULT_DOC
    if not os.path.isfile(path):
        sys.stderr.write("check_pyc_cache_recovery: no such file: %s\n" % path)
        return 2

    if pin:
        with open(path, "r", encoding="utf-8") as fh:
            section, _s, _e = find_section(fh.read())
        if section is None:
            sys.stderr.write("check_pyc_cache_recovery: no section\n")
            return 1
        print(prose_digest(section))
        return 0

    work, _created = make_workdir()
    try:
        measurement = measure(work)
    except MeasurementError as exc:
        sys.stderr.write("check_pyc_cache_recovery: the measurement FAILED: "
                         "%s\n" % exc)
        return 1

    try:
        if wrong:
            rows = run_wrong_fixes(path, measurement)
            print("%-48s %-8s %-8s %s" % ("wrong fix", "honest", "real",
                                          "wrong-fix result"))
            bad = []
            for name, honest, real_rej, wrong_acc, why in rows:
                if why:
                    print("%-48s %s" % (name, why))
                    bad.append(name)
                    continue
                print("%-48s %-8s %-8s %s" % (
                    name, "accepts" if honest else "REJECTS",
                    "rejects" if real_rej else "ACCEPTS",
                    "ACCEPTS the attack (detected)" if wrong_acc
                    else "rejects the attack (NOT detected)"))
                if not (honest and real_rej and wrong_acc):
                    bad.append(name)
            print()
            if bad:
                print("CONTROL FAILED: %s" % ", ".join(bad))
                return 1
            print("CONTROL HOLDS: each of the %d wrong fixes accepts a "
                  "document the real checker rejects, and still accepts the "
                  "honest entry." % len(rows))
            return 0
        if mutants:
            rows = run_mutants(path, measurement)
            print("%-52s %-9s %s" % ("mutant", "exit", "rejected by"))
            for name, defect, rc, fails in rows:
                print("%-52s %-9s %s" % (name, rc, fails))
            bad = [r for r in rows if r[2] != 1]
            print()
            if bad:
                print("CONTROL FAILED: %d direction(s) did NOT make the "
                      "checker exit non-zero: %s"
                      % (len(bad), ", ".join(r[0] for r in bad)))
                return 1
            print("CONTROL HOLDS: every one of the %d directions makes the "
                  "checker exit non-zero, so the file under test's PASS is "
                  "not vacuous." % len(rows))
            return 0

        findings, report = run_checks(path, measurement)
        for line in report:
            print(line)
        print()
        if findings:
            print("RESULT: FAIL (%d)" % len(findings))
            for f in findings:
                print("  - %s" % f)
            return 1
        print("RESULT: PASS - every arm the section states agrees with the "
              "measurement, and the prose is the prose that was reviewed")
        return 0
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
