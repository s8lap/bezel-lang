#!/usr/bin/env python3
"""A SEMANTIC claim checker for `docs/ops/review-contract.md`'s fail-without.

WHY THIS EXISTS (#10405).  A prose change cannot turn a test row red, so this
probe does the next best thing: it MEASURES what the document's fail-without
procedure actually DOES, and compares that measurement with what the document
says.  `scripts/check_review_base_leg_claims.py` is the precedent for that
shape.

THE DEFECT THIS CHECKS FOR.  `docs/ops/review-contract.md` check 2 is the
reviewer's fail-without procedure and check 12 is the reviewer's base-leg
procedure.  On the tree this checker was written against, check 2 taught
`git checkout <base> -- <those src files>` while check 12 forbade
`git checkout <base> -- <the files the commit touched>`: ONE DOCUMENT told a
reviewer to do the thing it elsewhere told them not to do.  #10322 MEASURED
that spelling to be a SILENT no-op for a fix that ADDED a file -- git aborts
the whole pathspec list, `git status --short` stays empty, the tree is
unchanged, and the row still passes -- so a reviewer who follows check 2
literally produces a proof that is not a proof.

THE MEASUREMENT.  The checker builds a synthetic repository whose fix MODIFIES
one file and ADDS two (a source file, and the new row's test file), then runs
the spelling check 2 teaches and MEASURES two things:

  LANDED    the leg changed the tree: `git status --short` is non-empty AND
            `git write-tree` differs from the tip's tree;
  FIX-GONE  the fix's own change is gone: the MODIFIED file holds the BASE's
            content and the ADDED source file is absent.

A spelling that does not LAND is a silent no-op.  A spelling that LANDS but
leaves the ADDED file in the tree has half-reverted the fix, which is also
not a proof.  Only a spelling that does BOTH is a procedure a reviewer can
follow, and the checker measures both rather than pattern-matching a word.

THE CHECKS.

  C1  AGREEMENT    the two passages must not disagree: no base-leg revert
                   spelling that check 12 marks as "NOT the procedure" may be
                   taught by check 2.
  C2  MEASUREMENT  at least one spelling check 2 teaches must LAND *and*
                   remove the fix's change on the shape that matters (a fix
                   that ADDED a file).
  C3  NON-VACUITY  both passages must carry the material the checks read, so
                   the checker cannot go green by the text disappearing.

SCOPE (stated, not hidden).  The checker models a SINGLE revert spelling, plus
the COMPOUND form (revert only the MODIFIED files AND remove the ADDED files),
which it recognises only when check 2 says to remove the ADDED files.  A
procedure that restores DELETED files, or one that reverts a STACK rather than
one commit, is NOT modelled: the checker judges the spelling check 2 teaches
for the fail-without leg, and a stack's base leg is check 12's subject.

NO `assert` STATEMENT is used anywhere in this file, and the file is run under
PYTHONOPTIMIZE=1 as well as the default interpreter -- under -O an `assert`
would be stripped and a check built on one would pass vacuously (#10379).

Usage:
  scripts/check_review_contract_failwithout.py [--strict] [--self-test]
                                                 [--doc PATH]
"""

import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

try:
    from git_sandbox import clean_git_env, identity_args
except ImportError:  # loaded by path: the script's own directory is not on sys.path
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
    from git_sandbox import clean_git_env, identity_args

sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
DEFAULT_DOC = ROOT / 'docs' / 'ops' / 'review-contract.md'

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose, like the other checkers: a checker that cannot import
# the module says so rather than dropping the identity silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:  # pragma: no cover - only on a tree without the module
    if str(HERE) not in sys.path:
        sys.path.insert(0, str(HERE))
    try:
        from ratchet_identity import suffix as _ratchet_suffix
    except ImportError:
        def _ratchet_suffix(*_a, **_k):
            return (' [tree=unknown checker=unknown'
                    ' (scripts/ratchet_identity.py is missing)]')


class CheckError(Exception):
    """A finding.  Carries no verdict token of its own."""


# --------------------------------------------------------------------------
# The document's shape
# --------------------------------------------------------------------------

_CHECKS_HEADING = re.compile(r'^##\s+The checks\s*$', re.M)
_CHECK_ITEM = re.compile(r'^(\d+)\.\s')
_TEMPLATE = re.compile(r'`([^`\n]+)`')
_SENTENCE_SPLIT = re.compile(r'(?<=[.!?])\s+(?=[A-Z*`\[(])')
# A prohibition is a sentence that says the spelling is NOT the procedure.
_PROHIBITION = re.compile(r'\bnot\*{0,2}\s+the\s+procedure\b|\bforbid\w*', re.I)


def extract_checks(text):
    """-> {number: text} for the numbered items of the '## The checks' section.

    The items are the lines that start with `N. ` at COLUMN 0; the
    sub-bullets inside an item are indented, so they are not items.
    """
    head = _CHECKS_HEADING.search(text)
    if not head:
        return {}
    rest = text[head.end():]
    nxt = re.search(r'^##\s', rest, re.M)
    body = rest[:nxt.start()] if nxt else rest
    checks = {}
    current = None
    for line in body.splitlines():
        item = _CHECK_ITEM.match(line)
        if item:
            current = int(item.group(1))
            checks[current] = [line]
        elif current is not None:
            checks[current].append(line)
    return {k: '\n'.join(v) for k, v in checks.items()}


def sentences(text):
    """Split a check's text into sentences (the document is hard-wrapped)."""
    flat = re.sub(r'\s+', ' ', text).strip()
    return [s for s in _SENTENCE_SPLIT.split(flat) if s.strip()]


def is_base_leg(template):
    """Is this backticked span a BASE-LEG revert spelling?

    `git checkout <base> -- ...` and `git revert -n ...` put the base's copy
    back; `git checkout <sha> -- ...` (the restore step), `git revert --quit`,
    `git reset --hard HEAD` and `git diff --quiet <base> -- ...` do not, and
    are NOT base-leg spellings.
    """
    t = template.strip()
    return (t.startswith('git checkout <base> --')
            or t.startswith('git revert -n')
            or t.startswith('git revert --no-edit'))


def shape_of(template):
    """-> (kind, file_set) for a base-leg revert spelling.

    kind is 'revert-n' or 'checkout-base'.  file_set is 'all' (the spelling
    names EVERY file the fix touched) or 'modified' (it names only the files
    the fix MODIFIED) -- the two differ in what they do to a fix that ADDED a
    file, so they are different shapes and are measured differently.
    """
    t = template.strip()
    if t.startswith('git revert'):
        return ('revert-n', 'n/a')
    if t.startswith('git checkout <base> --'):
        if re.search(r'MODIFIED', t):
            return ('checkout-base', 'modified')
        return ('checkout-base', 'all')
    return (None, None)


def base_leg_templates(check_text):
    """-> [(template, prohibited)] for a check's base-leg revert spellings.

    `prohibited` is True when the sentence that carries the spelling says it
    is NOT the procedure: a spelling quoted in order to be refused is not a
    spelling the check TEACHES.
    """
    out = []
    for sent in sentences(check_text):
        prohibited = bool(_PROHIBITION.search(sent))
        for m in _TEMPLATE.finditer(sent):
            tmpl = m.group(1).strip()
            if is_base_leg(tmpl):
                out.append((tmpl, prohibited))
    return out


def teaches_added_removal(check_text):
    """Does this check tell the reader to REMOVE the files the fix ADDED?

    That is what makes the COMPOUND procedure (revert only the MODIFIED files
    AND remove the ADDED ones) complete, so the measurement has to model it.
    """
    upper = check_text.upper()
    return ('REMOVE' in upper) and ('ADDED' in upper)


# --------------------------------------------------------------------------
# The measurement
# --------------------------------------------------------------------------

def _git(repo, *args):
    # NO `GIT_*` variable in the environment (issue #11336): with `GIT_DIR`
    # exported, every command below acts on THAT repository instead of the
    # synthetic one this script measures -- and the `git config user.*` calls
    # this script used to make wrote the identity into the CALLER's
    # configuration.  The identity now travels WITH THE COMMAND (`-c`), so no
    # configuration file is written anywhere at all.
    return subprocess.run(['git', '-C', str(repo)]
                           + identity_args('checker', 'checker@example.invalid')
                           + list(args),
                           capture_output=True, text=True, timeout=120,
                           env=clean_git_env())


def measure_shape(shape, compound=False):
    """MEASURE one base-leg revert spelling on the shape that matters.

    The synthetic repository's fix MODIFIES `src/a.cpp` and ADDS `src/b.cpp`
    (a source file) plus `tests/new_row.cpp` (the new row's test file).

    -> dict with keys: landed, fix_gone, detail, command, rc, status, tree.
    """
    kind, file_set = shape
    with tempfile.TemporaryDirectory(prefix='rcf-') as td:
        repo = pathlib.Path(td) / 'repo'
        repo.mkdir(parents=True)
        _git(repo, 'init', '-q')
        (repo / 'src').mkdir()
        (repo / 'tests').mkdir()
        (repo / 'src' / 'a.cpp').write_text('base\n')
        _git(repo, 'add', '-A')
        _git(repo, 'commit', '-q', '-m', 'base')
        base = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
        (repo / 'src' / 'a.cpp').write_text('fix\n')
        (repo / 'src' / 'b.cpp').write_text('added\n')
        (repo / 'tests' / 'new_row.cpp').write_text('row\n')
        _git(repo, 'add', '-A')
        _git(repo, 'commit', '-q', '-m', 'fix')
        tip = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
        tip_tree = _git(repo, 'rev-parse', 'HEAD^{tree}').stdout.strip()

        if kind == 'revert-n':
            argv = ['revert', '-n', '--no-edit', tip]
        elif file_set == 'all':
            argv = ['checkout', base, '--',
                    'src/a.cpp', 'src/b.cpp', 'tests/new_row.cpp']
        else:
            argv = ['checkout', base, '--', 'src/a.cpp']
        proc = _git(repo, *argv)

        # The COMPOUND procedure removes the files the fix ADDED, apart from
        # the test file that carries the new row.
        if compound and kind == 'checkout-base' and file_set == 'modified':
            if (repo / 'src' / 'b.cpp').exists():
                _git(repo, 'rm', '-q', '-f', 'src/b.cpp')

        status = _git(repo, 'status', '--short').stdout
        tree = _git(repo, 'write-tree').stdout.strip()
        landed = bool(status.strip()) and (tree != tip_tree)
        a_path = repo / 'src' / 'a.cpp'
        a_text = a_path.read_text() if a_path.exists() else None
        b_exists = (repo / 'src' / 'b.cpp').exists()
        fix_gone = (a_text == 'base\n') and (not b_exists)
        detail = ('rc=%d status=%r tree=%s tip_tree=%s a_is_base=%s '
                  'added_file_present=%s%s'
                  % (proc.returncode, status, tree[:12], tip_tree[:12],
                     a_text == 'base\n', b_exists,
                     (' stderr=' + proc.stderr.strip().splitlines()[0])
                     if proc.stderr.strip() else ''))
        return {
            'landed': landed,
            'fix_gone': fix_gone,
            'detail': detail,
            'command': 'git ' + ' '.join(argv),
            'rc': proc.returncode,
            'status': status,
            'tree': tree,
        }


# --------------------------------------------------------------------------
# The judgement
# --------------------------------------------------------------------------

def judge(doc_text):
    """-> [finding, ...].  An empty list means the document PASSES."""
    findings = []
    checks = extract_checks(doc_text)
    c2 = checks.get(2)
    c12 = checks.get(12)
    if c2 is None:
        findings.append('the document has no check 2 to read')
    if c12 is None:
        findings.append('the document has no check 12 to read')
    if c2 is None or c12 is None:
        return findings

    taught = [(t, shape_of(t)) for t, prohibited in base_leg_templates(c2)
              if not prohibited]
    forbidden = set()
    for tmpl, prohibited in base_leg_templates(c12):
        if prohibited:
            forbidden.add(shape_of(tmpl))

    # C3 -- non-vacuity: the two passages must carry the material the checks
    # read, so neither check can go green by the text disappearing.
    if not forbidden:
        findings.append('check 12 forbids no base-leg revert spelling, so the '
                        'agreement check (C1) would read nothing')
    if not taught:
        findings.append('check 2 teaches no base-leg revert spelling, so there '
                        'is no procedure to measure (C2)')

    # C1 -- the two passages must not disagree.
    for tmpl, shape in taught:
        if shape in forbidden:
            findings.append('check 2 teaches %r, and check 12 forbids that '
                            'spelling' % tmpl)

    # C2 -- the taught procedure must land and remove the fix's change.
    compound = teaches_added_removal(c2)
    measured = []
    for tmpl, shape in taught:
        if shape[0] is None:
            continue
        measured.append((tmpl, measure_shape(shape, compound)))
    if taught and not any(m['landed'] and m['fix_gone'] for _, m in measured):
        for tmpl, m in measured:
            why = ('does not LAND' if not m['landed']
                   else 'lands but leaves the fix in the tree')
            findings.append('check 2 teaches %r, which %s on the shape that '
                            'matters (a fix that ADDED a file): %s'
                            % (tmpl, why, m['detail']))
    return findings


# --------------------------------------------------------------------------
# The self-test: fixed fixtures, so the mutations do not depend on the
# document that happens to be shipped.
# --------------------------------------------------------------------------

_FIXTURE_HEAD = """# Review contract: fixture

## The checks

1. **Read the diff, not the message.**
"""

_FIXTURE_TAIL = """
12. **The ratchet sweep.** `git checkout <base> -- <the files the commit
    touched>` is **NOT** the procedure. Revert **only the MODIFIED files**
    (`git checkout <base> -- <the files the commit MODIFIED>`) when a revert
    is not available.

## Verdict

Return exactly one verdict.
"""

# The BASE tree's check 2, VERBATIM (r30-c1 @ 647a08213c, lines 33-47).
# This is the defect the checker exists for, pinned as the issue's actual
# repro: it must be REJECTED, and it is rejected by the MEASUREMENT -- the
# spelling does not LAND -- and not by a phrase match.
BASE_CHECK2_VERBATIM = """\
2. **FAIL-WITHOUT, per row.** Revert only the fix's `src/` files to the base
   (`git checkout <base> -- <those src files>`), keeping the new tests, and run each row by name
   with `scripts/agent_check.sh <suite.name>`. It rebuilds the test binary, which a `bezelc`-only
   rebuild would not. Then restore with `git checkout <sha> -- <those src files>`, run again, and
   confirm `git status --short` is clean. Never `git stash`. Report each row: the fix rows must
   fail on the base, and any control rows pass in both legs. An aggregate like "4/4 PASS" hides
   a row that never failed. **Count the base-green rows** (owner, 2026-11-12): at most two per
   suite, each named in the commit body with the wrong fix it would catch. Every other base-green
   gtest row is a finding: it moves to the corpus (list it in your report for the harvest lane).
   Two or fewer unnamed is ACCEPT-W-NOTES; more is REJECT. A control row that stays green on the
   base is otherwise doing its job: an
   **admitting twin** — the same shape with a legal value — is meant to be green on BOTH arms,
   because the base admitting the legal value is correct behaviour. If a brief told the lane that
   both rows must be red on base, the brief is what is wrong; say so rather than rejecting a
   correct fix (runbook, *Review and dispatch*).
"""


def _fixture(check2_text, check12_text=None):
    """Build a minimal contract document around a check 2 (and a check 12)."""
    tail = _FIXTURE_TAIL if check12_text is None else check12_text
    return _FIXTURE_HEAD + check2_text + tail


def fixtures():
    """-> [(name, text, expect_rejected)] the self-test's fixed arms."""
    safe = ('2. **FAIL-WITHOUT, per row.** Revert with `git revert -n --no-edit '
            '<sha>` and confirm that it landed.\n')
    unsafe_all = ('2. **FAIL-WITHOUT, per row.** Revert with `git checkout <base> '
                  '-- <those src files>` and confirm that it landed.\n')
    unsafe_modified = ('2. **FAIL-WITHOUT, per row.** Revert with `git checkout '
                       '<base> -- <the files the commit MODIFIED>` and confirm '
                       'that it landed.\n')
    none_at_all = ('2. **FAIL-WITHOUT, per row.** Revert the fix somehow and '
                   'confirm that it landed.\n')
    arms = [
        ('safe-revert-n', _fixture(safe), False),
        ('unsafe-checkout-all', _fixture(unsafe_all), True),
        ('unsafe-checkout-modified', _fixture(unsafe_modified), True),
        ('no-base-leg-spelling', _fixture(none_at_all), True),
        # The BASE tree's check 2, verbatim: the issue's actual repro.
        ('base-check-2-verbatim', _fixture(BASE_CHECK2_VERBATIM), True),
    ]
    # C3's arm: check 12 forbids nothing, so C1 would read nothing.
    no_forbidden = _FIXTURE_TAIL.replace(
        '`git checkout <base> -- <the files the commit\n    touched>` is '
        '**NOT** the procedure. ', '')
    arms.append(('check-12-forbids-nothing', _fixture(safe, no_forbidden), True))
    return arms


def run_self_test(doc_text):
    """-> (ok, rows).  Every arm must come out the way it is declared."""
    rows = []
    ok = True
    for name, text, expect_rejected in fixtures():
        findings = judge(text)
        rejected = bool(findings)
        good = (rejected == expect_rejected)
        if not good:
            ok = False
        rows.append({
            'name': name,
            'expect_rejected': expect_rejected,
            'rejected': rejected,
            'ok': good,
            'findings': findings,
        })
    # The shipped document itself must PASS.
    findings = judge(doc_text)
    shipped_ok = not findings
    if not shipped_ok:
        ok = False
    rows.append({
        'name': 'shipped-document',
        'expect_rejected': False,
        'rejected': bool(findings),
        'ok': shipped_ok,
        'findings': findings,
    })
    return ok, rows


# --------------------------------------------------------------------------
# Entry point
# --------------------------------------------------------------------------

def _identity():
    return _ratchet_suffix(str(ROOT), str(pathlib.Path(__file__).resolve()))


def main(argv):
    parser = argparse.ArgumentParser(
        description='Semantic claim checker for docs/ops/review-contract.md.')
    parser.add_argument('--strict', action='store_true',
                        help='the gate-compatible spelling; same as the default')
    parser.add_argument('--self-test', action='store_true',
                        help='run the fixed mutant arms')
    parser.add_argument('--doc', default=None,
                        help='the document to check (default: the shipped one)')
    args = parser.parse_args(argv[1:])

    doc_path = pathlib.Path(args.doc) if args.doc else DEFAULT_DOC
    if not doc_path.is_file():
        sys.stderr.write('check_review_contract_failwithout: cannot read %s\n'
                         % doc_path)
        return 2
    doc_text = doc_path.read_text(encoding='utf-8')

    if args.self_test:
        ok, rows = run_self_test(doc_text)
        for row in rows:
            print('%-30s %-8s %s' % (row['name'],
                                     'REJECT' if row['rejected'] else 'ACCEPT',
                                     'ok' if row['ok'] else 'UNEXPECTED'))
            for f in row['findings']:
                print('    -> %s' % f)
        if not ok:
            print('CONTROL FAILED: an arm came out the other way.')
            return 1
        print('CONTROL HOLDS: every arm came out as declared, so the '
              'shipped document\'s PASS is not vacuous.')
        return 0

    findings = judge(doc_text)
    if findings:
        print('check_review_contract_failwithout: FAIL - %d finding(s)%s'
              % (len(findings), _identity()))
        for f in findings:
            print('  - %s' % f)
        return 1
    print('check_review_contract_failwithout: PASS - check 2 and check 12 '
          'agree about the fail-without spelling, and the spelling check 2 '
          'teaches was MEASURED to land and remove the fix\'s change on a fix '
          'that ADDED a file%s' % _identity())
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
