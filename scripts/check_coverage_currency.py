#!/usr/bin/env python3
"""check_coverage_currency.py - ratchet the rule corpus's coverage MATRIX
(tests/conformance/rules/coverage.tsv) against the corpus it describes (#10321).

WHY THIS EXISTS. `tests/conformance/rules/coverage.tsv` is the corpus's
answer to "which documented section has no case yet". It is a GENERATED
file: every field in it is a pure function of

    (a) the normative documents  docs/Bezel_Language_Spec.md
                                   docs/Bezel_Standard_Library.md
    (b) the case corpus          tests/conformance/rules/cases/
    (c) the hand-written acks    tests/conformance/rules/coverage_acks.tsv

and it carries no hand-authored content of its own (unlike its sibling
coverage_acks.tsv, which IS hand-authored and is linted by the corpus).

Nobody checked that it was CURRENT. Measured on r30-c1 (tip 1ce343e53,
2026-12-04): the committed matrix was 507 diff lines behind the tree it
described - 253 rows with stale counts, plus a section (spec 28.15) the
documents had gained since the matrix was last regenerated at spec v0.346.
So the matrix that answers "which section has no case" was answering from a
corpus that no longer existed, and NOTHING in the gate could see it:

    grep -rn "coverage.tsv" scripts/          -> no hits
    scripts/ratchet_sweep.sh                  -> runs every check_*.py the
                                                 gate names; none read it
    tests/conformance/rules/test_rules.py     -> references only the acks

WHAT "CURRENT" MEANS HERE, PRECISELY. The file is generated, so its
currency is not a judgement but an identity:

    the committed coverage.tsv is exactly what `coverage.py` writes for the
    current documents and the current corpus.

Two weaker candidates were considered and rejected:

  * "the SET of sections covered" (which sections have a case, and their
    `state`). That answers only the matrix's headline question and leaves
    its payload - the per-section case counts - free to lie, which is the
    harm #10321 names ("the section counts it reports are the counts of an
    older extraction"). It also falsifies the corpus README's own claim
    that "reviewing the diff of that file is how a wave's real effect is
    read": a diff that changes nothing is exactly what a stale matrix
    produces.
  * "the CASE IDENTIFIERS". The matrix does not carry identifiers, and
    adding them would turn a 437-line summary into an 11k-line dump. The
    authoritative case -> section mapping already exists and is ALREADY
    gated: manifest.tsv has one row per case with its doc/section, and
    `corpus.py check` (run by the gate's rule-corpus phase) fails when the
    manifest is stale. So the per-case mapping is covered; what the matrix
    adds is the aggregate over it - which is what this check measures.

THE RATCHET. The check cannot demand byte-equality on the day it lands:
the matrix is 254 rows behind right now, and a check that lands RED is a
defect, not a feature. So the staleness is BANKED, in
scripts/coverage_currency.baseline, and the bank is EXACT - the rule every
sibling ratchet in this family uses (scripts/internal_residual.baseline,
scripts/stdlib_citation_sections.baseline): the SET of stale rows the
baseline names must be EXACTLY the set the tree has.

  * a row that is stale and NOT banked  -> FAIL (new staleness)
  * a row that is banked and is NOT stale -> FAIL (stale headroom: the
    matrix moved and the bank was not re-banked, so the bank hides room for
    a future regression)
  * a banked row whose COMMITTED text was edited in place -> FAIL (the
    baseline pins the committed text, so a hand edit cannot pass as the
    banked staleness)
  * a matrix whose SHAPE changed (header, row order, duplicate key) -> FAIL
    hard and unbankable: the comparison itself is undefined

--update re-banks, and REFUSES to RAISE the banked count without --force:
landing more staleness is a deliberate act, not a side effect of running a
command.

Once the matrix is regenerated (`python3 tests/conformance/rules/coverage.py`
- the same discipline the corpus already keeps for manifest.tsv, which
`corpus.py check` gates) the bank empties and the check is byte-equality.

Usage:
    scripts/check_coverage_currency.py --self-test
    scripts/check_coverage_currency.py --strict
    scripts/check_coverage_currency.py --update [--force]
    scripts/check_coverage_currency.py --report

Exit codes:
    0  the matrix's staleness is exactly the banked staleness
    1  the matrix is not current (or the bank does not match the tree)
    2  the check could not measure (missing documents, missing corpus, a
       corrupt baseline) - FAIL CLOSED, never a green
"""

import argparse
import hashlib
import importlib.util
import os
import sys

# #10334: the verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose: a committed gate test copies a checker into a
# synthetic tree without its neighbours and asserts an exact exit code, so a
# hard import would turn that row red.  The fallback SAYS the identity is
# unknown rather than dropping it silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULES_DIR = os.path.join(REPO, "tests", "conformance", "rules")
DOCS_DIR = os.path.join(REPO, "docs")
MATRIX = os.path.join(RULES_DIR, "coverage.tsv")
BANK = os.path.join(REPO, "scripts", "coverage_currency.baseline")

KINDS = ("changed", "missing", "phantom")


class CheckError(Exception):
    """The check could not measure. Always a failure, never a pass."""


def load_coverage_module():
    """The matrix's OWN generator, imported from its file.

    The check must not carry a second derivation of the matrix: it compares
    the committed file against what `coverage.py` writes, so it uses
    coverage.py. Loaded by path (not by name) so a third-party `coverage`
    package in site-packages cannot shadow it.
    """
    path = os.path.join(RULES_DIR, "coverage.py")
    if not os.path.exists(path):
        raise CheckError("missing the matrix generator: " + path)
    spec = importlib.util.spec_from_file_location(
        "bezel_rules_coverage", path)
    module = importlib.util.module_from_spec(spec)
    try:
        spec.loader.exec_module(module)
    except Exception as exc:                     # noqa: BLE001 - fail closed
        raise CheckError("cannot run the matrix generator %s: %s"
                         % (path, exc))
    return module


def digest(text):
    """A short digest of a committed row's text."""
    return hashlib.sha256(text.encode("utf-8")).hexdigest()[:16]


def parse_matrix(text):
    """(header, rows). A row is {"key", "fields", "raw"}.

    The key is (doc, section): the pair that names a row of the matrix.
    """
    lines = text.split("\n")
    if not lines or not lines[0].strip():
        raise CheckError("the matrix is empty")
    header = lines[0]
    rows = []
    for number, line in enumerate(lines[1:], start=2):
        if not line.strip():
            continue
        fields = line.split("\t")
        if len(fields) < 2 or not fields[0] or not fields[1]:
            raise CheckError("matrix line %d has no (doc, section) key: %r"
                             % (number, line[:80]))
        rows.append({"key": (fields[0], fields[1]),
                     "fields": fields,
                     "raw": line})
    return header, rows


def diff(committed_text, fresh_text):
    """(stale entries, hard problems).

    An entry is {"key", "kind", "digest"}:
      changed  - the row exists in both and its fields differ
      missing  - the regeneration has the row and the committed file does not
      phantom  - the committed file has the row and the regeneration does not
    A hard problem is a shape change: the comparison is undefined, so it is
    not bankable.
    """
    committed_header, committed_rows = parse_matrix(committed_text)
    fresh_header, fresh_rows = parse_matrix(fresh_text)
    hard = []

    if committed_header != fresh_header:
        hard.append("the matrix's HEADER differs from the regeneration:\n"
                    "  committed: %r\n  fresh:     %r"
                    % (committed_header, fresh_header))

    committed_keys = [r["key"] for r in committed_rows]
    fresh_keys = [r["key"] for r in fresh_rows]
    for label, keys in (("committed", committed_keys), ("fresh", fresh_keys)):
        if len(set(keys)) != len(keys):
            hard.append("the %s matrix has a DUPLICATE (doc, section) key - "
                        "the comparison is undefined" % label)

    committed_set, fresh_set = set(committed_keys), set(fresh_keys)
    if committed_set == fresh_set and committed_keys != fresh_keys:
        hard.append("the committed rows are not in the documents' order - "
                    "regenerate the matrix")

    committed_by_key = {r["key"]: r for r in committed_rows}
    fresh_by_key = {r["key"]: r for r in fresh_rows}

    entries = []
    for row in committed_rows:
        key = row["key"]
        if key not in fresh_by_key:
            entries.append({"key": key, "kind": "phantom",
                            "digest": digest(row["raw"])})
        elif fresh_by_key[key]["fields"] != row["fields"]:
            entries.append({"key": key, "kind": "changed",
                            "digest": digest(row["raw"])})
    for row in fresh_rows:
        if row["key"] not in committed_by_key:
            entries.append({"key": row["key"], "kind": "missing",
                            "digest": "-"})

    order = {key: i for i, key in enumerate(fresh_keys)}
    entries.sort(key=lambda e: (order.get(e["key"], len(order)), e["key"]))

    if not entries and not hard and committed_text != fresh_text:
        hard.append("the committed file differs from the regeneration but no "
                    "row differs (whitespace or a final newline) - the matrix "
                    "is byte-equality-checked, so this is a difference")
    return entries, hard


def render_bank(entries):
    """The baseline file's text for a set of stale entries."""
    out = [BANK_HEADER.rstrip("\n"), ""]
    out.append("count: %d" % len(entries))
    for entry in entries:
        out.append("row:\t%s\t%s\t%s\t%s"
                   % (entry["key"][0], entry["key"][1], entry["kind"],
                      entry["digest"]))
    return "\n".join(out) + "\n"


def parse_bank(text):
    """(count, entries) from a baseline's text.

    entries maps (doc, section) -> (kind, digest).
    """
    count = None
    entries = {}
    for number, line in enumerate(text.split("\n"), start=1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        if line.startswith("count:"):
            raw = line.split(":", 1)[1].strip()
            if not raw.isdigit():
                raise CheckError("baseline line %d: count is not a number: %r"
                                 % (number, line))
            count = int(raw)
            continue
        if line.startswith("row:"):
            parts = line.split("\t")
            if len(parts) != 5:
                raise CheckError("baseline line %d: a row: line needs "
                                 "(doc, section, kind, digest): %r"
                                 % (number, line))
            key = (parts[1], parts[2])
            if parts[3] not in KINDS:
                raise CheckError("baseline line %d: unknown kind %r"
                                 % (number, parts[3]))
            if key in entries:
                raise CheckError("baseline line %d: duplicate row key %r"
                                 % (number, key))
            entries[key] = (parts[3], parts[4])
            continue
        raise CheckError("baseline line %d: unrecognised line: %r"
                         % (number, line))
    if count is None:
        raise CheckError("the baseline has no `count:` line")
    if count != len(entries):
        raise CheckError("the baseline says count: %d but carries %d row: "
                         "lines" % (count, len(entries)))
    return count, entries


def evaluate(entries, bank_count, bank_entries):
    """The ratchet. Returns a list of problems (empty = pass)."""
    problems = []
    measured = {e["key"]: e for e in entries}

    for key in sorted(set(measured) - set(bank_entries)):
        problems.append(
            "stale row NOT in the baseline: %s %s (%s) - the matrix has "
            "fallen behind; regenerate it and re-bank"
            % (key[0], key[1], measured[key]["kind"]))
    for key in sorted(set(bank_entries) - set(measured)):
        problems.append(
            "baseline row is NO LONGER stale: %s %s - the matrix moved and "
            "the bank was not re-banked (stale headroom); re-bank with "
            "--update" % (key[0], key[1]))
    for key in sorted(set(measured) & set(bank_entries)):
        bank_kind, bank_digest = bank_entries[key]
        entry = measured[key]
        if entry["kind"] != bank_kind:
            problems.append(
                "banked row %s %s changed KIND: the baseline says %s, the "
                "tree says %s" % (key[0], key[1], bank_kind, entry["kind"]))
        if entry["digest"] != bank_digest:
            problems.append(
                "banked row %s %s was EDITED IN PLACE: the baseline pins "
                "its committed text, and the edit is not the banked "
                "staleness" % (key[0], key[1]))
    if len(measured) != bank_count:
        problems.append("the baseline's count (%d) does not match the "
                        "measured count (%d)" % (bank_count, len(measured)))
    return problems


def measure():
    """(fresh text, stale entries, hard problems, ack problems).

    Raises CheckError when the tree cannot be measured at all.
    """
    module = load_coverage_module()
    if not os.path.isdir(DOCS_DIR):
        raise CheckError("missing the documents: " + DOCS_DIR)
    if not os.path.exists(MATRIX):
        raise CheckError("missing the matrix: " + MATRIX
                         + " - regenerate it with "
                           "python3 tests/conformance/rules/coverage.py")
    try:
        rows, _invariants, _c_per_section, problems = module.build(
            DOCS_DIR, RULES_DIR)
    except Exception as exc:                     # noqa: BLE001 - fail closed
        raise CheckError("the matrix generator failed: %s" % exc)
    fresh_text = module.render(rows)

    # The matrix's own lint: an ack naming a case that does not exist is a
    # lint error (the corpus README says so), and it changes the matrix's
    # `state` column, so it is part of what this check measures. Nothing
    # else enforces it today. `build()` folds the ack lint into the corpus
    # lint it returns, so the acks are parsed here, separately, to tell the
    # two apart.
    case_rows, _case_problems = module.corpus.load_cases(
        os.path.join(RULES_DIR, "cases"))
    _acks, ack_problems = module.parse_acks(
        os.path.join(RULES_DIR, "coverage_acks.tsv"),
        {row["case-id"] for row in case_rows})

    with open(MATRIX, encoding="utf-8") as handle:
        committed_text = handle.read()
    entries, hard = diff(committed_text, fresh_text)
    return fresh_text, entries, hard, ack_problems, problems


def read_bank(path=BANK, missing_ok=False):
    """(count, entries) from the baseline file on disk."""
    if not os.path.exists(path):
        if missing_ok:
            return 0, {}
        raise CheckError("missing the baseline: " + path
                         + " - the check cannot measure the matrix's "
                           "staleness without it")
    with open(path, encoding="utf-8") as handle:
        return parse_bank(handle.read())


def report(entries, fresh_text):
    """The stale rows, with what the committed file says and what is true."""
    _header, fresh_rows = parse_matrix(fresh_text)
    fresh_by_key = {r["key"]: r for r in fresh_rows}
    with open(MATRIX, encoding="utf-8") as handle:
        _h, committed_rows = parse_matrix(handle.read())
    committed_by_key = {r["key"]: r for r in committed_rows}
    for entry in entries:
        key = entry["key"]
        print("%-7s %-9s %-8s" % (key[0], key[1], entry["kind"]))
        if key in committed_by_key:
            print("    committed: " + committed_by_key[key]["raw"])
        if key in fresh_by_key:
            print("    fresh:     " + fresh_by_key[key]["raw"])


def self_test():
    """Prove the detector still detects. Build-free and synthetic.

    A checker that cannot detect a mismatch proves nothing when it reports
    a match, so the gate runs this first - the same rule every sibling
    ratchet in this family follows.
    """
    ok = True

    def chk(description, condition):
        nonlocal ok
        print("  [%s] %s" % ("ok" if condition else "FAIL", description))
        if not condition:
            ok = False

    columns = ("doc", "section", "title", "density", "appendix-c", "cases",
               "accept", "quiet", "reject", "warn", "run", "state")
    header = "\t".join(columns)

    def matrix(*rows):
        out = [header]
        for row in rows:
            out.append("\t".join(str(field) for field in row))
        return "\n".join(out) + "\n"

    section = ("spec", "1", "Lexical Structure", 0, 0, 0, 0, 0, 0, 0, 0,
               "n/a")
    subsection = ("spec", "1.1", "Source files", 0, 0, 1, 1, 0, 0, 0, 0,
                  "covered")
    fresh = matrix(section, subsection)

    entries, hard = diff(fresh, fresh)
    chk("an identical matrix has no stale rows",
        not entries and not hard)

    stale_counts = list(subsection)
    stale_counts[5] = 0
    stale_counts[6] = 0
    entries, hard = diff(matrix(section, tuple(stale_counts)), fresh)
    chk("a stale case count is detected",
        len(entries) == 1 and entries[0]["kind"] == "changed"
        and entries[0]["key"] == ("spec", "1.1"))

    entries, hard = diff(matrix(section), fresh)
    chk("a section the committed file lacks is detected",
        len(entries) == 1 and entries[0]["kind"] == "missing")

    phantom = ("spec", "9.9", "A section the documents do not have", 0, 0, 0,
               0, 0, 0, 0, 0, "n/a")
    entries, hard = diff(matrix(section, subsection, phantom), fresh)
    chk("a section the documents do not have is detected",
        len(entries) == 1 and entries[0]["kind"] == "phantom")

    entries, hard = diff(fresh.replace(header, header + "\textra"), fresh)
    chk("a changed header is detected as a shape change",
        bool(hard) and not entries)

    entries, hard = diff(matrix(subsection, section), fresh)
    chk("rows out of document order are detected as a shape change",
        bool(hard))

    entries, hard = diff(matrix(section, subsection, section), fresh)
    chk("a duplicate (doc, section) key is detected as a shape change",
        bool(hard))

    entries, hard = diff(fresh + "   \n", fresh)
    chk("a whitespace-only difference is detected as a shape change",
        bool(hard))

    # The ratchet's own arithmetic.
    entries, _hard = diff(matrix(section, tuple(stale_counts)), fresh)
    bank = {entry["key"]: (entry["kind"], entry["digest"]) for entry in entries}
    chk("a stale row that is not banked fails",
        bool(evaluate(entries, 0, {})))
    chk("the banked staleness passes",
        not evaluate(entries, len(entries), bank))
    chk("a banked row that is no longer stale fails (stale headroom)",
        bool(evaluate([], len(entries), bank)))
    edited = dict(bank)
    key = entries[0]["key"]
    edited[key] = (bank[key][0], "0" * 16)
    chk("a banked row edited in place fails",
        bool(evaluate(entries, len(entries), edited)))
    chk("the baseline round-trips",
        parse_bank(render_bank(entries))
        == (len(entries), bank))

    # The real tree: the generator must run and the matrix must parse. A
    # checker that measured nothing must never report a clean pass.
    try:
        fresh_text, real_entries, real_hard, ack_problems, _problems = measure()
        chk("the matrix generator runs on this tree",
            bool(fresh_text.split("\n")))
        with open(MATRIX, encoding="utf-8") as handle:
            committed_rows = parse_matrix(handle.read())[1]
        chk("the committed matrix parses", len(committed_rows) > 0)
        chk("the ack lint is empty on this tree", not ack_problems)
        print("  (the tree's matrix is %d row(s) behind the regeneration)"
              % len(real_entries))
        del real_hard
    except CheckError as exc:
        chk("the matrix generator runs on this tree (%s)" % exc, False)

    print("check_coverage_currency --self-test: "
          + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def strict():
    """The gate mode: the tree's staleness must be exactly the bank's."""
    try:
        _fresh, entries, hard, ack_problems, corpus_problems = measure()
    except CheckError as exc:
        print("check_coverage_currency: ERROR: " + str(exc)
              + _ratchet_suffix(REPO), file=sys.stderr)
        return 2

    if hard:
        print("check_coverage_currency: FAIL - the matrix's SHAPE changed, "
              "which no baseline can bank:" + _ratchet_suffix(REPO),
              file=sys.stderr)
        for problem in hard:
            print("  " + problem.replace("\n", "\n  "), file=sys.stderr)
        return 1

    if ack_problems:
        print("check_coverage_currency: FAIL - the matrix's own lint is red "
              "(an ack naming a case that does not exist changes the "
              "matrix's `state` column):" + _ratchet_suffix(REPO),
              file=sys.stderr)
        for problem in ack_problems:
            print("  " + problem, file=sys.stderr)
        return 1

    # The corpus's own lint is the corpus phase's business (`corpus.py lint`
    # fails on it in the same phase); the ack lint is this check's, because
    # an ack changes the matrix's `state` column.
    for problem in corpus_problems:
        if problem in ack_problems:
            continue
        print("check_coverage_currency: note - the corpus's own lint: "
              + problem)

    try:
        bank_count, bank_entries = read_bank()
    except CheckError as exc:
        print("check_coverage_currency: ERROR: " + str(exc), file=sys.stderr)
        return 2

    problems = evaluate(entries, bank_count, bank_entries)
    if problems:
        print("check_coverage_currency: FAIL - the coverage matrix is not "
              "current (issue #10321):" + _ratchet_suffix(REPO),
              file=sys.stderr)
        for problem in problems:
            print("  " + problem, file=sys.stderr)
        print("  regenerate with: python3 tests/conformance/rules/coverage.py"
              "\n  then re-bank with: "
              "scripts/check_coverage_currency.py --update", file=sys.stderr)
        return 1

    if bank_count:
        print("check_coverage_currency: OK (%d row(s) of the matrix are "
              "behind the corpus, exactly the amount banked in %s - the "
              "matrix itself is NOT current; regenerate it to make it so)"
              % (bank_count, os.path.relpath(BANK, REPO))
              + _ratchet_suffix(REPO))
    else:
        print("check_coverage_currency: OK (the coverage matrix is current: "
              "it is exactly what coverage.py regenerates)"
              + _ratchet_suffix(REPO))
    return 0


def update(force):
    """Re-bank the tree's staleness. Refuses to RAISE the bank without
    --force: landing more staleness is a deliberate act."""
    try:
        _fresh, entries, hard, ack_problems, _problems = measure()
    except CheckError as exc:
        print("check_coverage_currency: ERROR: " + str(exc), file=sys.stderr)
        return 2
    if hard:
        print("check_coverage_currency: ERROR - the matrix's shape changed, "
              "which cannot be banked:", file=sys.stderr)
        for problem in hard:
            print("  " + problem.replace("\n", "\n  "), file=sys.stderr)
        return 1
    if ack_problems:
        print("check_coverage_currency: ERROR - the matrix's own lint is "
              "red; fix the acks before banking:", file=sys.stderr)
        for problem in ack_problems:
            print("  " + problem, file=sys.stderr)
        return 1

    try:
        bank_count, _bank_entries = read_bank(missing_ok=True)
    except CheckError as exc:
        print("check_coverage_currency: ERROR: " + str(exc), file=sys.stderr)
        return 2

    if len(entries) > bank_count and not force:
        print("check_coverage_currency: refusing to raise the baseline from "
              "%d to %d stale row(s) without --force - landing more "
              "staleness is a deliberate act" % (bank_count, len(entries)),
              file=sys.stderr)
        return 1

    with open(BANK, "w", encoding="utf-8") as handle:
        handle.write(render_bank(entries))
    print("check_coverage_currency: banked %d stale row(s) in %s"
          % (len(entries), os.path.relpath(BANK, REPO)))
    if len(entries):
        print("  the matrix is still behind the corpus: regenerate it with "
              "python3 tests/conformance/rules/coverage.py and re-bank")
    return 0


BANK_HEADER = """\
# coverage_currency.baseline - the ratchet for the rule corpus's coverage
# MATRIX, tests/conformance/rules/coverage.tsv (issue #10321).
#
# WHAT THIS FILE IS. coverage.tsv is a GENERATED file: every field in it is
# a pure function of the documents (docs/Bezel_Language_Spec.md,
# docs/Bezel_Standard_Library.md), the case corpus
# (tests/conformance/rules/cases/) and the hand-written acks
# (tests/conformance/rules/coverage_acks.tsv). Its currency therefore means
# ONE THING: the committed matrix is exactly what
# `python3 tests/conformance/rules/coverage.py` writes for the current
# documents and the current corpus.
#
# WHY A BASELINE AT ALL. The matrix was 507 diff lines behind the tree it
# described when this ratchet landed (measured 2026-12-04 on r30-c1: 253
# rows with stale counts, plus spec 28.15, a section the documents had
# gained since the matrix was last regenerated at spec v0.346). A check
# that lands RED is a defect, so that staleness is banked HERE and is
# burned down deliberately.
#
# THE BANK IS THE TREE'S STALENESS, and it is re-banked with
#   scripts/check_coverage_currency.py --update
# Regenerating the matrix empties it:
#   python3 tests/conformance/rules/coverage.py
# and then the check is byte-equality - the committed matrix must be exactly
# what coverage.py writes. A commit that adds cases to the corpus must
# therefore regenerate the matrix, exactly as it must run `corpus.py build`
# for manifest.tsv.
#
# THE BANK IS EXACT, NOT A CEILING (the rule every sibling ratchet in this
# family uses - see scripts/internal_residual.baseline and
# scripts/stdlib_citation_sections.baseline): the SET of stale rows named
# below must be EXACTLY the set the tree has. A row that is stale and not
# named here is NEW staleness and fails; a row named here that is no longer
# stale is STALE HEADROOM (the matrix moved and the bank was not re-banked,
# so the bank hides room for a future regression) and fails too.
#
# Each `row:` line carries the row KEY (doc, section), the KIND of
# staleness, and a digest of the row's COMMITTED text. The digest is what
# makes a hand edit of a banked row fail instead of passing as the banked
# staleness. No line number: a line-numbered key would fail on every
# unrelated commit that moved a row.
#
# Regenerate with:  scripts/check_coverage_currency.py --update
# --update REFUSES to RAISE the count without --force: landing more
# staleness is a deliberate act.
#
# To make the matrix CURRENT (and this bank empty), regenerate it:
#   python3 tests/conformance/rules/coverage.py
#   scripts/check_coverage_currency.py --update
# The matrix is then checked for byte-equality, exactly like manifest.tsv.
"""


def main(argv):
    parser = argparse.ArgumentParser(
        description="ratchet the rule corpus's coverage matrix")
    parser.add_argument("--self-test", action="store_true",
                        help="prove the detector still detects (build-free)")
    parser.add_argument("--strict", action="store_true",
                        help="gate mode: the matrix's staleness must be "
                             "exactly the banked staleness")
    parser.add_argument("--update", action="store_true",
                        help="re-bank the tree's staleness (refuses to raise "
                             "the count without --force)")
    parser.add_argument("--force", action="store_true",
                        help="permit --update to raise the banked count")
    parser.add_argument("--report", action="store_true",
                        help="print the stale rows, committed value against "
                             "the regenerated one")
    args = parser.parse_args(argv)

    if args.self_test:
        return self_test()
    if args.update:
        return update(args.force)
    if args.report:
        try:
            fresh_text, entries, hard, _ack, _problems = measure()
        except CheckError as exc:
            print("check_coverage_currency: ERROR: " + str(exc),
                  file=sys.stderr)
            return 2
        for problem in hard:
            print("SHAPE: " + problem)
        report(entries, fresh_text)
        return 1 if hard else 0
    if args.strict:
        return strict()

    parser.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
