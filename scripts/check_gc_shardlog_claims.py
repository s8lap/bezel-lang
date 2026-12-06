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

THE MUTANT CONTROL.  `--mutants` builds one mutant per direction from the
file under test and requires this checker to reject EVERY one of them: a
checker that would have passed a defect is not a checker.  Two of those
mutants change a claim's OWN numbers (a replacement count that is neither the
tree's nor the mutant's), so the control proves the tool MEASURES rather than
pattern-matching a word.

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
CLAIM_RE = re.compile(
    r"MEASURED,\s*(?P<kind>tree|mutant)\s+`(?P<subject>[^`]+)`\s*:\s*"
    r"the RED rows are\s+(?P<rows>[^.]*)\.",
    re.S)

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


def parse_claims(text):
    """-> [(kind, subject, [row names])] for every claim in `text`."""
    out = []
    for m in CLAIM_RE.finditer(text):
        rows = []
        for token in re.findall(r"`([^`]+)`", m.group("rows")):
            token = token.strip()
            if token and token.upper() != "NONE":
                rows.append(token)
        out.append((m.group("kind"), m.group("subject").strip(), rows))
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


def run_checks(path, repo, tree, workdir, probe):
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
    cache = {}
    checked = 0
    combined_count = None
    for kind, subject, claimed in claims:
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
# --------------------------------------------------------------------------

MUTANTS = [
    ('M1_the_false_caveat_restored',
     'broke NEITHER of them at once',
     'broke BOTH of them at once',
     'the false caveat: the wrong fix that breaks BOTH of the two wrong '
     'fixes at once does NOT satisfy every row'),
    ('M2_the_combined_mutant_understated',
     'MEASURED, mutant `combined`: the RED rows are `two_newline` and '
     '`symlinked`.',
     'MEASURED, mutant `combined`: the RED rows are `two_newline`.',
     'a replacement count that is neither the mutant\'s nor the tree\'s'),
    ('M3_the_parent_tree_misstated',
     'MEASURED, tree `59098e23e2`: the RED rows are NONE.',
     'MEASURED, tree `59098e23e2`: the RED rows are `two_newline`.',
     'a claim that this commit\'s own PARENT TREE fails a row it passes'),
    ('M4_the_pre_10399_tree_misstated',
     'MEASURED, tree `59098e23e2^`: the RED rows are `live`, `below`, '
     '`unrelated` and `two_newline`.',
     'MEASURED, tree `59098e23e2^`: the RED rows are NONE.',
     'a claim that the pre-#10399 tree fails no row at all'),
    ('M5_the_unqualified_base_restored',
     'the pre-#10399 tree (`59098e23e2^`)',
     'the base',
     'an unqualified tree reference: the word `base` for two different trees'),
]


def run_mutants(path, repo, tree, workdir, probe):
    """Build every mutant and require the checker to reject every one."""
    with open(path, "r", encoding="utf-8") as fh:
        src = fh.read()
    env_rows = []
    tmpdir = tempfile.mkdtemp(prefix="gsc-mutants-")
    support = os.path.join(os.path.dirname(os.path.abspath(path)),
                           "orch_tools_support.py")
    try:
        if os.path.isfile(support):
            shutil.copy2(support, os.path.join(tmpdir, "orch_tools_support.py"))
        for name, old, new, defect in MUTANTS:
            if old not in src:
                env_rows.append((name, defect, "NOT BUILT",
                                 "the anchor text is not in the file under "
                                 "test"))
                continue
            mutant_path = os.path.join(tmpdir, "mutant_%s.py" % name)
            with open(mutant_path, "w", encoding="utf-8") as fh:
                fh.write(src.replace(old, new, 1))
            try:
                failures, _ = run_checks(mutant_path, repo, tree, workdir,
                                         probe)
            except Exception as exc:            # noqa: BLE001
                env_rows.append((name, defect, "ERROR",
                                 "the mutant did not even run: %r" % (exc,)))
                continue
            env_rows.append((name, defect, 1 if failures else 0,
                             " | ".join(f[:200] for f in failures)))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return env_rows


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
            rows = run_mutants(path, repo, tree, workdir, probe)
            print("%-36s %-9s %s" % ("mutant", "exit", "direction"))
            for name, defect, rc, fails in rows:
                print("%-36s %-9s %s" % (name, rc, defect))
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
            msg_findings = []
            msg_claims = parse_claims(message)
            msg_out = []
            combined = None
            for kind, subject, claimed in msg_claims:
                try:
                    claimed_rows = sorted(resolve_row(t, probe.rows_of(
                        open(path, encoding="utf-8").read())) for t in claimed)
                    measured, _rc = measure_subject(
                        repo, tree, kind, subject, probe, path,
                        support_path(path),
                        os.path.splitext(os.path.basename(path))[0],
                        workdir, {})
                except Finding as exc:
                    msg_findings.append("the commit message's claim about %r "
                                        "could not be measured: %s"
                                        % (subject, exc))
                    continue
                if kind == "mutant" and subject == "combined":
                    combined = len(measured)
                if sorted(measured) != claimed_rows:
                    msg_findings.append(
                        "the commit message's claim about %r says the RED rows "
                        "are [%s], but the measurement says [%s]"
                        % (subject, ", ".join(claimed_rows),
                           ", ".join(sorted(measured))))
                else:
                    msg_out.append("      %s %r: claimed [%s] == measured [%s]"
                                   % (kind, subject, ", ".join(claimed_rows),
                                      ", ".join(sorted(measured))))
            check_prose(message, "the commit message", msg_findings, msg_out,
                        combined, quoted_ok=True)
            if not msg_claims:
                msg_findings.append("the commit message carries NO claim, so "
                                    "the claims in it cannot be checked")
            out.append("commit message   : %s (%d claim(s))"
                       % (commit, len(msg_claims)))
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
        print("RESULT: PASS - every claim the file under test makes survives "
              "the measurement")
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
