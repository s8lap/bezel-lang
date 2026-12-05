#!/usr/bin/env python3
"""A SEMANTIC claim checker for review_base_leg.git()'s docstring.

A prose change cannot turn a test row red, so this probe does the next best
thing: it MEASURES what the docstring talks about, and then checks the
docstring's claims against that measurement.  It exits 0 when every claim the
docstring makes survives the measurement, and non-zero when one does not.

No `assert` statement is used anywhere in this file, and the file is run under
PYTHONOPTIMIZE=1 as well as the default interpreter -- under -O an `assert`
would be stripped and a check built on one would pass vacuously (#10379).

The measurements live in `scripts/review_base_leg_probe.py`; this file is the
judging half.

Checks
  C1  count discipline    the docstring states a FLOOR, or a closed count that
                          the measurement does not falsify
  C2  fd-category blanket a "raises nothing" claim about the int / FILE
                          DESCRIPTOR category, when the measurement shows that
                          category CAN raise, must be instance-scoped
  C3  over-stated trigger a CATEGORY claim that a non-path value raises
                          TypeError, when the measurement found a non-path
                          value that does NOT raise, must be instance-scoped
  C4  summary claim       "Never raises `OSError`." must hold -- measured
                          OSError-family raising rows must be 0
  C5  no phantom shape    every exception class the docstring names must be one
                          the measurement actually produced (OSError excepted:
                          it is the class the summary promises NOT to raise)
  C6  reachability        "NONE is reachable from this script" must hold: every
                          argument position at every call of the git() family
                          must be PROVABLY a `str`, resolved IN ITS OWN SCOPE
  C7  named origins       every identifier a NON-LITERAL argument position
                          depends on must be NAMED by the docstring, so that
                          the enumeration of the argument origins cannot
                          overstate its own coverage

`--mutants` builds one mutant per direction from the file under test and
requires the checker to reject EVERY one of them: a checker that would have
passed a defect is not a checker.
"""

import builtins
import importlib.util
import os
import re
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))


def load_probe():
    """Load the probing half BY PATH (no __pycache__ entry can shadow it)."""
    spec = importlib.util.spec_from_file_location(
        'rbl_probe', os.path.join(HERE, 'review_base_leg_probe.py'))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def site_of(row):
    """Classify WHERE a raise came from, by the DEEPEST traceback frame."""
    o = row['origin']
    if 'genericpath' in o or 'posixpath' in o or 'ntpath' in o:
        return 'os.path.isdir'
    if 'subprocess' in o:
        return 'subprocess.run'
    return 'the value itself'


def measured_shapes(rows):
    """-> {shape_key: [labels]} with shape_key = (slot, exception, site)."""
    out = {}
    for r in rows:
        if r['kind'] != 'raised':
            continue
        out.setdefault((r['slot'], r['exc_type'], site_of(r)), []).append(r['label'])
    return out


# The category C2 is about: a `repo` that is an integer / integer-like, i.e. the
# values os.stat reads as a FILE DESCRIPTOR.
FD_LABEL_RE = re.compile(r'^(int |bool |MyInt\(|Indexy\()', re.I)

# The class the summary PROMISES not to raise is READ OUT OF THE DOCSTRING,
# not taken from a fixed list: a fixed list silently passes a docstring that
# promises a class the measurement DID produce, and it silently exempts a
# class the measurement never produced.
SUMMARY_RE = re.compile(r'Never\s+raises\s+`?([A-Za-z_][A-Za-z0-9_]*)`?', re.I)


def promised_class(flat):
    """-> the exception class the docstring promises NOT to raise, or None."""
    m = SUMMARY_RE.search(flat)
    return m.group(1) if m else None


def class_family(name):
    """-> {class name} and the names of every subclass of it."""
    cls = getattr(builtins, name, None)
    if not isinstance(cls, type) or not issubclass(cls, BaseException):
        return set()
    out = set()
    stack = [cls]
    while stack:
        c = stack.pop()
        if c.__name__ in out:
            continue
        out.add(c.__name__)
        stack.extend(c.__subclasses__())
    return out

COUNT_RE = re.compile(
    r'(?P<floor>AT LEAST\s+)?(?P<word>TWO|THREE|FOUR|FIVE|SIX|SEVEN|EIGHT)\s+'
    r'SHAPES?\s+STILL\s+RAISE', re.I)

WORD2NUM = {'TWO': 2, 'THREE': 3, 'FOUR': 4, 'FIVE': 5, 'SIX': 6, 'SEVEN': 7,
            'EIGHT': 8}

NOTHING_RE = re.compile(r'raises nothing|raised nothing|does not raise', re.I)
# A clause boundary: a period or semicolon FOLLOWED BY WHITESPACE.  Splitting on
# a bare "." would tear `os.path.isdir` apart, so the whitespace is required.
CLAUSE_SPLIT_RE = re.compile(r'(?<=[.;])\s+')
# The claim C2 is about is scoped to the int / file-descriptor category.
FD_MARKER_RE = re.compile(r'\bint\b|FILE DESCRIPTOR|\bfd\b', re.I)
# An INSTANCE-scoped qualification: a concrete call with a NUMERIC argument,
# i.e. a call the battery actually made.  `os.path.isdir` with no parentheses
# names the FUNCTION, not an instance, and does not qualify a claim.
INSTANCE_FD_RE = re.compile(r'os\.path\.(?:isdir|exists)\(\s*-?\d+\s*\)')

# C3 -- the OVER-STATED TRIGGER.  The phrase is WIDENED so that a category
# phrasing that KEEPS the word "path-like" is caught as well (issue #10384's
# N-2: `not a path` alone does not match `not path-like`).
OVERSTATED_RE = re.compile(
    r'not\s+(?:a\s+|an\s+|any\s+)?path\b(?:[-\s]like)?', re.I)
# The raising verb, in any tense: "raises TypeError", "raised TypeError".
RAISES_TYPEERROR_RE = re.compile(r'rais(?:e|es|ed)\s+TypeError', re.I)
# A CONCRETE INSTANCE: a call of the git() family with a numeric argument, or
# an explicit None/number assignment.  This is what makes a claim
# instance-scoped rather than a claim about a CATEGORY.
INSTANCE_RE = re.compile(
    r'\b(?:git|git_lines|git_zlines|certify|top_level_problem)\s*\(\s*[^)]*\d'
    r'[^)]*\)'
    r'|\b\w+\s*=\s*(?:None|-?\d+)\b')
# Any exception-class token the docstring names, not a fixed list: a fixed list
# silently passes a docstring that names a class nobody measured.
EXC_TOKEN_RE = re.compile(r'\b[A-Z][A-Za-z0-9_]*(?:Error|Exception)\b')


def _after_last_top_level_comma(text):
    """The text after the last COMMA that is not inside brackets.

    A comma inside a call's own parentheses (`git(dir, 123)`) is part of the
    instance, not a separator between two claims.
    """
    depth = 0
    cut = 0
    for i, ch in enumerate(text):
        if ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        elif ch == ',' and depth == 0:
            cut = i + 1
    return text[cut:]


def check_c3(doc_flat, nonpath_no_raise):
    """-> (failure_or_None, detail).

    A clause that says a NON-PATH value raises TypeError is a CATEGORY claim
    unless the clause is instance-scoped: a concrete measured call, with no
    COMMA between the instance and the phrase, governs it.  The instance must
    come BEFORE the phrase, so a clause that mentions an instance and then
    makes a SEPARATE category claim is still caught.
    """
    for clause in CLAUSE_SPLIT_RE.split(doc_flat):
        m = OVERSTATED_RE.search(clause)
        if m is None:
            continue
        if RAISES_TYPEERROR_RE.search(clause) is None:
            continue
        before = clause[:m.start()]
        after_last_comma = _after_last_top_level_comma(before)
        if INSTANCE_RE.search(after_last_comma):
            continue          # instance-scoped: a concrete measured call governs it
        if not nonpath_no_raise:
            continue          # the measurement found no counter-example
        return ('C3: the docstring still carries the over-stated trigger %r, '
                'and the measurement found %d non-path value(s) that do NOT '
                'raise (%s)'
                % (clause[:180], len(nonpath_no_raise),
                   ', '.join(nonpath_no_raise[:4])), clause[:180])
    return (None, '')


def check_c2(doc_flat, fd_can_raise, fd_raising):
    """-> failure_or_None.

    Scoped to the CLAUSE, not to a character window: a wide window let an
    unrelated `git(dir, 123)` instance 150 characters earlier "qualify" a
    blanket claim about the fd category, which was a FALSE PASS (mutant M1).
    """
    unqualified = []
    for cl in CLAUSE_SPLIT_RE.split(doc_flat):
        if NOTHING_RE.search(cl) is None:
            continue
        if FD_MARKER_RE.search(cl) is None:
            continue          # not a claim about the fd category at all
        if INSTANCE_FD_RE.search(cl):
            continue          # instance-scoped: names a concrete measured call
        unqualified.append(cl)
    if fd_can_raise and unqualified:
        return ('C2: the measurement shows the int / FILE DESCRIPTOR category '
                'CAN raise (%s), and this clause asserts without an instance '
                'that it does not: %r'
                % (', '.join(fd_raising), unqualified[0]))
    return None


def check_c7(doc_flat, names, unnamed):
    """-> failure_or_None.

    Every identifier a NON-LITERAL argument position depends on must be NAMED
    by the docstring.  Without this the docstring's enumeration of the
    argument origins can overstate its own coverage -- which is exactly what
    "every argument is a literal or an argv string" did (issue #10384's N-4).
    """
    if unnamed:
        return ('C7: %d non-literal argument position(s) have an origin that '
                'cannot be named, so the docstring cannot be checked against '
                'them' % unnamed)
    missing = [n for n in names if not re.search(r'\b%s\b' % re.escape(n),
                                                 doc_flat)]
    if missing:
        return ('C7: the docstring does not NAME %d of the identifier(s) a '
                'non-literal argument position depends on: %s'
                % (len(missing), ', '.join(missing)))
    return None


def run_checks(path, probe):
    """-> (failures, report_lines)."""
    mod, repo_rows, arg_rows = probe.measure(path)
    rows = repo_rows + arg_rows
    shapes = measured_shapes(rows)
    n_shapes = len(shapes)
    classes = sorted({k[1] for k in shapes})

    fd_can_raise = any(r['kind'] == 'raised' and r['slot'] == 'repo'
                       and FD_LABEL_RE.match(r['label']) for r in repo_rows)
    fd_raising = [r['label'] for r in repo_rows
                  if r['kind'] == 'raised' and FD_LABEL_RE.match(r['label'])]

    PATH_TYPES = ('str', 'bytes', 'MyStr', 'MyBytes',
                  'PathLikeStr', 'PathLikeBytes')
    nonpath_no_raise = [r['label'] for r in repo_rows
                        if r['kind'] == 'returned'
                        and r.get('valtype') not in PATH_TYPES]

    doc = mod.git.__doc__ or ''
    flat = ' '.join(doc.split())
    promised = promised_class(flat)
    family = class_family(promised) if promised else set()
    promised_rows = [r for r in rows if r['kind'] == 'raised'
                     and r['exc_type'] in family]

    out = []
    failures = []

    # ---- C1: count discipline -------------------------------------------
    m = COUNT_RE.search(flat)
    if m is None:
        failures.append('C1: the docstring states no raising-shape count at '
                        'all, so it is neither complete nor explicitly '
                        'non-exhaustive')
        out.append('C1 count sentence            : ABSENT')
    else:
        claimed = WORD2NUM[m.group('word').upper()]
        is_floor = bool(m.group('floor'))
        out.append('C1 claimed count             : %s%d (%s)'
                   % ('AT LEAST ' if is_floor else '', claimed,
                      'floor' if is_floor else 'CLOSED-WORLD'))
        out.append('C1 measured count            : %d' % n_shapes)
        if is_floor:
            if n_shapes < claimed:
                failures.append('C1: the docstring claims a floor of %d but '
                                'only %d shapes were measured'
                                % (claimed, n_shapes))
        else:
            if claimed != n_shapes:
                failures.append('C1: the docstring makes a CLOSED-WORLD claim '
                                'of %d shapes; %d were measured'
                                % (claimed, n_shapes))

    # ---- C2: the fd-category blanket ------------------------------------
    f2 = check_c2(flat, fd_can_raise, fd_raising)
    out.append('C2 "raises nothing" phrases  : %d'
               % len(NOTHING_RE.findall(flat)))
    if f2:
        failures.append(f2)

    # ---- C3: the over-stated trigger ------------------------------------
    f3, c3_detail = check_c3(flat, nonpath_no_raise)
    out.append('C3 over-stated trigger      : %s'
               % ('PRESENT' if f3 else 'absent'))
    out.append('C3 non-path values measured NOT to raise: %d %s'
               % (len(nonpath_no_raise), nonpath_no_raise[:6]))
    if f3:
        failures.append(f3)

    # ---- C4: the summary claim -----------------------------------------
    out.append('C4 promised class           : %s' % (promised or 'ABSENT'))
    out.append('C4 measured rows of that class: %d' % len(promised_rows))
    if promised is None:
        failures.append('C4: the docstring states no "Never raises `X`" '
                        'summary, so it promises nothing about the classes it '
                        'can raise')
    elif promised_rows:
        failures.append('C4: the summary promises "Never raises `%s`" but %d '
                        'row(s) raised it: %s'
                        % (promised, len(promised_rows),
                           ', '.join(sorted({r['exc_type']
                                             for r in promised_rows}))))

    # ---- C5: no phantom shape ------------------------------------------
    named = sorted(set(EXC_TOKEN_RE.findall(flat)))
    phantom = [c for c in named
               if c not in classes and c not in family]
    out.append('C5 exception classes named  : %s' % ', '.join(named))
    out.append('C5 phantom classes          : %s' % (', '.join(phantom) or 'none'))
    if phantom:
        failures.append('C5: the docstring names exception class(es) the '
                        'measurement never produced: %s' % ', '.join(phantom))

    # ---- C6: reachability, resolved in the scope the name is used in -----
    reach = probe.analyze(path)
    unproven = [r for r in reach if r[3] == 'UNPROVEN']
    out.append('C6 argument positions        : %d' % len(reach))
    out.append('C6 UNPROVEN positions        : %d' % len(unproven))
    if unproven:
        failures.append('C6: %d argument position(s) could not be proven a '
                        '`str`, so "NONE is reachable from this script" is '
                        'not established: %s'
                        % (len(unproven),
                           '; '.join('line %d %s[%d]: %s'
                                     % (r[0], r[1], r[2], r[4])
                                     for r in unproven[:4])))

    # ---- C7: the enumeration has to NAME its origins --------------------
    names, unnamed = probe.origin_names(path)
    out.append('C7 non-literal origins       : %s' % ', '.join(names))
    f7 = check_c7(flat, names, unnamed)
    if f7:
        failures.append(f7)

    out.insert(0, '######## ARM=%s ########' % os.path.basename(path))
    out.insert(1, 'measured distinct raising shapes : %d' % n_shapes)
    out.insert(2, 'measured exception classes       : %s' % ', '.join(classes))
    return failures, out


# --------------------------------------------------------------------------
# The mutant control: one mutant per direction, each of which must make the
# checker exit non-zero.  A checker that passes the file under test and fails
# nothing else proves nothing.
# --------------------------------------------------------------------------

INSTANCE_CLAUSE = (
    "    `git(dir, 123)` - an ARGUMENT that is not path-like - raised TypeError out\n"
    "    of `subprocess.run`.  The count is a FLOOR, not a closed set, because the\n")

FD_CLAUSE = (
    "    read as a FILE DESCRIPTOR, and `os.path.isdir(123)` returned `False` and\n"
    "    raised nothing, yet an integer naming an OPEN DIRECTORY fd passes that\n"
    "    guard and then raises TypeError out of `subprocess.run`, while an\n"
    "    OUT-OF-RANGE integer (`2**70`) raises OverflowError from `os.path.isdir`.\n")

MUTANTS = [
    ('B1_category_path_like',
     INSTANCE_CLAUSE,
     "    an ARGUMENT that is not path-like raises TypeError out of\n"
     "    `subprocess.run`.  The count is a FLOOR, not a closed set, because the\n",
     'a CATEGORY claim that KEEPS the word "path-like" (issue #10384 N-2)'),
    ('B2_category_not_a_path',
     INSTANCE_CLAUSE,
     "    an ARGUMENT that is not a path raises TypeError out of\n"
     "    `subprocess.run`.  The count is a FLOOR, not a closed set, because the\n",
     "a CATEGORY claim in the wording 'not a path' (the control's twin)"),
    ('M1_blanket_raises_nothing',
     FD_CLAUSE,
     "    read as a FILE DESCRIPTOR and raises nothing; `repo=None` raised\n"
     "    TypeError here, and `git(dir, 123)` raised TypeError here.\n",
     "a blanket claim about the int / FILE DESCRIPTOR category"),
    ('M2_closed_world_THREE',
     '    AT LEAST THREE SHAPES STILL RAISE, and NONE is reachable from this script\n',
     '    THREE SHAPES STILL RAISE, and NONE is reachable from this script\n',
     'a CLOSED-WORLD count instead of a floor'),
    ('M3_reviewers_prescribed_narrowing',
     FD_CLAUSE,
     "    read as a FILE DESCRIPTOR, so `os.path.isdir` does not raise for it.\n",
     'the narrowing a review once prescribed, which is itself false'),
    ('M4_overstated_trigger',
     '    a value that raised it here: `repo=None` raised TypeError from\n'
     '    `os.path.isdir`;',
     '    a value that raised it here: a `repo` that is not a path raises\n'
     '    TypeError from `os.path.isdir`;',
     "the over-stated trigger of the base revision"),
    ('M5_phantom_exception_class',
     '    OUT-OF-RANGE integer (`2**70`) raises OverflowError from `os.path.isdir`.\n',
     '    OUT-OF-RANGE integer (`2**70`) raises ZeroDivisionError from\n'
     '    `os.path.isdir`.\n',
     'a PHANTOM exception class the measurement never produced'),
    ('M6_unnamed_origin',
     '    constant (`SCAN_ROOTS`), an argv string or git\'s own `rev-parse` sha\n',
     '    constant, an argv string or git\'s own `rev-parse` sha\n',
     'an enumeration that does not NAME the identifier it depends on (N-4)'),
    ('M7_summary_promises_a_measured_class',
     'Never raises `OSError`.',
     'Never raises `TypeError`.',
     'the summary promises a class the measurement DID produce'),
    ('R1_scope_injection',
     '        # 1. The clean base leg PASSES.\n',
     '        td = 123   # INJECTED: a non-str rebound to the name `td`\n'
     '        # 1. The clean base leg PASSES.\n',
     'a non-str reaching git() -- the SCOPE injection (issue #10384 N-3)'),
]


def run_mutants(path, probe):
    """Build every mutant and require the checker to reject every one."""
    with open(path) as fh:
        src = fh.read()
    tmpdir = tempfile.mkdtemp(prefix='rbl-mutants-')
    env_rows = []
    try:
        for name, old, new, defect in MUTANTS:
            if old not in src:
                env_rows.append((name, defect, 'NOT BUILT',
                                 'the anchor text is not in the file under test'))
                continue
            mutant_path = os.path.join(tmpdir, 'mutant_%s.py' % name)
            with open(mutant_path, 'w') as f:
                f.write(src.replace(old, new, 1))
            try:
                failures, _ = run_checks(mutant_path, probe)
            except Exception as exc:            # noqa: BLE001
                env_rows.append((name, defect, 'ERROR',
                                 'the mutant did not even parse: %r' % (exc,)))
                continue
            env_rows.append((name, defect, 1 if failures else 0,
                             ' | '.join(f[:160] for f in failures)))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return env_rows


def main(argv):
    args = [a for a in argv[1:] if not a.startswith('--')]
    mutants = '--mutants' in argv
    if len(args) != 1:
        sys.stderr.write('usage: check_review_base_leg_claims.py [--mutants] '
                         '<path-to-review_base_leg.py>\n')
        return 2
    path = args[0]
    probe = load_probe()

    if mutants:
        rows = run_mutants(path, probe)
        print('%-28s %-6s %s' % ('mutant', 'exit', 'direction'))
        for name, defect, rc, fails in rows:
            print('%-28s %-6s %s' % (name, rc, defect))
            if fails:
                print('    -> %s' % fails)
        bad = [r for r in rows if r[2] != 1]
        print()
        if bad:
            print('CONTROL FAILED: %d direction(s) did NOT make the checker '
                  'exit non-zero: %s'
                  % (len(bad), ', '.join(r[0] for r in bad)))
            return 1
        print('CONTROL HOLDS: every one of the %d directions makes the checker '
              'exit non-zero, so the file under test\'s PASS is not vacuous.'
              % len(rows))
        return 0

    failures, out = run_checks(path, probe)
    for line in out:
        print(line)
    print()
    if failures:
        print('RESULT: FAIL (%d)' % len(failures))
        for f in failures:
            print('  - %s' % f)
        return 1
    print('RESULT: PASS - every claim the docstring makes survives the '
          'measurement')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
