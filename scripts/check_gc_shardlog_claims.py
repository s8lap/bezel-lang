#!/usr/bin/env python3
"""check_gc_shardlog_claims.py -- a SEMANTIC CLAIM CHECKER for #10407.

WHY THIS FILE EXISTS.  Issue #10407's fix adds two rows to
`scripts/gate/tests/test_gc_shardlog_needle.py` and corrects two false
sentences -- in that file's docstring and in the commit body.  A PROSE change
cannot turn a test row red, so its fail-without has to be a CLAIM CHECKER: a
tool that MEASURES what the prose talks about and COMPARES the prose's claims
with the measurement.  This file is that tool.  Its measuring half is
`scripts/gc_shardlog_claims_probe.py`.

THE DEFECTS THIS TOOL EXISTS TO CATCH.  The commit that was rejected for
#10407 shipped two false statements:

  F1  The docstring's exclusion clause said that "a wrong fix that broke BOTH
      of them at once would still satisfy every row here".  That is the
      MIRROR IMAGE of the truth: the combined mutant (drop `canon` AND use
      the SHORTEST suffix) makes BOTH new rows RED, so it does NOT satisfy
      every row.  The caveat the bundle cannot rule out is the mirror image
      of the sentence that shipped.

  F2  The word "base" was used for a tree the commit body never named, and
      against THIS COMMIT'S OWN PARENT TREE (`59098e23e2`) the claim "the
      `two_newline` row is RED on the base as well ... a regression row for
      the base too" is FALSE -- all five rows are GREEN there, and that tree
      KEEPS a two-newline root.  The false sentence was the row's own
      justification for existing.

WHAT IS CHECKED.  A CLAIM is a line of the file under test (or of the commit
body) of the form

    MEASURED, tree `<revision>`: the RED rows are `<row>`, `<row>` ...
    MEASURED, mutant `combined`: the RED rows are `<row>`, `<row>` ...

and a PER-ROW claim is a sentence that says a row is RED or GREEN:

    the `<row>` row is RED on tree `<revision>`
    the `<row>` row is GREEN there        <- "there" is the subject the text
                                            named most recently before it

The checker MEASURES the claim: it runs the file under test's own rows
against the tree the claim names -- or against the `combined` mutant of that
tree -- and takes the set of rows that FAIL.  The claim must EQUAL the
measurement.  A claim that names a revision the repository does not have, or
a row the file does not define, is a finding too: it cannot be measured, and
this tool does not pretend otherwise.

The rows are named by a SHORT name (`live`, `below`, `unrelated`,
`two_newline`, `symlinked`), each of which must resolve to EXACTLY ONE row of
the file under test.  A short name that resolves to no row, or to two, is a
finding -- so a row that is renamed cannot silently stop being checked.

THE BOUND OF THIS COVERAGE, STATED PRECISELY.  A claim is measured ONLY when
it is written in one of the TWO forms above.  Three rules make the bound
hard rather than silent:

  * a line that READS like a claim -- it starts with `MEASURED,` and names a
    kind -- but is not in the checked form is a FINDING, not a silent pass;
  * a claim whose row names are written in prose (not backticked) is a
    FINDING, because the prose cannot be compared with the measurement;
  * a per-row claim that names NO measurable subject is REPORTED, with its
    count, and is NOT measured: this tool does not claim to have checked it.

What this tool therefore does NOT measure: a claim whose subject is named in
prose rather than as a revision (e.g. "RED under the `%` slip"), and a claim
about a mutant other than `combined`.  Those are reported as unmeasured
rather than claimed to be checked.  The number of unmeasured claims is in
the report, so the bound is visible and not merely asserted.

Three PROSE rules complement the measurement, because the prose is what the
reviewer rejected:

  * every tree reference must NAME its tree, so the file under test may not
    use the word "base" at all: an unqualified "the base" is exactly the
    defect F2 is;
  * the caveat sentence -- the one that says a wrong fix "would still satisfy
    every row here" -- must be the caveat that broke NEITHER of the two
    wrong fixes at once.  The sentence that broke BOTH of them is the false
    one, and it is rejected here;
  * the sentence that says what the combined mutant does must state a COUNT,
    and that count must equal the MEASURED number of rows the combined mutant
    fails.  So the prose is compared with the measurement, not with a word.

THE VACUITY GUARD.  If NO claim could be checked, the tool FAILS: a checker
that checks nothing must never report green.

THE MUTANT CONTROL.  `--mutants` builds one mutant per direction and
requires this checker to reject EVERY one of them: a checker that would have
passed a defect is not a checker.  Two of those mutants change a claim's OWN
numbers (a replacement count that is neither the tree's nor the mutant's),
so the control proves the tool MEASURES rather than pattern-matching a word.

THE CONTROL COVERS BOTH PERMANENT RECORDS.  The file under test is one of
them; the COMMIT MESSAGE is the other, and the message path had NO control
at all.  The message mutants are SYNTHETIC COMMITS, built with
`git commit-tree`: they carry a mutated message and NO REF points at them.
`--mutants` therefore REQUIRES `--commit <sha>`: a control that did not
cover the message path would be a control a reader could not trust.

No `assert` statement is used anywhere in this file, and it is run under
PYTHONOPTIMIZE=1 as well as under the default interpreter -- under -O an
`assert` would be stripped and a check built on one would pass vacuously
(#10379).

`sys.dont_write_bytecode` is set before anything is imported, so running this
file cannot leave a `.pyc` behind in `scripts/__pycache__`.
"""

import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))

# A CLAIM, as it is written in the file under test and in the commit body.
# The subject is a REVISION (which may carry a `^`) for a tree, or the name of
# a mutant; the row list is the set of rows the claim says are RED, and "NONE"
# is the empty set.
#
# THE CLAIM FORM IS SPLIT IN TWO, because the row list must not be allowed to
# run away: the HEAD names the subject, and the ROW LIST ends at the first
# period or at the next claim.  The OLD grammar took "everything up to the
# next period" as the row list, so a claim that was missing its period
# swallowed the claim that FOLLOWED it -- and the tool then reported a
# finding about a ROW NAME that was never claimed at all.
CLAIM_HEAD_RE = re.compile(
    r"MEASURED,\s*(?P<kind>tree|trees|revision|revisions|mutant|mutation)\s+"
    r"`(?P<subject>[^`]+)`\s*:",
    re.I)

# The phrase that says what the claim is about.  Every other spelling of it
# is NOT the checked form, and a line that reads like a claim but is not in
# the checked form is a FINDING (see `claim_shape_findings`).
CLAIM_VERB_RE = re.compile(
    r"(?P<verb>the\s+RED\s+rows\s+are|the\s+rows\s+that\s+FAIL\s+are|"
    r"the\s+rows\s+that\s+fail\s+are|the\s+failing\s+rows\s+are)\s*",
    re.I)

# The END of the row list: the first period, or the next claim.  A claim that
# is missing its period therefore cannot swallow the claim that follows it.
ROW_STOP_RE = re.compile(r"\.|MEASURED\s*,", re.I)

# The row names: BACKTICKED short names.  A row name written in prose is not
# a row name this tool can compare with the measurement, and a claim that
# writes its row names in prose is a FINDING.
ROW_TOKEN_RE = re.compile(r"`([^`]+)`")

# The empty set, spelled NONE -- and spelled it ALONE.  A row list that SAYS
# NONE and then names a row does NOT spell the empty set, and reading it as
# one SILENTLY DROPS the row name -- so a claim that names a RED row after the
# word NONE would be attested as true.  So the empty-set test is anchored to
# the WHOLE row list, never to its first word (see `row_list_is_empty`).
NONE_RE = re.compile(r"\bNONE\b")

# A LINE that reads like a claim: it starts with `MEASURED,` and names a
# kind.  Every such line must be COVERED by a parsed claim, or the claim it
# reads like cannot be measured -- and a tool that cannot measure it must say
# so rather than pass it.
CLAIM_SHAPE_LINE_RE = re.compile(
    r"^[ \t]*MEASURED\s*,\s*(?:tree|trees|revision|revisions|mutant|mutation)\b",
    re.I | re.M)

# A PER-ROW claim: a sentence that says a row is RED or GREEN.  The row is
# named by a backticked short name; the SUBJECT is the tree or mutant the
# sentence names, or -- when the sentence says "there" -- the subject the
# text named most recently BEFORE this sentence.
ROW_CLAIM_RE = re.compile(
    r"`(?P<row>[^`]+)`(?=(?P<mid>[^.;]{0,160}?)\b(?:is|are)\s+"
    r"(?P<state>RED|GREEN)\b)",
    re.I)

# A REVISION, spelled as a backticked revision-shaped token.
REVISION_RE = re.compile(r"`(?P<rev>[0-9a-f]{4,40}\^?)`")

# A MUTANT, spelled as a backticked name after the word "mutant".
MUTANT_SUBJECT_RE = re.compile(
    r"\b(?:mutant|mutation)\s+`(?P<name>[^`]+)`", re.I)

# A BACK-REFERENCE: the sentence says "there" (or "that tree") instead of
# naming its subject.
BACKREF_RE = re.compile(
    r"\bthere\b|\bthat\s+(?:tree|mutant|revision|commit)\b", re.I)

# The short name each row is addressed by, and the row's FULL name.  A short
# name that is in this table must match its row EXACTLY, and a short name
# that is not in it must match EXACTLY ONE row of the file under test as a
# substring.  A short name that matches no row, or two, is a finding -- so a
# row that is renamed cannot silently stop being checked.
ROW_ALIASES = {
    'live': 'test_the_newline_root_keeps_the_shard_log_dir_a_live_process_is_in',
    'below': ('test_the_newline_root_keeps_the_shard_log_dir_a_live_process_'
              'is_in_below'),
    'unrelated': ('test_the_newline_root_does_not_keep_a_shard_log_dir_an_'
                  'unrelated_live_process_is_in'),
    'two_newline': ('test_the_two_newline_root_keeps_the_shard_log_dir_a_live_'
                    'process_is_in'),
    'symlinked': ('test_the_symlinked_root_keeps_the_shard_log_dir_a_live_'
                  'process_is_in'),
}

WORD2NUM = {
    'ONE': 1, 'TWO': 2, 'THREE': 3, 'FOUR': 4, 'FIVE': 5,
    'SIX': 6, 'SEVEN': 7, 'EIGHT': 8, 'NINE': 9, 'TEN': 10,
}
COUNT_RE = re.compile(r"\b(ONE|TWO|THREE|FOUR|FIVE|SIX|SEVEN|EIGHT|NINE|TEN)\b")

# The sentence that carries the caveat, and the word that makes it TRUE.
# The patterns are WHITESPACE-FLEXIBLE: the prose is wrapped at 72 columns, so
# a phrase can straddle a line break, and a check that only matched the
# unwrapped spelling would pass on a wrapped sentence.
CAVEAT_RE = re.compile(r"would\s+still\s+satisfy\s+every\s+row\s+here", re.I)
CAVEAT_TRUTH_RE = re.compile(r"\bneither\b", re.I)

# The sentence that says what the COMBINED mutant does, and the count it
# must state.
COMBINED_RE = re.compile(r"broke\s+BOTH\s+of\s+them\s+at\s+once", re.I)

# The word that must not appear as a TREE REFERENCE: an unqualified "the
# base" is exactly the defect F2 is.  In the FILE UNDER TEST the word may not
# appear at all -- that file is a permanent source.  In a COMMIT MESSAGE it
# may appear inside a QUOTATION, because a body that corrects the wording has
# to be able to quote the wording it corrects.
BASE_RE = re.compile(r"\bbase\b", re.I)
QUOTED_SPAN_RE = re.compile(r"\"[^\"]*\"|`[^`]*`", re.S)

# A sentence boundary: a period followed by whitespace or the end of the text.
SENTENCE_SPLIT_RE = re.compile(r"\.(?=\s|$)")


class Finding(Exception):
    """A finding, raised where it is found and collected by the caller."""


def load_probe():
    """Load the measuring half BY PATH (no __pycache__ entry can shadow it)."""
    spec = importlib.util.spec_from_file_location(
        'gsc_probe', os.path.join(HERE, 'gc_shardlog_claims_probe.py'))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def git(repo, *args):
    """-> the stdout of a git command in `repo`, or raise."""
    proc = subprocess.run(["git", "-C", repo] + list(args),
                          capture_output=True, text=True)
    if proc.returncode != 0:
        raise Finding("`git %s` failed: %s" % (" ".join(args),
                                               proc.stderr.strip()))
    return proc.stdout


def find_repo(path):
    """-> the repository that holds `path`, or None."""
    directory = os.path.dirname(os.path.abspath(path)) or "."
    proc = subprocess.run(["git", "-C", directory, "rev-parse",
                           "--show-toplevel"], capture_output=True, text=True)
    if proc.returncode != 0:
        return None
    return proc.stdout.strip()


def row_list_is_empty(raw):
    """-> True when the row list `raw` spells the EMPTY SET.

    The empty set is spelled NONE, and it is spelled it ALONE: a row list
    that says NONE and then names a row is NOT the empty set.  The test is
    therefore anchored to the WHOLE list (`fullmatch`), never to its first
    word -- an anchored match on the first word answers the question "does
    this list BEGIN with NONE?" and throws away the rest of the list with
    it, which is how a claim naming a RED row after NONE came to be read as
    a claim naming no row at all.

    The spelling is CASE-SENSITIVE, as the rest of this grammar is: `NONE`
    is the empty set, and `none` is a row list this tool cannot compare.
    """
    return NONE_RE.fullmatch(raw.strip()) is not None


def parse_claims(text):
    """-> [(kind, subject, rows, raw, span)] for every claim in `text`.

    `rows` is None when the claim's HEAD was read but its verb was not: such
    a claim is not in the checked form, and the caller turns it into a
    finding rather than silently ignoring it.  `raw` is the claim's row text
    as written, and `span` is the text the claim covers.
    """
    out = []
    for m in CLAIM_HEAD_RE.finditer(text):
        kind = m.group("kind").lower()
        if kind in ("trees", "revision", "revisions"):
            kind = "tree"
        elif kind == "mutation":
            kind = "mutant"
        subject = m.group("subject").strip()
        vm = CLAIM_VERB_RE.search(text, m.end())
        if vm is None:
            out.append((kind, subject, None, None, (m.start(), m.end())))
            continue
        pos = vm.end()
        stop = ROW_STOP_RE.search(text, pos)
        end = stop.start() if stop else len(text)
        raw = text[pos:end]
        # The row list is read WHOLE.  The word NONE contributes no row
        # name, so a list that IS the word NONE names no row and IS the
        # empty set -- and a list that says NONE and then names a row names
        # that row, and is measured like any other list.  The list is never
        # truncated at the word NONE, because truncating it SILENTLY DROPS
        # the row name and lets a false claim through.
        rows = []
        if not row_list_is_empty(raw):
            rows = [t.strip() for t in ROW_TOKEN_RE.findall(raw)]
        out.append((kind, subject, rows, raw, (m.start(), end)))
    return out


def sentences(text):
    """-> the sentences of `text`."""
    out = []
    start = 0
    for m in SENTENCE_SPLIT_RE.finditer(text):
        out.append(text[start:m.end()])
        start = m.end()
    if text[start:].strip():
        out.append(text[start:])
    return out


def resolve_row(token, rows):
    """-> the row the short name names, or raise a Finding."""
    if token in ROW_ALIASES:
        wanted = ROW_ALIASES[token]
        if wanted in rows:
            return wanted
        raise Finding("the claim names the row %r, which the file under test "
                      "does not define (its rows are: %s)"
                      % (token, ", ".join(rows)))
    candidates = [r for r in rows if token in r]
    if not candidates:
        raise Finding("the claim names the row %r, which the file under test "
                      "does not define (its rows are: %s)"
                      % (token, ", ".join(rows)))
    if len(candidates) > 1:
        raise Finding("the claim names the row %r, which matches %d rows of "
                      "the file under test (%s), so it cannot be measured"
                      % (token, len(candidates), ", ".join(candidates)))
    return candidates[0]


def arm_script(repo, tree, kind, subject, probe):
    """-> (arm name, the script text) for one claim's subject."""
    if kind == "tree":
        sha = git(repo, "rev-parse", "--verify", subject + "^{commit}").strip()
        text = git(repo, "show", "%s:scripts/gc_scratch.sh" % sha)
        return "tree_" + sha[:10], text
    if kind == "mutant":
        if subject != "combined":
            raise Finding("the claim names the mutant %r, and this checker "
                          "knows only `combined` (drop `canon` AND use the "
                          "SHORTEST suffix)" % subject)
        sha = git(repo, "rev-parse", "--verify", tree + "^{commit}").strip()
        text = git(repo, "show", "%s:scripts/gc_scratch.sh" % sha)
        return "mutant_combined", probe.combined_mutant(text)
    raise Finding("the claim names an unknown kind of subject: %r" % kind)


def measure_subject(repo, tree, kind, subject, probe, test_file, support,
                    module, workdir, cache):
    """-> (the rows that FAILED, the arm's rc) for one claim's subject."""
    key = (kind, subject)
    if key in cache:
        return cache[key]
    name, script = arm_script(repo, tree, kind, subject, probe)
    rows, rc, _out = probe.measure(workdir, name, script, test_file, support,
                                   module)
    cache[key] = (rows, rc)
    return rows, rc


def base_findings(text, what, quoted_ok):
    """-> the findings for the word `base`, which must name its tree."""
    out = []
    spans = [(m.start(), m.end()) for m in QUOTED_SPAN_RE.finditer(text)]
    for m in BASE_RE.finditer(text):
        if quoted_ok and any(s <= m.start() < e for s, e in spans):
            # Inside a quotation: the prose is QUOTING the wording it
            # corrects, which is not a tree reference.
            continue
        line = text.count("\n", 0, m.start()) + 1
        out.append("%s uses the word `base` at line %d without naming a "
                    "tree: every tree reference must name its revision, "
                    "because TWO different trees are in play (this commit's "
                    "own PARENT TREE `59098e23e2` and the pre-#10399 tree "
                    "`59098e23e2^`) and one word for both of them is what "
                    "made the shipped claim false" % (what, line))
    return out


def check_prose(text, what, findings, out, combined_count, quoted_ok=False):
    """-> the prose rules: every tree named, and the prose that is measured.

    `combined_count` is the MEASURED number of rows the `combined` mutant
    fails, or None when that arm was not measured.
    """
    findings.extend(base_findings(text, what, quoted_ok))
    for sentence in sentences(text):
        if CAVEAT_RE.search(sentence) is not None:
            if CAVEAT_TRUTH_RE.search(sentence) is None:
                findings.append("%s carries the caveat sentence 'would still "
                                "satisfy every row here' WITHOUT the word "
                                "`neither`: the wrong fix that breaks BOTH of "
                                "the two missed wrong fixes at once does NOT "
                                "satisfy every row -- it fails BOTH of the "
                                "rows that name them, which is measured and "
                                "not asserted" % what)
        if COMBINED_RE.search(sentence) is not None:
            counts = COUNT_RE.findall(sentence)
            if not counts:
                findings.append("%s says what the COMBINED mutant does but "
                                "states no COUNT, so the prose cannot be "
                                "compared with the measurement" % what)
            elif combined_count is not None:
                for word in counts:
                    number = WORD2NUM[word.upper()]
                    if number != combined_count:
                        findings.append(
                            "%s says the combined mutant fails %s of the rows "
                            "that name them, but the MEASUREMENT says it "
                            "fails %d" % (what, word.upper(), combined_count))


def claim_shape_findings(text, what, claims):
    """-> the findings for the lines that READ like a claim but are not one.

    A line that starts with `MEASURED,` and names a kind is a claim-shaped
    line.  If no parsed claim covers it, then it is a claim this tool cannot
    measure, and a tool that cannot measure it must say so: this is the
    guard that closes the FORM-BOUND escape, where a false claim written in
    a spelling the tool does not parse would otherwise pass unnoticed.
    """
    covered = set()
    for _kind, _subject, _rows, _raw, span in claims:
        first = text.count("\n", 0, span[0]) + 1
        last = text.count("\n", 0, span[1]) + 1
        for line in range(first, last + 1):
            covered.add(line)
    out = []
    for m in CLAIM_SHAPE_LINE_RE.finditer(text):
        line = text.count("\n", 0, m.start()) + 1
        if line in covered:
            continue
        out.append("%s has a line at %d that READS like a claim "
                    "(`MEASURED, <kind> ...`) but is NOT in the checked claim "
                    "form, so this tool cannot measure it: a claim is "
                    "measured only when it reads `MEASURED, tree|mutant "
                    "`<subject>`: the RED rows are `<row>` ...` (or `NONE`)"
                    % (what, line))
    return out


def row_claims(text, rows):
    """-> [(row token, RED|GREEN, the sentence, the subject or None)].

    A PER-ROW claim is a sentence that says a row is RED or GREEN.  The
    subject is the revision the sentence names; when the sentence does not
    name one but says "there", the subject is the one the text named most
    recently BEFORE this sentence.  A claim with no subject at all is
    returned with subject None: it cannot be measured, and the caller
    REPORTS it rather than pretending it was checked.
    """
    out = []
    last = None
    for sentence in sentences(text):
        named = None
        rm = REVISION_RE.search(sentence)
        if rm is not None:
            named = ("tree", rm.group("rev"))
        else:
            mm = MUTANT_SUBJECT_RE.search(sentence)
            if mm is not None:
                named = ("mutant", mm.group("name").strip())
        for m in ROW_CLAIM_RE.finditer(sentence):
            token = m.group("row").strip()
            if token not in rows and token not in ROW_ALIASES:
                continue
            subject = named
            if subject is None and BACKREF_RE.search(sentence) is not None:
                subject = last
            out.append((token, m.group("state").upper(), sentence, subject))
        if named is not None:
            last = named
    return out


def check_row_claims(text, what, rows, repo, tree, path, support, module,
                      workdir, cache, findings, out, probe):
    """-> the findings for the PER-ROW claims, and the report lines."""
    unresolved = 0
    for token, state, sentence, subject in row_claims(text, rows):
        if subject is None:
            unresolved += 1
            continue
        kind, name = subject
        try:
            full = resolve_row(token, rows)
            measured, _rc = measure_subject(repo, tree, kind, name, probe,
                                            path, support, module, workdir,
                                            cache)
        except Finding as exc:
            findings.append("the claim that the row %r is %s on %r could not "
                            "be measured: %s" % (token, state, name, exc))
            continue
        is_red = full in measured
        if (state == "RED") != is_red:
            findings.append(
                "the sentence that says the row %r is %s on %r is FALSE: the "
                "measurement says the RED rows are [%s]"
                % (token, state, name, ", ".join(sorted(measured))))
        else:
            out.append("      row %r is %s on %s %r: measured"
                       % (token, state, kind, name))
    if unresolved:
        out.append("      %d per-row claim(s) name no measurable subject, so "
                   "they were NOT measured (a claim whose subject is not "
                   "named is not a claim this tool can measure)" % unresolved)
    return unresolved


def check_claims(text, what, claims, rows, repo, tree, path, support, module,
                 workdir, cache, probe):
    """-> (findings, out, checked, combined_count) for the claims in `text`."""
    findings = []
    out = []
    checked = 0
    combined_count = None
    for kind, subject, claimed, raw, _span in claims:
        if claimed is None:
            findings.append("%s reads like a claim but is NOT in the checked "
                            "claim form, so this tool cannot measure it"
                            % what)
            out.append("      %s %r: NOT IN THE CHECKED FORM"
                       % (kind, subject))
            continue
        if raw.strip() and not row_list_is_empty(raw) and not claimed:
            findings.append(
                "%s names the RED rows in a spelling this tool cannot "
                "compare with the measurement: the row names must be "
                "BACKTICKED short names (or the word NONE), so a claim that "
                "writes them in prose cannot be measured at all" % what)
            out.append("      %s %r: ROW NAMES NOT IN THE CHECKED SPELLING"
                       % (kind, subject))
            continue
        try:
            claimed_rows = sorted(resolve_row(t, rows) for t in claimed)
            measured, rc = measure_subject(repo, tree, kind, subject, probe,
                                           path, support, module, workdir,
                                           cache)
        except Finding as exc:
            findings.append("the claim about %r could not be measured: %s"
                            % (subject, exc))
            out.append("      %s %r: UNMEASURABLE" % (kind, subject))
            continue
        checked += 1
        if kind == "mutant" and subject == "combined":
            combined_count = len(measured)
        if sorted(measured) != claimed_rows:
            findings.append(
                "the claim about %r says the RED rows are [%s], but the "
                "measurement says [%s]" % (subject, ", ".join(claimed_rows),
                                           ", ".join(sorted(measured))))
        else:
            out.append("      %s %r: claimed [%s] == measured [%s] (rc=%d)"
                       % (kind, subject, ", ".join(claimed_rows),
                          ", ".join(sorted(measured)), rc))
    return findings, out, checked, combined_count


def run_checks(path, repo, tree, workdir, probe, cache=None):
    """-> (findings, the report lines) for the file under test."""
    findings = []
    out = []
    with open(path, "r", encoding="utf-8") as fh:
        text = fh.read()
    rows = probe.rows_of(text)
    if not rows:
        findings.append("the file under test defines no row at all, so there "
                        "is nothing to measure")
    module = os.path.splitext(os.path.basename(path))[0]
    support = os.path.join(os.path.dirname(os.path.abspath(path)),
                           "orch_tools_support.py")
    claims = parse_claims(text)
    if cache is None:
        cache = {}
    claim_findings, claim_out, checked, combined_count = check_claims(
        text, "the file under test", claims, rows, repo, tree, path, support,
        module, workdir, cache, probe)
    findings.extend(claim_findings)
    out.extend(claim_out)
    findings.extend(claim_shape_findings(text, "the file under test", claims))
    check_row_claims(text, "the file under test", rows, repo, tree, path,
                      support, module, workdir, cache, findings, out, probe)
    if checked == 0:
        findings.append("NO claim could be checked, so this checker says "
                        "nothing about the file under test")
    check_prose(text, "the file under test", findings, out, combined_count)
    out.insert(0, "file under test   : %s" % path)
    out.insert(1, "rows defined      : %d" % len(rows))
    out.insert(2, "claims found      : %d" % len(claims))
    out.insert(3, "claims checked    : %d" % checked)
    return findings, out


# --------------------------------------------------------------------------
# The mutant control: one mutant per direction, each of which must make the
# checker exit non-zero.  A checker that passes the file under test and fails
# nothing else proves nothing.
#
# THE CONTROL COVERS BOTH PERMANENT RECORDS.  The file under test is one of
# them; the COMMIT MESSAGE is the other, and the message path had NO control
# at all -- so a defect in the message path could not be caught by the
# control.  The message mutants are SYNTHETIC COMMITS, built with
# `git commit-tree`: they carry a mutated message, and NO REF points at them.
# --------------------------------------------------------------------------

# The file mutants: (name, the anchor as a REGEX, its replacement, what the
# mutant is).  The anchors are regexes because the message wraps its prose at
# 72 columns, and a mutant must hit the anchor EXACTLY ONCE.
MUTANTS = [
    ('M1_the_false_caveat_restored',
     r"broke\s+NEITHER\s+of\s+them\s+at\s+once",
     'broke BOTH of them at once',
     'the false caveat: the wrong fix that breaks BOTH of the two wrong '
     'fixes at once does NOT satisfy every row'),
    ('M2_the_combined_mutant_understated',
     r"MEASURED, mutant `combined`: the RED rows are `two_newline` and "
     r"`symlinked`\.",
     'MEASURED, mutant `combined`: the RED rows are `two_newline`.',
     'a replacement count that is neither the mutant\'s nor the tree\'s'),
    ('M3_the_parent_tree_misstated',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are `two_newline`.',
     'a claim that this commit\'s own PARENT TREE fails a row it passes'),
    ('M4_the_pre_10399_tree_misstated',
     r"MEASURED, tree `59098e23e2\^`: the RED rows are `live`, `below`, "
     r"`unrelated` and `two_newline`\.",
     'MEASURED, tree `59098e23e2^`: the RED rows are NONE.',
     'a claim that the pre-#10399 tree fails no row at all'),
    ('M5_the_unqualified_base_restored',
     r"the pre-#10399 tree \(`59098e23e2\^`\)",
     'the base',
     'an unqualified tree reference: the word `base` for two different trees'),
    ('M6_the_terminator_missing',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are `two_newline`',
     'a claim with NO terminating period: the row list must not run on '
     'into the claim that follows it'),
    ('M7_the_verb_changed',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the rows that FAIL are `two_newline`.',
     'a claim whose VERB is spelled differently'),
    ('M8_the_kind_changed',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, revision `59098e23e2`: the RED rows are `two_newline`.',
     'a claim whose KIND is spelled differently'),
    ('M9_the_row_names_not_backticked',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are two_newline.',
     'a claim whose row names are written in prose, so they cannot be '
     'compared with the measurement'),
    ('M10_the_subject_not_backticked',
     r"MEASURED, mutant `combined`: the RED rows are `two_newline` and "
     r"`symlinked`\.",
     'MEASURED, mutant combined: the RED rows are `two_newline`.',
     'a claim whose subject is written in prose, so it cannot be measured'),
    ('M11_the_per_row_form',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are NONE.  The '
     '`two_newline` row is RED there.',
     'a false claim in the PER-ROW form: the coverage is not FORM-BOUND'),
    ('M12_the_none_prefixed_row_list',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are NONE and `two_newline`.',
     'a row list that EXTENDS the empty set with a row: the empty set is '
     'spelled NONE ALONE, so a row named AFTER the word NONE is a row, and '
     'it must be measured like any other'),
]

# The MESSAGE mutants: the same directions, against the OTHER permanent
# record.  The anchors are the same regexes, because the message carries the
# same three claim lines and the same caveat sentence.
MESSAGE_MUTANTS = [
    ('MM1_the_false_caveat_restored',
     r"broke\s+NEITHER\s+of\s+them\s+at\s+once",
     'broke BOTH of them at once',
     'the false caveat, in the COMMIT MESSAGE: the wrong fix that breaks '
     'BOTH of the two wrong fixes at once does NOT satisfy every row'),
    ('MM2_the_parent_tree_misstated',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are `two_newline`.',
     'a false claim in the COMMIT MESSAGE: this commit\'s own PARENT TREE '
     'fails no row at all'),
    ('MM3_the_per_row_form',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are NONE.  The '
     '`two_newline` row is RED there.',
     'a false claim in the PER-ROW form, in the COMMIT MESSAGE: the '
     'coverage is not FORM-BOUND'),
    ('MM4_the_terminator_missing',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the RED rows are `two_newline`',
     'a claim with NO terminating period, in the COMMIT MESSAGE'),
    ('MM5_the_verb_changed',
     r"MEASURED, tree `59098e23e2`: the RED rows are NONE\.",
     'MEASURED, tree `59098e23e2`: the rows that FAIL are `two_newline`.',
     'a claim whose VERB is spelled differently, in the COMMIT MESSAGE'),
]


def apply_mutant(src, anchor, replacement):
    """-> (the mutated text, the number of times the anchor matched).

    A mutant that hits the anchor ZERO times is not the mutant this control
    claims to make, so it is NOT BUILT.  The FIRST hit is the one that is
    mutated, and the number of hits is reported, so a reader can see how
    many places the anchor covers.
    """
    matches = list(re.finditer(anchor, src))
    if not matches:
        return src, 0
    out = re.sub(anchor, lambda _m: replacement, src, count=1)
    return out, len(matches)


def make_synthetic_commit(repo, base_commit, message):
    """-> a synthetic commit sha whose message is `message`.

    The commit is built with `git commit-tree`, so NO REF points at it: it
    is an unreferenced object, and no branch moves.
    """
    tree = git(repo, "rev-parse", "%s^{tree}" % base_commit).strip()
    env = dict(os.environ)
    env.update({"GIT_AUTHOR_NAME": "check_gc_shardlog_claims",
                "GIT_AUTHOR_EMAIL": "checker@example.invalid",
                "GIT_COMMITTER_NAME": "check_gc_shardlog_claims",
                "GIT_COMMITTER_EMAIL": "checker@example.invalid",
                "GIT_AUTHOR_DATE": "2026-01-01T00:00:00+00:00",
                "GIT_COMMITTER_DATE": "2026-01-01T00:00:00+00:00"})
    proc = subprocess.run(["git", "-C", repo, "commit-tree", tree, "-p",
                           base_commit],
                          input=message, capture_output=True, text=True,
                          env=env)
    if proc.returncode != 0:
        raise Finding("`git commit-tree` failed: %s" % proc.stderr.strip())
    return proc.stdout.strip()


def run_mutants(path, repo, tree, commit, workdir, probe):
    """Build every mutant and require the checker to reject every one."""
    with open(path, "r", encoding="utf-8") as fh:
        src = fh.read()
    env_rows = []
    tmpdir = tempfile.mkdtemp(prefix="gsc-mutants-")
    support = os.path.join(os.path.dirname(os.path.abspath(path)),
                           "orch_tools_support.py")
    module = os.path.splitext(os.path.basename(path))[0]
    base_rows = probe.rows_of(src)
    try:
        if os.path.isfile(support):
            shutil.copy2(support, os.path.join(tmpdir, "orch_tools_support.py"))
        # The MEASUREMENT cache is shared by the mutants: a measurement
        # depends on the tree or the mutant, not on the prose that states
        # the claim, so the arms are measured once.  The cache is NOT shared
        # with a mutant whose ROWS differ, because the rows are what the
        # measurement runs.
        shared = {}
        for name, anchor, replacement, defect in MUTANTS:
            mutant_src, hits = apply_mutant(src, anchor, replacement)
            if hits == 0:
                env_rows.append((name, defect, "NOT BUILT",
                                 "the anchor text is not in the file under "
                                 "test"))
                continue
            mutant_path = os.path.join(tmpdir, "mutant_%s.py" % name)
            with open(mutant_path, "w", encoding="utf-8") as fh:
                fh.write(mutant_src)
            cache = shared if probe.rows_of(mutant_src) == base_rows else {}
            try:
                failures, _ = run_checks(mutant_path, repo, tree, workdir,
                                         probe, cache)
            except Exception as exc:            # noqa: BLE001
                env_rows.append((name, defect, "ERROR",
                                 "the mutant did not even run: %r" % (exc,)))
                continue
            env_rows.append((name, defect, 1 if failures else 0,
                             ("the anchor hits %d place(s); " % hits)
                             + " | ".join(f[:200] for f in failures)))

        # -- the MESSAGE mutants: the OTHER permanent record ---------------
        message_directions = 0
        if commit is None:
            env_rows.append(("MM0_the_commit_message_path",
                             "the commit-message path", "NOT BUILT",
                             "no --commit was given, so the control did NOT "
                             "cover the commit-message path"))
        else:
            message = git(repo, "log", "-1", "--format=%B", commit)
            with open(path, encoding="utf-8") as fh:
                rows = probe.rows_of(fh.read())
            for name, anchor, replacement, defect in MESSAGE_MUTANTS:
                mutant_msg, hits = apply_mutant(message, anchor, replacement)
                if hits == 0:
                    env_rows.append((name, defect, "NOT BUILT",
                                     "the anchor text is not in the commit "
                                     "message"))
                    continue
                try:
                    sha = make_synthetic_commit(repo, commit, mutant_msg)
                except Finding as exc:
                    env_rows.append((name, defect, "ERROR", str(exc)))
                    continue
                try:
                    failures, _ = check_message(
                        mutant_msg, "the commit message", repo, tree, path,
                        support, module, workdir, probe, rows, shared)
                except Exception as exc:            # noqa: BLE001
                    env_rows.append((name, defect, "ERROR",
                                     "the mutant did not even run: %r"
                                     % (exc,)))
                    continue
                message_directions += 1
                env_rows.append((name, defect, 1 if failures else 0,
                                 ("the anchor hits %d place(s); " % hits)
                                 + " | ".join(f[:200] for f in failures)))
            if message_directions == 0:
                env_rows.append(("MM0_the_commit_message_path",
                                 "the commit-message path", 0,
                                 "the control covered NO commit-message "
                                 "direction, so the commit-message path was "
                                 "NOT covered"))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return env_rows


def check_message(message, what, repo, tree, path, support, module, workdir,
                 probe, rows, cache):
    """-> (findings, the report lines) for a COMMIT MESSAGE.

    The commit message is the OTHER permanent record of what was claimed, so
    it is checked with the SAME rules as the file under test -- and the
    mutant control must cover it too (see `run_mutants`).
    """
    findings = []
    out = []
    claims = parse_claims(message)
    claim_findings, claim_out, checked, combined = check_claims(
        message, what, claims, rows, repo, tree, path, support, module,
        workdir, cache, probe)
    findings.extend(claim_findings)
    findings.extend(claim_shape_findings(message, what, claims))
    check_row_claims(message, what, rows, repo, tree, path, support, module,
                      workdir, cache, findings, out, probe)
    check_prose(message, what, findings, out, combined, quoted_ok=True)
    if not claims:
        findings.append("%s carries NO claim, so the claims in it cannot be "
                        "checked" % what)
    out.insert(0, "%s: %d claim(s), %d checked" % (what, len(claims), checked))
    out.extend(claim_out)
    return findings, out


def main(argv):
    probe = load_probe()
    mutants = "--mutants" in argv
    repo = None
    tree = None
    commit = None
    workdir = None
    rest = []
    i = 1
    while i < len(argv):
        a = argv[i]
        if a in ("--repo", "--tree", "--commit", "--workdir") and i + 1 < len(argv):
            value = argv[i + 1]
            if a == "--repo":
                repo = value
            elif a == "--tree":
                tree = value
            elif a == "--commit":
                commit = value
            else:
                workdir = value
            i += 2
            continue
        if a.startswith("--"):
            i += 1
            continue
        rest.append(a)
        i += 1
    if len(rest) != 1:
        sys.stderr.write("usage: check_gc_shardlog_claims.py [--mutants] "
                         "[--repo <path>] [--tree <sha>] [--commit <sha>] "
                         "[--workdir <path>] <file-under-test>\n")
        return 2
    path = rest[0]
    if not os.path.isfile(path):
        sys.stderr.write("check_gc_shardlog_claims: no such file: %s\n" % path)
        return 2
    if repo is None:
        repo = find_repo(path)
    if repo is None:
        sys.stderr.write("check_gc_shardlog_claims: the file under test is "
                         "not in a git repository, so no tree can be named: "
                         "pass --repo <path>.\n")
        return 2
    if tree is None:
        tree = "HEAD"

    created = None
    if workdir is None:
        created = tempfile.mkdtemp(prefix="gsc-claims-")
        workdir = created
    else:
        os.makedirs(workdir, exist_ok=True)

    try:
        if mutants:
            rows = run_mutants(path, repo, tree, commit, workdir, probe)
            print("%-44s %-9s %s" % ("mutant", "exit", "direction"))
            for name, defect, rc, fails in rows:
                print("%-44s %-9s %s" % (name, rc, defect))
                if fails:
                    print("    -> %s" % fails)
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

        findings, out = run_checks(path, repo, tree, workdir, probe)
        if commit is not None:
            message = git(repo, "log", "-1", "--format=%B", commit)
            with open(path, encoding="utf-8") as fh:
                rows = probe.rows_of(fh.read())
            msg_findings, msg_out = check_message(
                message, "the commit message", repo, tree, path,
                support_path(path),
                os.path.splitext(os.path.basename(path))[0], workdir, probe,
                rows, {})
            out.append("commit message   : %s" % commit)
            out.extend(msg_out)
            findings.extend(msg_findings)
        for line in out:
            print(line)
        print()
        if findings:
            print("RESULT: FAIL (%d)" % len(findings))
            for f in findings:
                print("  - %s" % f)
            return 1
        print("RESULT: PASS - every claim in the CHECKED FORM that the file "
              "under test (and the commit message) make survives the "
              "measurement")
        return 0
    finally:
        if created:
            shutil.rmtree(created, ignore_errors=True)


def support_path(path):
    """-> the helper module the file under test imports, if it has one."""
    return os.path.join(os.path.dirname(os.path.abspath(path)),
                        "orch_tools_support.py")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
