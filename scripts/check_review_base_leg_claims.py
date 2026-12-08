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
  C3  over-stated trigger a CATEGORY claim that a non-path value raises an
                          exception class, when the measurement found a
                          non-path value that does NOT raise THAT class, must
                          be instance-scoped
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
  C8  origin provenance   the kind the enumeration gives an origin must be the
                          kind the MEASUREMENT finds for it -- naming a path
                          an "argv string" is a wrong claim, and a naming
                          check cannot see it

`--mutants` builds one mutant per direction from the file under test and
requires the checker to reject EVERY one of them: a checker that would have
passed a defect is not a checker.

The mutant control also covers the SEPARATOR DIMENSION -- the spellings that
separate the instance from the over-stated phrase, and so make the phrase a
claim of its own.  The instrument recognises such a boundary through FOUR
sources -- the two word lists, the comma pattern and the clause terminators
-- and the CONTRACT (`SEPARATOR_SPELLINGS`) names the 20 spellings they
carry: the seven coordinating conjunctions, the ten subordinators, the
comma, and the two CLAUSE TERMINATORS (the period and the semicolon), which
end a clause and so put the phrase in a clause of its own.  Each of them has
a direction of its own, so a narrowing that stops a spelling from counting is
a direction the control reports, and not a silent loss of coverage (issue
#10419).

The CONTRACT is compared with those FOUR sources in BOTH directions by a
control row, and that row also reads the instrument's boundary PATHS out of
the module's own AST: so a spelling the sources carry and the CONTRACT does
not name is a red row, a spelling the CONTRACT names and the sources do not
carry is a red row, and a boundary path of the two shapes the AST walk reads
(a `_separators(gap, NAME)` call and a `NAME.split(...)` call on a
module-level pattern) added without a CONTRACT entry is a red row as well.
The number above is a count over the twenty spellings the four named sources
carry; the instrument's own set is AT LEAST those twenty.  RESIDUAL, MEASURED
(review of #10419): a fifth spelling applied through a helper that calls
`.finditer` on a module-level pattern, or through a pattern compiled inside a
function, is recognised by the instrument and is NOT detected by the AST walk;
the control stays green (22 tests).  A row of its own measures the stated
number against the CONTRACT.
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
    """Load the probing half BY PATH.

    Loading BY PATH fixes the module's RESOLUTION: the file is named
    outright, so no module of the same name from elsewhere on `sys.path` can
    take its place.  It is NOT a defence against the byte-code cache -- the
    loader still consults `scripts/__pycache__/`, and an entry whose header
    records this source's mtime and size IS used INSTEAD of the source.
    MEASURED (issue #10419): a tampered entry shadowed the module, and the
    marker it printed was the checker's FIRST line of output.
    """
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
# The CLAUSE TERMINATORS -- the characters that END a clause.  A period or a
# semicolon FOLLOWED BY WHITESPACE ends one; splitting on a bare "." would
# tear `os.path.isdir` apart, so the whitespace is required.
#
# The clause split is a CLAIM BOUNDARY too, and not a lesser one: the
# instance and the over-stated phrase land in DIFFERENT CLAUSES, so the
# phrase is a claim of its own.  The set is therefore a NAMED CONSTANT and
# the pattern is BUILT from it, so that the terminators are ENUMERABLE -- a
# narrowing of the clause split that dropped a terminator used to be
# invisible to every row of the control (issue #10419, MEASURED: dropping the
# ";" or the "." from the split made the checker stop rejecting the shape
# that terminator joins, and left all 21 rows of the control green).
#
# The characters that are SPECIAL inside a character class, and so have to be
# escaped when a terminator goes into one.  Every other character is literal
# there, which is why the built pattern is the same pattern the literal
# `(?<=[.;])\s+` was -- the built one and the literal one match the same
# text.
_CLASS_SPECIAL = set('\\]^-[')


def _clause_split_pattern(terminators):
    """-> the pattern that splits a clause at any of `terminators`.

    The construction is NAMED, so that a control can build the shipped rule
    with ONE terminator removed -- and so that the shipped rule with no
    terminator at all is a pattern that matches NOTHING, rather than one that
    splits everywhere.
    """
    if not terminators:
        return re.compile(r'(?!)')
    cls = ''.join('\\' + t if t in _CLASS_SPECIAL else t
                  for t in terminators)
    return re.compile(r'(?<=[%s])\s+' % cls)


CLAUSE_TERMINATORS = ('.', ';')
CLAUSE_SPLIT_RE = _clause_split_pattern(CLAUSE_TERMINATORS)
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
# The raising verb, in any tense, FOLLOWED BY THE NAME of the exception class
# the claim is about.  The class is READ OUT OF THE CLAUSE, not taken from a
# fixed list: a fixed list is blind to every class outside it, which is the
# defect issue #10403 is about.  The class set the MEASUREMENT produced when
# this was written is OverflowError, RuntimeError, TypeError and ValueError
# (measured, not assumed); the pattern does not encode that set, so a class
# the measurement has not produced is policed too.
#
# The gate is matched CASE-INSENSITIVELY, as the BASE's own gate was: the
# base's `re.I` covered "raises TypeError", "Raises TypeError" and "raises
# typeerror" alike, and a GENERALISATION must not narrow what it covers, so
# the verb AND the class token are matched in any case here (the class token
# is `[A-Za-z]` because of that, not a capitalisation requirement).  A class
# spelled in a different case is the SAME class, so the comparison against
# the measured classes below is case-insensitive too.
RAISES_EXC_RE = re.compile(
    r'rais(?:e|es|ed)\s+`?(?P<cls>[A-Za-z][A-Za-z0-9_]*(?:Error|Exception))`?',
    re.I)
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


def _separator_pattern(words):
    """-> the pattern that recognises `words` as CLAIM BOUNDARIES.

    The construction is NAMED, so that a control can build the shipped rule
    with ONE spelling removed -- and so that the shipped rule with an empty
    word list is a pattern that matches NOTHING, rather than one that
    matches everywhere.
    """
    if not words:
        return re.compile(r'(?!)')
    return re.compile(r'\b(?:%s)\b' % '|'.join(words), re.I)


# The CONJUNCTIONS that join TWO claims inside one clause.  A conjunction
# between an instance and the over-stated phrase means the two are SEPARATE
# claims, so the instance does not GOVERN the phrase: "`repo=None` raised
# TypeError and a `repo` that is not a path raises TypeError" is two claims,
# and only the first one is instance-scoped.  (Issue #10386's N-A.)
#
# The list is the COORDINATING conjunctions, and only those: they join two
# INDEPENDENT claims.  A SUBORDINATOR ("because", "while", "although",
# "whereas", "since", "if", "unless", "when") introduces a DEPENDENT clause,
# which in this shape ("<instance> ... because ... not a path") is still
# about the same subject -- reading it as a separator would reject a claim
# that IS instance-scoped.  The SUBORDINATORS are handled by their own rule
# below, which asks whether the dependent clause carries a claim of its own.
CONJUNCTION_WORDS = (
    'and', 'or', 'nor', 'but', 'so', 'yet', 'plus',
)
CONJUNCTION_RE = _separator_pattern(CONJUNCTION_WORDS)

# The SUBORDINATORS -- the words that introduce a DEPENDENT clause.  A
# subordinator is a claim boundary ONLY when the dependent clause it
# introduces carries a claim of its own, i.e. its own TypeError-raising
# verb: "a `repo` that is not a path raises TypeError" is a SECOND claim,
# while "it is not path-like" -- a predicate about the instance the clause
# already names -- is not.  Treating every subordinator as a boundary
# (issue #10398's first candidate) rejects 100 of the 184 GOOD shapes in the
# generated clause set and accepts none of the BAD ones the rule below
# rejects, so it is not what ships.
#
# The list is a NAMED CONSTANT, not a heuristic, and it is closed: a
# subordinator outside it is not a boundary.  What this rule does NOT parse
# is recorded in the handback: no subject, no noun phrase, no clause tree.
SUBORDINATOR_WORDS = (
    'while', 'because', 'since', 'although', 'though', 'whereas',
    'if', 'unless', 'when', 'whenever',
)
SUBORDINATOR_RE = _separator_pattern(SUBORDINATOR_WORDS)

# The COMMA is a claim boundary as well: a comma between the instance and
# the phrase separates two claims.  It is a NAMED PATTERN, so that a control
# can see a narrowing that stops it counting, the way it can for the two
# word lists.
COMMA_SEPARATOR_RE = re.compile(',')


def _depth_at(text):
    """-> [depth] the bracket depth at each character index of `text`."""
    depth = 0
    out = []
    for ch in text:
        out.append(depth)
        if ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth = max(0, depth - 1)
    return out


def _separators(gap, rx):
    """-> the matches of `rx` in `gap` that are NOT inside brackets."""
    depth = _depth_at(gap)
    return [m for m in rx.finditer(gap) if depth[m.start()] == 0]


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


def _dependent_clause(clause, start):
    """-> the text from `start` to the next TOP-LEVEL claim boundary.

    The dependent clause a subordinator introduces ends at the next
    top-level comma, COLON, coordinating conjunction or subordinator -- the
    same "top level" the rest of this check uses, so a comma inside a call's
    own brackets is part of the instance, not a boundary.  Bounding it here
    is what keeps a LATER claim's verb from being read as the dependent
    clause's own: in "`git(dir, 123)` raised TypeError while it is not
    path-like, and `git(dir, 456)` raised TypeError" the second verb
    belongs to the claim after the comma, not to the dependent clause.

    A COLON bounds it because a colon introduces a RESTATEMENT, not a new
    claim: "it is not path-like: it raised TypeError" says one instance-
    scoped thing twice, and without the bound the restatement's verb reads
    as the dependent clause's own.  An opening BRACKET deliberately does NOT
    bound it: `_subordinate_claim` makes the raising-verb search bracket-
    aware instead, which separates a parenthetical restatement ("it is not
    path-like (it raised TypeError)") from a claim whose verb sits OUTSIDE
    the bracket ("a `repo` (that is not a path) raises TypeError") -- a
    separation bounding at the bracket would destroy.

    THE TWO EXCEPTIONS THIS LEAVES, stated rather than left to be discovered,
    and ENUMERATED as `(N) LABEL` items so that a control row can compare this
    list with what the rule actually stops catching:

      (1) COLON -- a category claim whose ONLY raising verb is introduced by a
          top-level colon ("a `repo` that is not a path: it raises TypeError")
          is no longer read as a separate claim.  Filed as issue #10406.
      (2) BRACKETED VERB -- a category claim whose ONLY raising verb sits
          INSIDE a bracket ("a `repo` that is not a path (raises TypeError)",
          or the whole claim in brackets) is no longer read as a separate
          claim, because `_subordinate_claim` counts a verb at bracket depth 0
          only.  Filed as issue #10409.

    Telling EITHER of them from the instance-scoped restatement above needs
    the SUBJECT of the phrase, and this check does not parse a subject;
    neither residual is folded in here.  A SEMICOLON needs no bound:
    `CLAUSE_SPLIT_RE` has already split the clause at it.
    """
    depth = _depth_at(clause)
    cut = len(clause)
    for i in range(start, len(clause)):
        if depth[i] != 0:
            continue
        if clause[i] in ',:':
            cut = i
            break
        if (CONJUNCTION_RE.match(clause, i) is not None
                or SUBORDINATOR_RE.match(clause, i) is not None):
            cut = i
            break
    return clause[start:cut]


def _phrase_class(clause, phrase_end):
    """-> the exception class the phrase ending at `phrase_end` is about.

    The class is the one named by the FIRST raising verb AFTER the phrase;
    when the phrase carries no raising verb of its own, the one named by the
    LAST raising verb BEFORE it.  It is READ OUT OF THE CLAUSE, so a claim
    about a class the check has never heard of is policed as well (issue
    #10403).
    """
    after = RAISES_EXC_RE.search(clause, phrase_end)
    if after is not None:
        return after.group('cls')
    before = None
    for m in RAISES_EXC_RE.finditer(clause, 0, phrase_end):
        before = m
    return before.group('cls') if before is not None else None


def _subordinate_claim(gap, gap_start, clause):
    """-> True when a SUBORDINATOR in `gap` introduces a SEPARATE claim.

    A subordinator introduces a DEPENDENT clause, and a dependent clause is
    a claim of its own only when it carries its OWN raising verb:
    "a `repo` that is not a path raises TypeError" is a second claim, while
    "it is not path-like" -- a predicate about the instance the clause
    already names -- is not.  The nearest subordinator before the phrase is
    the one whose dependent clause the phrase belongs to, so the LAST one in
    the gap is the one that is read.

    The verb must be at TOP LEVEL, i.e. this is the checker's existing
    notion of "top level" -- brackets respected -- applied to the verb
    search: a raising verb OUTSIDE the bracket is the dependent clause's own
    claim ("a `repo` (that is not a path) raises TypeError"), while one INSIDE
    a bracket is NOT counted.  Counting a bracketed verb is what made the
    ordinary instance-scoped restatement ("it is not path-like (it raised
    TypeError)") read as two claims; ignoring a verb outside the bracket would
    lose the category claim, so neither end of the bracket is a bound on the
    clause itself.

    A bracketed verb is USUALLY a parenthetical restatement, but NOT ALWAYS,
    and the blanket must not be read the other way either: a category claim
    whose ONLY raising verb sits INSIDE a bracket ("a `repo` that is not a
    path (raises TypeError)") is that category's own claim, and skipping the
    verb loses it.  Telling the two apart needs the SUBJECT of the phrase,
    which this check does not parse; that residual is filed as issue #10409
    and is enumerated as exception (2) in `_dependent_clause`.
    """
    subs = _separators(gap, SUBORDINATOR_RE)
    if not subs:
        return False
    dep = _dependent_clause(clause, gap_start + subs[-1].end())
    dep_depth = _depth_at(dep)
    return any(dep_depth[m.start()] == 0
               for m in RAISES_EXC_RE.finditer(dep))


def check_c3(doc_flat, nonpath_no_raise, nonpath_raised=None):
    """-> (failure_or_None, detail).

    A clause that says a NON-PATH value raises an exception class is a
    CATEGORY claim unless the clause is instance-scoped: a concrete measured
    call governs it.  The instance must come BEFORE the phrase, and NOTHING
    may separate the two -- neither a top-level COMMA nor a top-level
    CONJUNCTION, nor a top-level SUBORDINATOR whose dependent clause carries a
    claim of its own.  A conjunction joins two claims into one clause, so a
    clause that names an instance and then makes a SEPARATE category claim
    joined by "and" is still caught (issue #10386's N-A); the same holds for
    one joined by a SUBORDINATOR ("while"), whose dependent clause states its
    own raising claim (issue #10398).

    The CLASS the phrase is about is READ OUT OF THE CLAUSE (`_phrase_class`),
    not matched against a fixed name: a fixed name is blind to every other
    class, so a category claim about any other class passed unchecked (issue
    #10403).  The verb and the class are matched in ANY case, as the base's
    own `re.I` gate matched them: a generalisation must not narrow what it
    covers.

    The COUNTER-EXAMPLES are the non-path values the measurement saw raise
    NOTHING (`nonpath_no_raise`) plus, when `nonpath_raised` is given, the
    non-path values that raised a class OTHER than the one the phrase names
    -- a value that raised another class did not raise this one, and a class
    spelled in a different case is the SAME class.  Without `nonpath_raised`
    only the values that raised nothing are used.
    """
    for clause in CLAUSE_SPLIT_RE.split(doc_flat):
        if RAISES_EXC_RE.search(clause) is None:
            continue
        for m in OVERSTATED_RE.finditer(clause):
            before = clause[:m.start()]
            # The instance that GOVERNS the phrase is the NEAREST one before
            # it: an earlier instance is separated from the phrase by at
            # least everything that separates the nearest one.
            instances = list(INSTANCE_RE.finditer(before))
            governed = False
            if instances:
                gap_start = instances[-1].end()
                gap = clause[gap_start:m.start()]
                governed = not (_separators(gap, CONJUNCTION_RE)
                                or _separators(gap, COMMA_SEPARATOR_RE)
                                or _subordinate_claim(gap, gap_start, clause))
            if governed:
                continue          # instance-scoped: a concrete measured call
            cls = _phrase_class(clause, m.end())
            if cls is None:
                continue          # the phrase names no class: nothing to check
            cex = list(nonpath_no_raise)
            if nonpath_raised:
                # A class spelled in a different case is the SAME class: a
                # value that raised `TypeError` did raise the `typeerror` a
                # clause names, so it is not a counter-example to it.
                cex.extend(l for l, c in nonpath_raised.items()
                           if c.lower() != cls.lower())
            if not cex:
                continue          # the measurement found no counter-example
            return ('C3: the docstring still carries the over-stated trigger %r, '
                    'and the measurement found %d non-path value(s) that do NOT '
                    'raise %s (%s)'
                    % (clause[:180], len(cex), cls,
                       ', '.join(cex[:4])), clause[:180])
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


# --------------------------------------------------------------------------
# C8 -- the enumeration's WORDING, against the PROVENANCE of each name.
#
# Naming an origin is not enough: the enumeration has to call it the KIND
# of value the measurement finds.  A docstring that called `repo` an "argv
# string" would satisfy a naming check and be wrong, because `main()` binds
# `repo = os.path.abspath(args.repo)`.  (Issue #10386's N-B.)
# --------------------------------------------------------------------------

# The KIND markers an item's wording may carry -- one per kind the probe
# measures.  The wording is READ OUT OF THE DOCSTRING (never a fixed list of
# names), and the wording that was read is compared with the MEASUREMENT.
PROVENANCE_MARKERS = (
    ('literal-in-this-file', re.compile(r'\bliteral\b', re.I)),
    ('module-constant', re.compile(r'\bmodule\s+constant\b', re.I)),
    ('argv-string', re.compile(r'\bargv\b', re.I)),
    ('git-output', re.compile(r'\brev-parse\b|\bsha\b', re.I)),
    ('path', re.compile(r'\bpaths?\b(?![\s-]*like)', re.I)),
)

IDENT_RE = re.compile(r'\b[A-Za-z_][A-Za-z0-9_]*\b')

# The value types the measurement treats as PATH-LIKE: a value of one of
# these kinds is a path, so it is not a counter-example to a claim about
# NON-path values.
PATH_TYPES = ('str', 'bytes', 'MyStr', 'MyBytes',
              'PathLikeStr', 'PathLikeBytes')


def _segments(text):
    """-> the comma-separated segments of `text` (brackets respected)."""
    depth = 0
    out = []
    start = 0
    for i, ch in enumerate(text):
        if ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        elif ch == ',' and depth == 0:
            out.append(text[start:i])
            start = i + 1
    out.append(text[start:])
    return out


def _groups(text):
    """-> [(start, end, inner)] the parenthesis groups at the top level."""
    out = []
    depth = 0
    start = None
    for i, ch in enumerate(text):
        if ch == '(':
            if depth == 0:
                start = i
            depth += 1
        elif ch == ')':
            depth -= 1
            if depth == 0 and start is not None:
                out.append((start, i, text[start + 1:i]))
                start = None
    return out


def enumeration_assignments(flat, names):
    """-> [(kind_phrase, [names])] the kind the enumeration gives each name.

    The ENUMERATION is read as a sequence of comma-separated ITEMS.  An item
    that carries a parenthesised group of names says of the names in that
    group that they are of the kind the item's LEADING WORDS name.  The
    group is read in the CLAUSE it is in, so a name that is mentioned in an
    unrelated sentence cannot stand in for an enumeration that does not
    assign it a kind.
    """
    out = []
    for clause in CLAUSE_SPLIT_RE.split(flat):
        for seg in _segments(clause):
            prev = 0
            for (gs, ge, inner) in _groups(seg):
                phrase = seg[prev:gs].strip()
                prev = ge + 1
                ids = [i for i in IDENT_RE.findall(inner) if i in names]
                if ids:
                    out.append((phrase, ids))
    return out


def assigned_kinds(phrase):
    """-> the set of provenance kinds an item's wording names."""
    return {k for k, rx in PROVENANCE_MARKERS if rx.search(phrase)}


def check_c8(flat, provenance):
    """-> (failure_or_None, assignments).

    Every origin the enumeration gives a KIND to must be given the kind the
    MEASUREMENT finds: the wording is compared with the provenance, not with
    the mere presence of the name.
    """
    names = set(provenance)
    assigns = enumeration_assignments(flat, names)
    for phrase, ids in assigns:
        kinds = assigned_kinds(phrase)
        if not kinds:
            continue              # the item names no kind at all
        for n in ids:
            measured = set(provenance.get(n, ()))
            if measured and not measured <= kinds:
                return ('C8: the enumeration calls `%s` %r, but the '
                        'measurement shows it is %s'
                        % (n, phrase, ' and '.join(sorted(measured))), assigns)
        if all(n in provenance for n in ids):
            union = set()
            for n in ids:
                union |= set(provenance[n])
            if union and not kinds <= union:
                return ('C8: the enumeration calls %s %r, but the measurement '
                        'shows %s'
                        % (', '.join('`%s`' % n for n in ids), phrase,
                           ' and '.join(sorted(union))), assigns)
    return (None, assigns)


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

    nonpath_no_raise = [r['label'] for r in repo_rows
                        if r['kind'] == 'returned'
                        and r.get('valtype') not in PATH_TYPES]
    nonpath_raised = {r['label']: r['exc_type'] for r in repo_rows
                      if r['kind'] == 'raised'
                      and r.get('valtype') not in PATH_TYPES}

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
    f3, c3_detail = check_c3(flat, nonpath_no_raise, nonpath_raised)
    out.append('C3 over-stated trigger      : %s'
               % ('PRESENT' if f3 else 'absent'))
    out.append('C3 non-path values measured NOT to raise: %d %s'
               % (len(nonpath_no_raise), nonpath_no_raise[:6]))
    out.append('C3 non-path values measured to raise a class: %d'
               % len(nonpath_raised))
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

    # ---- C8: the enumeration has to call each origin the RIGHT KIND -----
    provenance, prov_detail = probe.origin_provenance(path)
    out.append('C8 measured provenance       : %s'
               % ', '.join('%s=%s' % (n, '+'.join(provenance[n]))
                           for n in sorted(provenance)))
    f8, assigns = check_c8(flat, provenance)
    out.append('C8 enumeration assignments   : %s'
               % ('; '.join('`%s` -> %r' % (','.join(ids), phrase)
                             for phrase, ids in assigns) or 'NONE'))
    if f8:
        failures.append(f8)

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

# --------------------------------------------------------------------------
# The SEPARATOR DIMENSION, and the mutant directions that pin it.
#
# A claim boundary between the instance and the over-stated phrase is what
# makes the phrase a SEPARATE claim, and every spelling that counts as one
# is a DEFECT CLASS of its own: a category claim joined by "or" is the same
# defect as one joined by "and".  The spellings are the coordinating
# conjunctions, the subordinators, the comma, and the two CLAUSE TERMINATORS
# (the period and the semicolon), which end a clause and so put the phrase
# in a clause of its own.
#
# This list is a CONTRACT, and NOT a copy derived from the four sources
# above.  It is the list the mutant control exercises, one direction per
# spelling, and it is spelled out HERE on purpose: a list DERIVED from the
# sources would shrink with them, so a narrowing that dropped a spelling
# would drop its direction too and the narrowing would be invisible -- the
# defect issue #10419 records (MEASURED: in the BASE, 16 of the 18 spellings
# this contract then listed could be dropped with every row of the control
# staying green).  Spelled out, the direction for a dropped spelling
# SURVIVES the narrowing, the shape it carries stops being rejected, and the
# control reports it.
#
# The row in scripts/gate/tests/test_review_base_leg_claims.py compares this
# contract with the FOUR sources in BOTH directions -- the two word lists,
# the comma pattern and the clause terminators -- so a spelling in one and
# not in the other is a red row.  It also reads the instrument's boundary
# PATHS out of the module's own AST, so a boundary path of the two shapes the
# walk reads (a `_separators(gap, NAME)` call, a `NAME.split(...)` call)
# added without a contract entry is a red row too.  The twenty spellings the
# four named sources carry are CHECKED against this contract; the
# instrument's own set is AT LEAST those twenty (a `.finditer` helper or a
# function-local compiled pattern is not read by the walk).
# --------------------------------------------------------------------------

SEPARATOR_SPELLINGS = (
    # the COORDINATING conjunctions
    'and', 'or', 'nor', 'but', 'so', 'yet', 'plus',
    # the SUBORDINATORS
    'while', 'because', 'since', 'although', 'though', 'whereas',
    'if', 'unless', 'when', 'whenever',
    # the COMMA
    ',',
    # the CLAUSE TERMINATORS -- the period and the semicolon
    '.', ';',
)

# The mutant directions that ALREADY existed for a separator spelling, with
# the names and the defect descriptions they carry.  The generated set REUSES
# them rather than adding a second direction for the same spelling, so that
# nothing which names them changes.
SEPARATOR_EXISTING_DIRECTIONS = {
    'and': ('N1_conjoined_category_claim',
            'a claim that JOINS an instance and a separate CATEGORY claim '
            'with "and" (issue #10386 N-A)'),
    'while': ('N3_subordinator_joined_category_claim',
              'a claim that JOINS an instance and a separate CATEGORY claim '
              'with a SUBORDINATOR (issue #10398)'),
}

# The direction names of the spellings that are not WORDS -- the comma and
# the two clause terminators -- so that a direction name never has to be
# spelled out of the spelling itself.
SEPARATOR_FIXED_DIRECTION_NAMES = {
    ',': 'S_comma',
    '.': 'S_period',
    ';': 'S_semicolon',
}


def separator_shape(spelling):
    """-> the docstring text a claim JOINED by `spelling` takes.

    The shape is a CATEGORY claim: the instance (`repo=None`) comes first and
    the over-stated phrase ("a `repo` that is not a path") second, with the
    spelling BETWEEN them.  A spelling that counts as a claim boundary
    separates the two, so the instance does not govern the phrase and the
    claim is over-stated.

    A CLAUSE TERMINATOR ends the clause the instance is in, so the shape
    reads the same way: the instance and the phrase are then in DIFFERENT
    clauses, and the phrase is a claim of its own.
    """
    if spelling == ',':
        return ("    `repo=None`, a `repo` that is not a path, raises\n"
                "    TypeError.  The count is a FLOOR, not a closed set, "
                "because the\n")
    return ("    `repo=None` raised TypeError %s a `repo` that is not a path "
            "raises\n    TypeError.  The count is a FLOOR, not a closed set, "
            "because the\n" % spelling)


def separator_direction_names():
    """-> {spelling: mutant direction name} the direction that exercises it.

    The names are keyed by the CONTRACT list, not by the sources, so a
    spelling that is dropped from a source keeps its name -- and keeps its
    direction, which the control then reports as not-rejected.
    """
    out = {}
    for spelling in SEPARATOR_SPELLINGS:
        if spelling in SEPARATOR_EXISTING_DIRECTIONS:
            out[spelling] = SEPARATOR_EXISTING_DIRECTIONS[spelling][0]
        elif spelling in SEPARATOR_FIXED_DIRECTION_NAMES:
            out[spelling] = SEPARATOR_FIXED_DIRECTION_NAMES[spelling]
        else:
            out[spelling] = 'S_%s' % spelling
    return out


def _separator_directions():
    """-> the mutant directions for the separator spellings.

    One direction per spelling: the shape that the spelling joins must be
    REJECTED, so a narrowing that stops the spelling from counting as a
    claim boundary makes THAT direction un-rejected, which is what the
    control reports.  (Issue #10419: the separator dimension was unpinned.)
    """
    out = []
    for spelling in SEPARATOR_SPELLINGS:
        if spelling in SEPARATOR_EXISTING_DIRECTIONS:
            continue               # N1 / N3 already exercise this spelling
        if spelling == ',':
            defect = ('a category claim SEPARATED from the instance by a '
                      'top-level COMMA')
        elif spelling in CLAUSE_TERMINATORS:
            defect = ('a category claim in a CLAUSE of its own, separated '
                      'from the instance by the CLAUSE TERMINATOR %r'
                      % (spelling,))
        else:
            defect = ('a category claim JOINED with the SEPARATOR %r'
                      % (spelling,))
        out.append((separator_direction_names()[spelling],
                    INSTANCE_CLAUSE,
                    separator_shape(spelling),
                    defect))
    return out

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
    ('N1_conjoined_category_claim',
     "    `git(dir, 123)` - an ARGUMENT that is not path-like - raised TypeError out\n"
     "    of `subprocess.run`.  The count is a FLOOR, not a closed set, because the\n",
     "    `repo=None` raised TypeError and a `repo` that is not a path raises\n"
     "    TypeError.  The count is a FLOOR, not a closed set, because the\n",
     'a claim that JOINS an instance and a separate CATEGORY claim with "and"'
     ' (issue #10386 N-A)'),
    ('N2_wrong_origin_kind',
     "    (`base_ref`, `base`), or a path (`repo`, `td`, `sub`).\n",
     "    (`base_ref`, `base`), or a path (`td`, `sub`), or an argv string (`repo`).\n",
     'an enumeration that calls a PATH an "argv string" (issue #10386 N-B)'),
    ('N3_subordinator_joined_category_claim',
     "    `git(dir, 123)` - an ARGUMENT that is not path-like - raised TypeError out\n"
     "    of `subprocess.run`.  The count is a FLOOR, not a closed set, because the\n",
     "    `repo=None` raised TypeError while a `repo` that is not a path raises\n"
     "    TypeError.  The count is a FLOOR, not a closed set, because the\n",
     'a claim that JOINS an instance and a separate CATEGORY claim with a '
     'SUBORDINATOR (issue #10398)'),
    ('M8_overstated_trigger_value_error',
     '    a value that raised it here: `repo=None` raised TypeError from\n'
     '    `os.path.isdir`;',
     '    a value that raised it here: a `repo` that is not a path raises\n'
     '    ValueError from `os.path.isdir`;',
     'the over-stated trigger about ANOTHER exception class (issue #10403)'),
    ('M9_overstated_trigger_os_error',
     '    a value that raised it here: `repo=None` raised TypeError from\n'
     '    `os.path.isdir`;',
     '    a value that raised it here: a `repo` that is not a path raises\n'
     '    OSError from `os.path.isdir`;',
     'the over-stated trigger about a class the measurement never produced '
     '(issue #10403)'),
    ('N4_subordinate_value_error_claim',
     "    `git(dir, 123)` - an ARGUMENT that is not path-like - raised TypeError out\n"
     "    of `subprocess.run`.  The count is a FLOOR, not a closed set, because the\n",
     "    `repo=None` raised TypeError while a `repo` that is not a path raises\n"
     "    ValueError.  The count is a FLOOR, not a closed set, because the\n",
     'a SUBORDINATOR-joined category claim about ANOTHER exception class '
     '(issue #10403)'),
    ('M10_overstated_trigger_capital_verb',
     '    a value that raised it here: `repo=None` raised TypeError from\n'
     '    `os.path.isdir`;',
     '    a value that raised it here: a `repo` that is not a path Raises\n'
     '    TypeError from `os.path.isdir`;',
     'the over-stated trigger with the raising verb CAPITALISED -- the base '
     'policed it (issue #10403)'),
    ('M11_overstated_trigger_lowercase_class',
     '    a value that raised it here: `repo=None` raised TypeError from\n'
     '    `os.path.isdir`;',
     '    a value that raised it here: a `repo` that is not a path raises\n'
     '    typeerror from `os.path.isdir`;',
     'the over-stated trigger with the class spelled in another CASE -- the '
     'base policed it (issue #10403)'),
    ('M12_overstated_trigger_upper_class',
     '    a value that raised it here: `repo=None` raised TypeError from\n'
     '    `os.path.isdir`;',
     '    a value that raised it here: a `repo` that is not a path raises\n'
     '    TYPEERROR from `os.path.isdir`;',
     'the over-stated trigger with the class spelled in another CASE -- the '
     'base policed it (issue #10403)'),
]

# The SEPARATOR directions come last: one per spelling the instrument
# recognises as a claim boundary, so that a narrowing of that set is a
# direction the control reports (issue #10419).
MUTANTS = MUTANTS + _separator_directions()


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
