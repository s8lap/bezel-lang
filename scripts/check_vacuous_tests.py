#!/usr/bin/env python3
"""check_vacuous_tests.py - find gtest assertions that CANNOT FAIL.

WHY (issue #3138). `runAot` populates `JitResult::diagnostics` ONLY on a
compile/link reject, a compiler crash/timeout, a fired sanitizer report, or a
signal (tests/support/aot_support.hpp) - and EVERY one of those paths `return`s
BEFORE `r.ran = WIFEXITED(status)`. So `r.ran == true` implies `r.diagnostics`
is EMPTY, and a **Warning** emitted on a program that COMPILES SUCCESSFULLY
never reaches it. A body of the shape

    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);              // the program compiles and runs
    BEZEL_EXPECT_FALSE(hasSomeWarning(r)); // scans r.diagnostics -> always empty

has a second assertion that is a TAUTOLOGY given the first. Measured instances
when this was written: all 7 tests in
tests/codegen/using_var_autodrop_chain_guard_2992_test.cpp (the entire #2992
regression file, which additionally carried a HOW-TO-VERIFY-FAILS-WITHOUT recipe
that could not reproduce). The limitation was ALREADY documented in-tree at
tests/codegen/call_lowered_as_unit_vs_declined_2963_test.cpp - so this is a known
rule that was not applied, which is the shape that recurs until it is enforced
mechanically rather than remembered.

WHAT IS *NOT* FLAGGED - and why the exemption is DERIVED, not special-cased.
The tautology only *misleads* when the assertion claims coverage that
`EXPECT_TRUE(r.ran)` does not already give. That splits the shapes cleanly:

  CLASS A (silent). The predicate is REJECT-ONLY: it can never answer `true`
  for a program that ran, independently of the harness's diagnostics behaviour.
  Established by either
     * a `Severity::Error` filter on every match (an Error and a successful
       compile are mutually exclusive by definition), or
     * an explicit `if (<param>.ran) return false;` early-out, or
     * the degenerate direct form `<var>.diagnostics.hasErrors()`.
  Such an assertion is belt-and-braces on the reject path: redundant, but its
  claim is TRUE and the test's real oracle is elsewhere (a value, an exit code).
  Note the third bullet is not a hand-written exception - it is what the first
  bullet reduces to, which is the sign the rule is the right one.

  CLASS B (REPORTED). The predicate can match a **Warning / Note / `internal:`**
  diagnostic - one that CAN coexist with a successful compile. The intent is
  therefore unsatisfiable through this harness: the note it hunts for can never
  be present, so the test claims coverage it does not have. This is #3138's
  shape, and it is what `--strict` fails on.

HOW HELPERS ARE CLASSIFIED. By their BODY, not their name. The first draft
matched helper names against `has|contains|found|includes`, which silently
missed `diagSaysEncodingOnlyDirect(r)` - the identical shape under a different
name. This version parses every in-file function taking a `JitResult` whose body
reads `.diagnostics`, and asks whether that body is reject-only.

REMEDY when Class B fires: move the oracle to the lit track (real bezelc +
FileCheck over diagnostic output, where a Warning on a compiling program IS
observable - see tests/lit/*_no_*_note_*.bzl for the established
`FileCheck --check-prefix=NODIAG --allow-empty` + `CHECK-NOT` form), or assert on
something the harness actually carries (exit code, stdout).

  CLASS C (issue #6524) - the ABSENCE oracle, and the phase that must have run.

  A third shape has no model at all. A row whose oracle is "no diagnostic of
  kind X" (e.g. `!sawUnresolvedTypeName`, "no diagnostic contains X") is
  green whenever the diagnostic is absent - including when the phase that
  would have PRODUCED it never ran. The sema harness makes that reachable:
  `SemaResult::diagnostics` is populated on success AND on failure alike,
  and the two harness shapes differ in what runs when the program does not
  parse:

    * UNGATED (`parseAndCollect` + hand-written `resolveTypes` /
      `typecheckExpressions`): sema runs over the parser's
      error-recovery-truncated AST, so the rule under test may never have
      had a chance to fire. 126 files spell their own `parseSemaAll`-shaped
      helper this way (#3991 is the migration that closes them).
    * GATED (`parseAndResolveGated` / `parseAndTypecheckGated` /
      `parseAndCheckPureGated`): the sema phases are skipped entirely when
      the parse produced an error, so the targeted diagnostic is trivially
      absent.

  So the absence oracle is only a claim about the phase under test if the
  row shows that phase RAN. THE MODEL: an absence oracle of a KIND needs a
  WITNESS - a positive assertion that a diagnostic IS present, or an
  assertion that the program produced NO diagnostic at all (which means
  every phase ran, including the one under test). A row with neither is
  CLASS C.

  WHAT IS NOT FLAGGED - the "legitimately-absent-diagnostic" rows:

    * A TOTAL absence oracle (`r.diagnostics.hasErrors()` asserted FALSE,
      `...empty()`, a diagnostic count compared with 0). It is falsifiable on
      its own: a parse error makes the count non-zero and the row FAILS.
    * A row that carries a witness. The witness is what the #6517 fix added
      to the row it repaired: "the one diagnostic that does fire ... is what
      proves sema ran at all".
    * A row that asserts the ABSENCE of ALL diagnostics and nothing else -
      its whole oracle is "the program compiled cleanly", which is a real
      claim.

  HOW THE HARNESS IS CLASSIFIED. By the helper's DECLARED RETURN TYPE
  (`SemaResult`) and by its PHASE-GATING PROPERTY (read from its body), never
  by its NAME. A name list would miss the identical shape under a different
  name - the failure mode this script's own docstring records for #3138, and
  the one issue #6524 names explicitly ("match the return type or the
  phase-gating property, not the name"). The 20-odd spellings of the
  per-file helper (`parseSemaAll`, `semaAll`, `parseSema`, `resolveSrc`, ...)
  are all the same shape.

  CLASS C IS ADVISORY. The exposure is measured, not zero, and the migration
  that closes it (#3991) is a separate, larger piece of work; a gate phase
  that names 100+ rows on day one would be a gate phase nobody reads.
  `--class-c-strict` turns it into a failure for whoever wants it.

Usage:  scripts/check_vacuous_tests.py [--paths tests] [--strict] [--show-benign]
        [--show-class-c] [--class-c-strict]
        --strict makes any Class B finding exit 1 (this is a gate phase,
        scripts/gate_full_cycle.sh); default is advisory.
        --show-benign additionally lists the Class A redundancies.
        --show-class-c lists the Class C candidates (the absence oracles with
        no witness).
        --class-c-strict makes a Class C candidate exit 1 too.
        --self-test runs the built-in known-positive/known-negative fixtures and
        exits non-zero if the detector does not classify them correctly.

EXIT CODES:
    0  no Class B finding (and no Class C finding under --class-c-strict)
    1  a Class B finding (under --strict), or a Class C finding (under
       --class-c-strict)
    2  CANNOT MEASURE: the --paths do not live in ONE tree, so no single tree
       can be named for the verdict line (#10365).  A verdict line that names
       a tree the scan did not measure is worse than no verdict line, so the
       check refuses rather than naming one.
"""
import os
import argparse, pathlib, re, subprocess, sys, tempfile

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose: three committed gate tests copy a checker into a
# synthetic tree without its neighbours and assert an exact exit code, so a
# hard import would turn those rows red.  The fallback SAYS the identity is
# unknown rather than dropping it silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')


class CannotMeasure(Exception):
    """The scan's paths do not live in ONE tree, so no tree can be named.

    #10365.  A verdict line that names the wrong tree is WORSE than no verdict
    line, so the checker refuses rather than naming one it cannot vouch for.
    Exit 2 - CANNOT MEASURE - the same state this repo's other checks use for
    "the check could not measure", and never a green.
    """


def _checkout_of(path):
    """The checkout that contains `path`, or None when there is none.

    `git rev-parse --show-toplevel` is asked FROM the path, so it answers with
    the checkout the path lives in - the worktree's own root for a linked
    worktree, not the repository's main checkout.  None means "this path is in
    no checkout" (or git could not answer), and the caller then names the
    directory itself.
    """
    try:
        r = subprocess.run(['git', '-C', path, 'rev-parse', '--show-toplevel'],
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                           timeout=30)
    except Exception:
        return None
    if r.returncode != 0:
        return None
    out = r.stdout.decode('utf-8', 'replace').strip()
    return out or None


def _within(path, parent):
    """True when `path` is `parent` or lives under it."""
    if path == parent:
        return True
    return path.startswith(parent.rstrip(os.sep) + os.sep)


def measured_tree(paths, cwd=None):
    """The tree this scan measures - the tree the identity must name.

    WHY THIS IS NOT JUST THE CWD (#10365).  `--paths` takes any directory, so
    this checker can be pointed at a tree other than the one it was started
    in.  MEASURED on the tree this landed on: `--paths <another tree>` reported
    a violation found in the OTHER tree while `tree=` named the tree the
    checker had been started in - a verdict line naming a tree that was not
    measured, which is the defect the identity exists to remove.

    THE RULE, in one line: a scanned path INSIDE the tree the checker was
    started in names that tree (this is every committed invocation, whose
    `--paths` defaults to `['tests']` relative to the cwd); a scanned path
    OUTSIDE it names the checkout that contains it, or the directory itself
    when it is in no checkout.  When the paths do not agree on ONE tree, there
    is no tree to name, and the checker refuses (CannotMeasure) rather than
    naming one of them - a verdict line that names the wrong tree is worse
    than no verdict line.
    """
    base = os.path.realpath(cwd if cwd is not None else os.getcwd())
    roots = set()
    for p in paths:
        ap = os.path.realpath(os.path.abspath(p))
        if _within(ap, base):
            roots.add(base)
            continue
        top = _checkout_of(ap)
        roots.add(top if top else ap)
    if len(roots) != 1:
        raise CannotMeasure(
            'the scanned paths do not live in ONE tree (%s), so no single '
            'tree can be named for this verdict line'
            % ', '.join(sorted(roots)))
    return roots.pop()

# A result binding from a harness call that only fills diagnostics on a reject.
BIND = re.compile(r'\b(?:auto|JitResult|AotResult|bezel::test::JitResult)\s+(\w+)\s*=\s*'
                  r'(runAot|runAotOut|runAotChecked|runAotCheckedLenient|'
                  r'runAotCheckedDisposal)\s*\(')
# NOTE: the macro is frequently WRAPPED across two lines --
#   BEZEL_TEST(suite_name,\n             case_name) {
# A single-line ^BEZEL_TEST regex silently matches ZERO tests in such a file, so
# the detector reported it clean. That is how the first draft of this script
# missed the very file (#2992) that motivated it. Split on the macro token and
# parse the two identifiers across the newline.
BEZEL_TEST = re.compile(r'BEZEL_TEST\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)', re.S)

# An in-file predicate over a JitResult: `bool NAME(<...JitResult...>) {`.
HELPER = re.compile(r'\b(?:static\s+|inline\s+)*bool\s+(\w+)\s*\(([^;{)]*)\)\s*\{')


def _balanced_body(text, open_brace_idx):
    """Return the text between the brace at open_brace_idx and its match."""
    depth = 0
    for j in range(open_brace_idx, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[open_brace_idx + 1:j]
    return text[open_brace_idx + 1:]


def diagnostic_helpers(text):
    """{name: is_reject_only} for every in-file bool(JitResult) that reads
    .diagnostics.  is_reject_only == True means CLASS A."""
    out = {}
    for m in HELPER.finditer(text):
        params = m.group(2)
        if 'JitResult' not in params:
            continue
        body = _balanced_body(text, m.end() - 1)
        if '.diagnostics' not in body:
            continue
        # The JitResult parameter's own name, so the `.ran` early-out is matched
        # on the right variable rather than on any identifier.
        pm = re.search(r'JitResult\s*&?\s*(\w+)', params)
        pname = pm.group(1) if pm else r'\w+'
        # (i) every match is gated on Severity::Error -> cannot fire when ran.
        sev = re.findall(r'severity\s*==\s*(?:::)?(?:bezel::)?Severity::(\w+)', body)
        error_only = bool(sev) and all(s == 'Error' for s in sev)
        # (ii) an explicit `if (p.ran) return false;` early-out.
        ran_guard = re.search(
            r'if\s*\(\s*' + re.escape(pname) + r'\s*\.\s*ran\s*\)\s*return\s+false\s*;',
            body) is not None
        out[m.group(1)] = (error_only or ran_guard)
    return out


def ran_true(text, var):
    return re.search(r'BEZEL_EXPECT_TRUE\s*\(\s*' + re.escape(var) + r'\s*\.\s*ran\s*\)',
                     text) is not None


def classify(text, var, helpers):
    """Yield (arg_text, 'A'|'B', why) for each EXPECT_FALSE reading var's
    diagnostics."""
    for m in re.finditer(r'BEZEL_EXPECT_FALSE\s*\(([^;]*)\)\s*;', text, re.S):
        arg = ' '.join(m.group(1).split())
        # --- direct read: `var.diagnostics...`
        if re.search(re.escape(var) + r'\s*\.\s*diagnostics', arg):
            if re.search(re.escape(var) + r'\s*\.\s*diagnostics\s*\.\s*hasErrors\s*\(\s*\)', arg):
                yield arg, 'A', 'hasErrors() is Error-only'
            else:
                yield arg, 'B', 'reads ' + var + '.diagnostics directly'
            continue
        # --- through an in-file predicate
        for name, reject_only in helpers.items():
            if re.search(r'\b' + re.escape(name) + r'\s*\(\s*' + re.escape(var) + r'\s*[,)]', arg):
                yield arg, ('A' if reject_only else 'B'), (
                    name + (' is reject-only' if reject_only
                            else ' can match a Warning/Note'))
                break


def scan(paths):
    """-> (class_B_findings, class_A_findings), each a list of
    (path, test, var, arg, why)."""
    bad, benign, seen = [], [], set()
    for root in paths:
        for f in sorted(pathlib.Path(root).rglob('*_test.cpp')):
            text = f.read_text(encoding='utf-8', errors='replace')
            if 'BEZEL_EXPECT_FALSE' not in text:
                continue
            helpers = diagnostic_helpers(text)
            marks = [(m.start(), f'{m.group(1)}.{m.group(2)}', m.end())
                     for m in BEZEL_TEST.finditer(text)]
            for i, (start, tname, end) in enumerate(marks):
                stop = marks[i + 1][0] if i + 1 < len(marks) else len(text)
                body = text[end:stop]
                for bm in BIND.finditer(body):
                    var = bm.group(1)
                    if not ran_true(body, var):
                        continue          # not asserted to run -> reject path, fine
                    for arg, cls, why in classify(body, var, helpers):
                        key = (str(f), tname, var, arg)
                        if key in seen:
                            continue
                        seen.add(key)
                        (bad if cls == 'B' else benign).append(key + (why,))
    return bad, benign


# ---------------------------------------------------------------------------
# CLASS C - the absence oracle and the phase that must have run (#6524)
# ---------------------------------------------------------------------------
# The sema family is identified by the helper's DECLARED RETURN TYPE, and the
# harness is classified by its PHASE-GATING PROPERTY (read from its body).
# Neither is a name match - see the module docstring's CLASS C section.
SEMA_HELPER = re.compile(
    r'\b(?:static\s+|inline\s+)*(?:bezel::test::)?SemaResult\s+(\w+)\s*'
    r'\(([^;{)]*)\)\s*\{')
# A row binding a sema harness result. The type is `auto` in practice, so the
# CALL is what names the harness; the harness itself is classified by its
# declaration (return type + phase gating), never by this binding's spelling.
SEMA_BIND = re.compile(
    r'\b(?:auto|SemaResult|bezel::test::SemaResult)\s+(\w+)\s*=\s*'
    r'(?:(?:bezel::test::)?)(\w+)\s*\(')
# The shared, phase-gated entry points of tests/support/sema_support.hpp.
GATED_HARNESS_ENTRY = ('parseAndResolveGated', 'parseAndTypecheckGated',
                       'parseAndCheckPureGated')
# The driver's own gate: `!r.diagnostics.hasErrors()`.
GATE_ON_NO_ERRORS = re.compile(r'!\s*[\w.()]*hasErrors\s*\(')
# A TOTAL absence oracle: "the program produced no diagnostic at all". These
# are falsifiable on their own (a parse error makes them fail), so they are
# NOT the absence-of-a-KIND oracle this class is about.
TOTAL_ABSENCE = re.compile(r'hasErrors\s*\(\s*\)|\.empty\s*\(\s*\)|==\s*0\b')
# A count that is expected to be NON-zero: the diagnostic IS there.
PRESENCE_COUNT = re.compile(r'!=\s*0\b|>\s*0\b')


def sema_harness_shapes(text):
    """{name: 'gated'|'ungated'} for every helper in `text` whose declared
    return type is `SemaResult`.

    GATED means the harness skips the sema phases when the program did not
    parse (the driver's own gate); UNGATED means it runs them over whatever
    the parser produced. Both leave the absence oracle vacuous, in opposite
    ways - see the module docstring.
    """
    out = {}
    for m in SEMA_HELPER.finditer(text):
        body = _balanced_body(text, m.end() - 1)
        if any(e in body for e in GATED_HARNESS_ENTRY) or \
                GATE_ON_NO_ERRORS.search(body):
            out[m.group(1)] = 'gated'
        else:
            # `parseAndCollect` + hand-written sema calls, and anything this
            # code cannot positively confirm to be gated: a harness that
            # cannot be shown to gate is treated as UNGATED, the safe
            # direction for a counter.
            out[m.group(1)] = 'ungated'
    return out


def sema_kind_predicates(text):
    """{name} for every in-file `bool NAME(const SemaResult& ...)` whose body
    reads the diagnostic vector. Classified by BODY, not by name."""
    out = set()
    for m in HELPER.finditer(text):
        if 'SemaResult' not in m.group(2):
            continue
        body = _balanced_body(text, m.end() - 1)
        if '.diagnostics' in body or '.message' in body:
            out.add(m.group(1))
    return out


def _statement_before(text, idx):
    """The statement text that ends at `idx` (from the previous ';' or '{')."""
    start = max(text.rfind(';', 0, idx), text.rfind('{', 0, idx))
    return text[start + 1:idx]


def _flag_reads_diagnostic(body, flag):
    """True iff `flag` is set from a diagnostic-message needle in `body`."""
    for m in re.finditer(r'\b' + re.escape(flag) + r'\s*=\s*true\s*;', body):
        stmt = _statement_before(body, m.start())
        if '.message' in stmt or '.find(' in stmt:
            return True
    return False


def _is_kind_oracle(arg, preds, body):
    """True iff `arg` is an oracle about a diagnostic OF A KIND.

    Either a call to an in-file predicate over the result whose body reads
    the diagnostic vector, or a local flag that is set from a
    diagnostic-message needle. The TOTAL forms are excluded by the caller.
    """
    arg = arg.strip()
    while arg.startswith('!'):
        arg = arg[1:].strip()
    m = re.match(r'(\w+)\s*\(', arg)
    if m:
        return m.group(1) in preds
    if re.match(r'^\w+$', arg):
        return _flag_reads_diagnostic(body, arg)
    return False


def class_c_scan(paths):
    """-> list of (path, test, shape, arg, why) for every CLASS C row."""
    findings = []
    for root in paths:
        # The shared harness shapes (tests/support/sema_support.hpp) are
        # read once; a file-local helper of the same name wins.
        shared = {}
        for hdr in sorted(pathlib.Path(root).rglob('sema_support.hpp')):
            shared.update(sema_harness_shapes(
                hdr.read_text(encoding='utf-8', errors='replace')))
        for f in sorted(pathlib.Path(root).rglob('*_test.cpp')):
            text = f.read_text(encoding='utf-8', errors='replace')
            if 'BEZEL_EXPECT_FALSE' not in text:
                continue
            harnesses = dict(shared)
            harnesses.update(sema_harness_shapes(text))
            if not harnesses:
                continue
            preds = sema_kind_predicates(text)
            marks = [(m.start(), f'{m.group(1)}.{m.group(2)}', m.end())
                     for m in BEZEL_TEST.finditer(text)]
            for i, (_start, tname, end) in enumerate(marks):
                stop = marks[i + 1][0] if i + 1 < len(marks) else len(text)
                body = text[end:stop]
                shape = None
                for bm in SEMA_BIND.finditer(body):
                    if bm.group(2) in harnesses:
                        shape = harnesses[bm.group(2)]
                        break
                if shape is None:
                    continue
                absence, witness = [], []
                for m in re.finditer(
                        r'BEZEL_EXPECT_FALSE\s*\(([^;]*?)\)\s*;', body, re.S):
                    arg = ' '.join(m.group(1).split())
                    if TOTAL_ABSENCE.search(arg):
                        # "the program produced no diagnostic at all" - a
                        # total absence, which is falsifiable on its own and
                        # also witnesses that every phase ran.
                        witness.append(arg)
                        continue
                    if _is_kind_oracle(arg, preds, body):
                        absence.append(arg)
                for m in re.finditer(
                        r'BEZEL_EXPECT_TRUE\s*\(([^;]*?)\)\s*;', body, re.S):
                    arg = ' '.join(m.group(1).split())
                    if TOTAL_ABSENCE.search(arg):
                        continue
                    if PRESENCE_COUNT.search(arg):
                        witness.append(arg)
                        continue
                    if _is_kind_oracle(arg, preds, body):
                        witness.append(arg)
                # BEZEL_EXPECT_EQ(lhs, rhs): a count compared with 0 is a
                # total absence; a count compared with anything else is a
                # presence witness.
                for m in re.finditer(
                        r'BEZEL_EXPECT_EQ\s*\(([^;]*?)\)\s*;', body, re.S):
                    arg = ' '.join(m.group(1).split())
                    if re.search(r'(^|,)\s*0\s*$', arg):
                        witness.append(arg)
                    elif PRESENCE_COUNT.search(arg) or \
                            re.search(r',\s*[1-9]\d*\s*$', arg):
                        witness.append(arg)
                if absence and not witness:
                    findings.append((str(f), tname, shape, absence[0],
                                     'the absence oracle has no witness that '
                                     'the phase under test ran'))
    return findings


# --- self-test ------------------------------------------------------------
# The brief's warning, made mechanical: the FIRST draft of this detector reported
# the whole tree clean because `^BEZEL_TEST` matched zero wrapped macros, and it
# was believed until it was control-run against a known positive. These fixtures
# are that control run, so "the detector is green" can never again mean "the
# detector matched nothing".
_FIXTURES = [
    # (filename, source, expected class or None)
    ('positive_wrapped_macro_test.cpp', '''
#include "support/aot_support.hpp"
namespace {
bool hasNote(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("internal:") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite,
           wrapped_macro_case) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(hasNote(r));
}
''', 'B'),
    ('positive_direct_read_test.cpp', '''
BEZEL_TEST(fixture_suite, direct_read) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(r.diagnostics.diagnostics().empty());
}
''', 'B'),
    ('benign_error_only_test.cpp', '''
namespace {
bool hasErrorText(const bezel::test::JitResult& r, const char* n) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(n) != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, error_only_is_benign) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(hasErrorText(r, "x"));
}
''', 'A'),
    ('benign_ran_guard_test.cpp', '''
namespace {
bool rejectedBy(const bezel::test::JitResult& r) {
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("nope") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, ran_guard_is_benign) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(rejectedBy(r));
}
''', 'A'),
    ('negative_reject_path_test.cpp', '''
namespace {
bool hasNote(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("internal:") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, reject_path_is_fine) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_FALSE(hasNote(r));
}
''', None),
]


# --- CLASS C fixtures ------------------------------------------------------
# The planted sentinel and its negative controls. #6524's precondition: a
# detector that has never been shown to fire on a real instance is the
# failure mode this repo keeps paying for (see #3138's own docstring). The
# sentinel is the #6517 row BEFORE its fix: an absence oracle over a
# diagnostic of a KIND, with nothing in the row that shows the phase under
# test ran.
_CLASS_C_SENTINEL = '''
#include "support/sema_support.hpp"
namespace {
bezel::test::SemaResult parseSemaAll(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}
bool sawFunctionSlot(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("function slot") != std::string::npos) return true;
    return false;
}
bool sawFirstKeyMember(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("no member") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, absence_oracle_without_a_witness) {
    auto r = parseSemaAll("module M;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(sawFunctionSlot(r));
}
'''

# The same row WITH the witness the #6517 fix added: the absence is now
# earned, so the row is not a candidate.
_CLASS_C_WITH_WITNESS = '''
#include "support/sema_support.hpp"
namespace {
bezel::test::SemaResult parseSemaAll(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}
bool sawFunctionSlot(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("function slot") != std::string::npos) return true;
    return false;
}
bool sawFirstKeyMember(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("no member") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, absence_oracle_with_a_witness) {
    auto r = parseSemaAll("module M;");
    BEZEL_EXPECT_TRUE(sawFirstKeyMember(r));
    BEZEL_EXPECT_FALSE(sawFunctionSlot(r));
}
'''

# A TOTAL absence oracle: falsifiable on its own, so not a candidate.
_CLASS_C_TOTAL_ONLY = '''
#include "support/sema_support.hpp"
namespace {
bezel::test::SemaResult parseSemaAll(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}
}
BEZEL_TEST(fixture_suite, total_absence_only) {
    auto r = parseSemaAll("module M;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}
'''

# The SAME shape under a harness with a different NAME - the harness is
# identified by its declared return type and its phase gating, never by its
# spelling (issue #6524: "match the return type or the phase-gating
# property, not the name").
_CLASS_C_RENAMED = '''
#include "support/sema_support.hpp"
namespace {
bezel::test::SemaResult myOwnSemaHelper4501(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}
bool noFunctionSlot(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("function slot") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, renamed_harness_same_shape) {
    auto r = myOwnSemaHelper4501("module M;");
    BEZEL_EXPECT_FALSE(noFunctionSlot(r));
}
'''

# The GATED harness: the sema phases are SKIPPED when the parse failed, so
# the absence oracle is vacuous for the other reason. Still a candidate.
_CLASS_C_GATED = '''
#include "support/sema_support.hpp"
namespace {
bezel::test::SemaResult parseAndTypecheckGated(std::string_view src) {
    return bezel::test::parseAndTypecheckGated(src);
}
bool noFunctionSlot(const bezel::test::SemaResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("function slot") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, gated_harness_absence_oracle) {
    auto r = parseAndTypecheckGated("module M;");
    BEZEL_EXPECT_FALSE(noFunctionSlot(r));
}
'''

# An AOT-family row: the Class B model owns it. NOT a Class C candidate.
_CLASS_C_AOT_ROW = '''
#include "support/aot_support.hpp"
namespace {
bool hasNote(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("internal:") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(fixture_suite, aot_family_is_not_class_c) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(hasNote(r));
}
'''

# (filename, source, is_a_Class_C_candidate)
_CLASS_C_FIXTURES = [
    ('class_c_sentinel_test.cpp', _CLASS_C_SENTINEL, True),
    ('class_c_with_witness_test.cpp', _CLASS_C_WITH_WITNESS, False),
    ('class_c_total_only_test.cpp', _CLASS_C_TOTAL_ONLY, False),
    ('class_c_renamed_test.cpp', _CLASS_C_RENAMED, True),
    ('class_c_gated_test.cpp', _CLASS_C_GATED, True),
    ('class_c_aot_test.cpp', _CLASS_C_AOT_ROW, False),
]


def self_test():
    ok = True
    with tempfile.TemporaryDirectory() as td:
        for name, src, _ in _FIXTURES:
            (pathlib.Path(td) / name).write_text(src)
        bad, benign = scan([td])
    got = {}
    for path, tname, var, arg, why in bad:
        got[pathlib.Path(path).name] = 'B'
    for path, tname, var, arg, why in benign:
        got.setdefault(pathlib.Path(path).name, 'A')
    for name, _, want in _FIXTURES:
        have = got.get(name)
        mark = 'ok  ' if have == want else 'FAIL'
        if have != want:
            ok = False
        print(f'  [{mark}] {name}: expected {want!r}, got {have!r}')

    # CLASS C: the planted sentinel must be caught, and every negative
    # control must NOT be.
    with tempfile.TemporaryDirectory() as td:
        for name, src, _ in _CLASS_C_FIXTURES:
            (pathlib.Path(td) / name).write_text(src)
        cc = class_c_scan([td])
    caught = {pathlib.Path(p).name for p, _t, _s, _a, _w in cc}
    for name, _src, want in _CLASS_C_FIXTURES:
        have = name in caught
        mark = 'ok  ' if have == want else 'FAIL'
        if have != want:
            ok = False
        print(f'  [{mark}] {name}: class C candidate expected {want}, '
              f'got {have}')
    # The sentinel must be reported for the RIGHT reason: the harness shape
    # it was classified as, and the oracle it named.
    for p, tname, shape, arg, _w in cc:
        if pathlib.Path(p).name == 'class_c_sentinel_test.cpp':
            if shape != 'ungated' or 'sawFunctionSlot' not in arg:
                ok = False
                print('  FAIL: the sentinel is reported as shape=%r oracle=%r'
                      % (shape, arg))
            else:
                print('  [ok  ] the sentinel is reported as an UNGATED '
                      'harness row naming its absence oracle')
            break
    else:
        ok = False
        print('  FAIL: the sentinel was not reported at all')
    print('check_vacuous_tests --self-test: ' + ('PASS' if ok else 'FAIL'))
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--paths', nargs='*', default=['tests'])
    ap.add_argument('--strict', action='store_true')
    ap.add_argument('--show-benign', action='store_true')
    ap.add_argument('--show-class-c', action='store_true')
    ap.add_argument('--class-c-strict', action='store_true')
    ap.add_argument('--self-test', action='store_true')
    a = ap.parse_args()

    if a.self_test:
        return self_test()

    # #10365: the identity names the tree THIS scan measured.  Computed BEFORE
    # the scan, because a scan whose tree cannot be named must not print a
    # verdict line that names one.
    try:
        tree = measured_tree(a.paths)
    except CannotMeasure as exc:
        print('check_vacuous_tests: ERROR: ' + str(exc), file=sys.stderr)
        print('check_vacuous_tests: CANNOT MEASURE - refusing to print a '
              'verdict line that names a tree this scan did not measure.',
              file=sys.stderr)
        return 2

    bad, benign = scan(a.paths)

    if a.show_benign and benign:
        print(f'check_vacuous_tests: {len(benign)} benign (class A) redundancy(ies) '
              f'- implied by EXPECT_TRUE(.ran), but the claim is true\n')
        for path, tname, var, arg, why in benign:
            print(f'  {path}\n      {tname}: EXPECT_FALSE({arg})  [{why}]')
        print()

    # CLASS C - the absence oracle with no witness (#6524). ADVISORY by
    # default: the exposure is a measured list, not zero, and the migration
    # that closes it (#3991) is separate work. --class-c-strict turns it into
    # a failure.
    class_c = class_c_scan(a.paths)
    if class_c:
        by_shape = {}
        for _p, _t, shape, _a, _w in class_c:
            by_shape[shape] = by_shape.get(shape, 0) + 1
        print(f'check_vacuous_tests: {len(class_c)} CLASS C candidate(s) - an '
              f'absence oracle over a diagnostic of a KIND with no witness '
              f'that the phase under test ran (#6524)'
              + (''.join(f'; {v} {k}' for k, v in sorted(by_shape.items())))
              + _ratchet_suffix(tree))
        if a.show_class_c:
            for path, tname, shape, arg, why in class_c:
                print(f'  {path}\n      {tname}  [{shape} harness]')
                print(f'      asserts the absence of {arg} - {why}')
            print()

    if not bad:
        print('check_vacuous_tests: clean - no assert-absence-of-a-NON-ERROR-'
              'diagnostic-on-a-running-program cases found'
              + (f' ({len(benign)} benign class-A redundancies not reported)'
                 if benign and not a.show_benign else '')
              + _ratchet_suffix(tree))
        if class_c and a.class_c_strict:
            print('Remedy: give the row a WITNESS - an assertion that a '
                  'diagnostic IS present, or that the program produced no '
                  'diagnostic at all - so the absence is earned (see #6517, '
                  'whose fix added exactly that).')
            return 1
        return 0

    print(f'check_vacuous_tests: {len(bad)} VACUOUS assertion(s) - these cannot '
          f'fail (see #3138)' + _ratchet_suffix(tree) + '\n')
    for path, tname, var, arg, why in bad:
        print(f'  {path}\n      {tname}')
        print(f'      asserts {var}.ran is TRUE, then EXPECT_FALSE({arg})')
        print(f'      -> {why}; {var}.diagnostics is empty by construction for a '
              f'program that compiles\n')
    print('Remedy: move the oracle to the lit track (tests/lit/*.bzl, '
          'FileCheck --check-prefix=NODIAG --allow-empty), or assert on exit '
          'code / stdout.')
    return 1 if a.strict else 0


if __name__ == '__main__':
    sys.exit(main())
