"""Tests for scripts/check_review_base_leg_claims.py (issues #10384, #10386,
#10398, #10403).

`scripts/review_base_leg.py`'s `git()` docstring makes claims that no test
row can check -- a prose change cannot turn a test row red -- so the claims
are checked by a SEMANTIC checker that MEASURES what the docstring talks
about and compares the measurement with the text.  These rows are that
checker's own control: they prove the checker is not vacuous.

What is asserted here:

  * the SHIPPED docstring satisfies every claim the checker makes;
  * the DISCRIMINATING PAIR of issue #10384's N-2 is rejected: the category
    phrasing that KEEPS the word "path-like" (`B1`) and the one that does not
    (`B2`) are BOTH rejected.  A fix that only caught `B1` would leave the
    instrument blind in the same way; a fix that broke `B2` would be a
    regression;
  * the SCOPE injection of issue #10384's N-3 is reported: with `td` rebound
    to a non-`str`, the checker reports the affected argument positions as
    UNPROVEN instead of passing the file;
  * the CONJUNCTION residual of issue #10386's N-A is rejected: a clause
    that joins an instance and a SEPARATE category claim with "and" is two
    claims, and the category one is caught;
  * the PROVENANCE residual of issue #10386's N-B is rejected: an
    enumeration that calls a path an "argv string" is a wrong claim, and a
    naming check cannot see it;
  * the SUBORDINATOR residual of issue #10398 is rejected: a clause that
    joins an instance and a SEPARATE category claim with "while" is two
    claims, and the category one is caught;
  * and the DISCRIMINATING PAIR of issue #10398 -- the subordinator-joined
    category claim is REJECTED while an ordinary subordinate clause that is
    NOT a separate claim is KEPT -- moves in OPPOSITE directions, which is
    the false-alarm guard: a rule that treated every subordinator as a
    claim boundary would reject the ordinary subordinate clause;
  * the COLON restatement is KEPT: a colon inside the dependent clause
    introduces a RESTATEMENT of the same instance-scoped claim, so its
    raising verb is not the dependent clause's own;
  * the BRACKET pair moves in OPPOSITE directions too: a raising verb
    INSIDE a bracket is NOT counted, which keeps the parenthetical
    restatement, while a raising verb OUTSIDE the bracket is the dependent
    clause's own claim and the category claim is still CAUGHT -- a fix that
    bounded the dependent clause at the opening bracket instead would keep the
    first and lose the second.  The cost of counting only depth-0 verbs is
    that a category claim whose ONLY raising verb is inside a bracket is lost;
    that residual is enumerated in `_dependent_clause`'s docstring and pinned
    by the row below, not asserted as a sentence;
  * the CATEGORY claim of issue #10403 is rejected whatever EXCEPTION CLASS it
    names -- `ValueError`, a class the measurement never produced
    (`OSError`), and the subordinator-joined shape of the same claim -- and
    the claim is rejected in every CASE the base policed it in: the raising
    verb capitalised, and the class spelled in another case.  A
    generalisation of the base's gate must not narrow what the base covered,
    and these rows are what says so;
  * EVERY mutant direction the checker knows is rejected -- a checker that
    would have passed a defect is not a checker.

The checker is run with `PYTHONDONTWRITEBYTECODE=1` and sets
`sys.dont_write_bytecode` before it loads anything, so no `__pycache__`
entry is written beside the scripts.
"""

import importlib.util
import itertools
import os
import re
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = os.path.dirname(os.path.dirname(HERE))
CHECKER = os.path.join(SCRIPTS, 'check_review_base_leg_claims.py')
TARGET = os.path.join(SCRIPTS, 'review_base_leg.py')

# ---------------------------------------------------------------------------
# The RESIDUAL-FAMILY measurement (issue #10409).
#
# `_dependent_clause`'s docstring ENUMERATES the exception families the
# subordinator rule leaves, as `(N) LABEL` items.  A prose change cannot turn a
# test row red, so the row below MEASURES the families and COMPARES the count
# and the names with that text.  It is the control for the defect class that
# rejected this fix-forward twice: a blanket claim that does not name its
# exception.
# ---------------------------------------------------------------------------

# The PRE-AMENDMENT rule, DERIVED from the shipped module's own primitives.
# Nothing here re-implements the shipped bound set and nothing matches source
# TEXT: a row that failed because a mutation changed a line of source would be
# an artefact, not a control (measured -- an earlier text-patching version of
# this row "pinned" two claims it did not actually discriminate, and an earlier
# re-implementing version pinned a third).
def dep_without_colon_bound(dep_fn, mod, clause, start):
    """The dependent clause `dep_fn` returns, with top-level COLONS removed.

    The colon is replaced by a space, which is not a bound and does not occur
    in any pattern the search reads, so this is the shipped rule with exactly
    one thing removed -- whatever else the shipped bound set contains.
    `dep_fn` is passed in explicitly so a variant that has already replaced
    `mod._dependent_clause` cannot recurse into itself.
    """
    depth = mod._depth_at(clause)
    chars = list(clause)
    for i in range(start, len(clause)):
        if depth[i] == 0 and clause[i] == ':':
            chars[i] = ' '
    return dep_fn(''.join(chars), start)


def shipped_verb_re(mod):
    """-> the shipped module's raising-verb pattern, whatever it is named.

    The derivation must use the SHIPPED rule's own pattern, or it is not
    "the shipped rule minus the bracket-aware search": the shipped rule
    reads the exception class out of the clause (issue #10403), and the
    pattern that does that is named differently from the one that matched a
    fixed class.
    """
    for name in ('RAISES_EXC_RE', 'RAISES_TYPEERROR_RE'):
        rx = getattr(mod, name, None)
        if rx is not None:
            return rx
    raise ValueError('the shipped module has no raising-verb pattern')


def subordinate_claim_any_depth(mod, dep_fn, gap, gap_start, clause):
    """The subordinator rule with the bracket-aware verb search removed."""
    subs = mod._separators(gap, mod.SUBORDINATOR_RE)
    if not subs:
        return False
    dep = dep_fn(clause, gap_start + subs[-1].end())
    return shipped_verb_re(mod).search(dep) is not None


# Probes whose dependent clause carries a TOP-LEVEL COLON.  On these the
# shipped rule must stop at the colon and the colon-free derivation must run
# past it, or the derivation is not "the shipped rule minus the colon" and the
# family classification below would measure the wrong thing.
_FAITHFULNESS_WITH_COLON = (
    '`git(dir, 123)` raised TypeError while it is not path-like: it raised '
    'TypeError',
    '`repo=None` raised TypeError while a `repo` that is not a path: it '
    'raises TypeError',
)

# What each measured family must be NAMED by, inside the enumeration item that
# covers it.  A family with no marker in any item is an UNNAMED exception.
_FAMILY_MARKERS = {
    'colon': re.compile(r'\bcolon\b', re.I),
    'bracketed-verb': re.compile(r'bracket', re.I),
}

# One `(N) LABEL` item per line; an item's text runs to the next item.
_ENUM_ITEM_RE = re.compile(r'^\s*\((\d+)\)\s+\S', re.M)

# The generated residual set: every shape is a CATEGORY claim (the over-stated
# phrase is about ``a `repo` ``, a class), so the ground truth is "must be
# rejected" for all of them.  The decorations cover BOTH residual families and
# several that produce NEITHER, so a family that stops being produced shows up
# as a coverage failure instead of silently vanishing from the count.
_RESIDUAL_INSTANCES = ('`git(dir, 123)`', '`repo=None`', '`base=42`')
_RESIDUAL_BAD_TEMPLATES = (
    # -- neither family: the verb is at depth 0 with no colon -------------
    '{I} raised TypeError{S}a `repo` that is not a path raises TypeError',
    '{I} raised TypeError{S}a `repo` (that is not a path) raises TypeError',
    '{I} raised TypeError{S}a `repo` that is not a path - it raises TypeError',
    '{I} raised TypeError{S}a `repo` that is not a path and it raises '
    'TypeError',
    # -- the COLON family ------------------------------------------------
    '{I} raised TypeError{S}a `repo` that is not a path: it raises TypeError',
    # -- the BRACKETED-VERB family ---------------------------------------
    '{I} raised TypeError{S}a `repo` that is not a path (raises TypeError)',
    '{I} raised TypeError{S}a `repo` that is not a path [raises TypeError]',
    '{I} raised TypeError{S}a `repo` that is not a path {{raises TypeError}}',
    '{I} raised TypeError{S}(a `repo` that is not a path raises TypeError)',
    '{I} raised TypeError{S}[a `repo` that is not a path raises TypeError]',
    '{I} raised TypeError{S}{{a `repo` that is not a path raises TypeError}}',
    '{I} raised TypeError{S}a `repo` (that is not a path and raises '
    'TypeError)',
    '{I} raised TypeError{S}(a `repo` that is not a path: it raises '
    'TypeError)',
    # -- a COMPOUND needing both ------------------------------------------
    '{I} raised TypeError{S}a `repo` that is not a path: (it raises '
    'TypeError)',
)


def enumeration_items(doc):
    """-> [(n, text)] the `(N) LABEL -- body` items a docstring enumerates."""
    doc = doc or ''
    marks = list(_ENUM_ITEM_RE.finditer(doc))
    out = []
    for i, m in enumerate(marks):
        end = marks[i + 1].start() if i + 1 < len(marks) else len(doc)
        out.append((int(m.group(1)), doc[m.start():end]))
    return out


def load_checker():
    """Load the checker BY PATH, so no __pycache__ entry can shadow it."""
    spec = importlib.util.spec_from_file_location('rbl_claims', CHECKER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def run_checker(*args):
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE='1')
    return subprocess.run([sys.executable, CHECKER] + list(args),
                          capture_output=True, text=True, env=env)


def mutant_source(checker, name, source):
    """-> the file's text with the named mutant applied, or None."""
    for mname, old, new, _defect in checker.MUTANTS:
        if mname == name:
            if old not in source:
                return None
            return source.replace(old, new, 1)
    return None


# The directions issue #10403 adds, spelled out HERE as well as in the
# checker's own MUTANTS list.  The row that uses them must fail on the
# PRE-FIX checker for the RIGHT reason -- "the checker did not reject the
# mutant" -- and not for the accidental reason "the checker does not know
# this mutant", so the row builds the mutant itself.
_TRIGGER_CLAUSE = ('    a value that raised it here: `repo=None` raised '
                   'TypeError from\n    `os.path.isdir`;')
_INSTANCE_CLAUSE = ("    `git(dir, 123)` - an ARGUMENT that is not path-like - "
                    "raised TypeError out\n    of `subprocess.run`.  The count "
                    "is a FLOOR, not a closed set, because the\n")

EXTRA_MUTANTS = {
    'M8_overstated_trigger_value_error': (
        _TRIGGER_CLAUSE,
        '    a value that raised it here: a `repo` that is not a path raises\n'
        '    ValueError from `os.path.isdir`;'),
    'M9_overstated_trigger_os_error': (
        _TRIGGER_CLAUSE,
        '    a value that raised it here: a `repo` that is not a path raises\n'
        '    OSError from `os.path.isdir`;'),
    'N4_subordinate_value_error_claim': (
        _INSTANCE_CLAUSE,
        "    `repo=None` raised TypeError while a `repo` that is not a path "
        "raises\n    ValueError.  The count is a FLOOR, not a closed set, "
        "because the\n"),
    'M10_overstated_trigger_capital_verb': (
        _TRIGGER_CLAUSE,
        '    a value that raised it here: a `repo` that is not a path Raises\n'
        '    TypeError from `os.path.isdir`;'),
    'M11_overstated_trigger_lowercase_class': (
        _TRIGGER_CLAUSE,
        '    a value that raised it here: a `repo` that is not a path raises\n'
        '    typeerror from `os.path.isdir`;'),
    'M12_overstated_trigger_upper_class': (
        _TRIGGER_CLAUSE,
        '    a value that raised it here: a `repo` that is not a path raises\n'
        '    TYPEERROR from `os.path.isdir`;'),
}


def extra_mutant_source(name, source):
    """-> the file's text with the named mutant applied, or None."""
    pair = EXTRA_MUTANTS.get(name)
    if pair is None:
        return None
    old, new = pair
    if old not in source:
        return None
    return source.replace(old, new, 1)


# The counter-example COUNT the C3 message reports.
_C3_COUNT_RE = re.compile(r'the measurement found (\d+) non-path value\(s\)')


def cex_count(message):
    """-> the number of counter-examples the C3 message reports."""
    m = _C3_COUNT_RE.search(message)
    return int(m.group(1)) if m is not None else -1


class SemanticClaimChecker(unittest.TestCase):

    def setUp(self):
        self.checker = load_checker()
        self.probe = self.checker.load_probe()
        with open(TARGET) as fh:
            self.source = fh.read()

    def failures_for(self, name):
        """-> the failures the checker reports for the named mutant."""
        mutant = mutant_source(self.checker, name, self.source)
        if mutant is None:
            mutant = extra_mutant_source(name, self.source)
        self.assertIsNotNone(mutant, 'the mutant %s is not in the file' % name)
        with tempfile.TemporaryDirectory(prefix='rbl-test-') as td:
            path = os.path.join(td, 'mutant.py')
            with open(path, 'w') as f:
                f.write(mutant)
            failures, _report = self.checker.run_checks(path, self.probe)
        return failures

    def test_the_shipped_docstring_satisfies_every_claim(self):
        p = run_checker(TARGET)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn('RESULT: PASS', p.stdout)

    def test_the_category_phrasing_that_keeps_path_like_is_rejected(self):
        for name in ('B1_category_path_like', 'B2_category_not_a_path'):
            failures = self.failures_for(name)
            self.assertTrue(failures, '%s was NOT rejected' % name)
            self.assertTrue(any(f.startswith('C3') for f in failures),
                            '%s was not rejected by C3: %r' % (name, failures))

    def test_the_scope_injection_is_reported_unproven(self):
        failures = self.failures_for('R1_scope_injection')
        self.assertTrue(failures, 'the scope injection was NOT reported')
        self.assertTrue(any(f.startswith('C6') for f in failures),
                        'the scope injection was not reported by C6: %r'
                        % (failures,))

    def test_the_conjoined_category_claim_is_rejected(self):
        """Issue #10386's N-A: "and" joins TWO claims.

        "`repo=None` raised TypeError and a `repo` that is not a path raises
        TypeError" names an instance and then makes a SEPARATE category
        claim.  The instance governs the first half only.
        """
        failures = self.failures_for('N1_conjoined_category_claim')
        self.assertTrue(failures, 'the conjoined category claim was NOT '
                                     'rejected')
        self.assertTrue(any(f.startswith('C3') for f in failures),
                        'the conjoined category claim was not rejected by '
                        'C3: %r' % (failures,))

    def test_the_instance_scoped_phrase_of_the_shipped_docstring_is_kept(self):
        """The GREEN positive case of the trigger check.

        The shipped docstring's only over-stated phrase is governed by a
        concrete measured call, so the conjunction rule must leave it
        alone: a rule that rejected the shipped prose would be a false
        alarm, not a check.
        """
        mod, repo_rows, _arg_rows = self.probe.measure(TARGET)
        flat = ' '.join((mod.git.__doc__ or '').split())
        nonpath = [r['label'] for r in repo_rows
                   if r['kind'] == 'returned'
                   and r.get('valtype') not in self.checker.PATH_TYPES]
        failure, _detail = self.checker.check_c3(flat, nonpath)
        self.assertIsNone(failure,
                          'the shipped instance-scoped phrase was rejected: '
                          '%r' % (failure,))

    def test_the_wrong_origin_kind_is_rejected(self):
        """Issue #10386's N-B: the wording, against the PROVENANCE.

        `repo` is bound to a PATH (`repo = os.path.abspath(args.repo)`), so
        an enumeration that calls it an "argv string" is a wrong claim --
        and the naming check (C7) cannot see it.
        """
        failures = self.failures_for('N2_wrong_origin_kind')
        self.assertTrue(failures, 'the wrong origin kind was NOT rejected')
        self.assertTrue(any(f.startswith('C8') for f in failures),
                        'the wrong origin kind was not rejected by C8: %r'
                        % (failures,))

    def test_the_subordinator_joined_category_claim_is_rejected(self):
        """Issue #10398: a SUBORDINATOR joins TWO claims as well.

        "`repo=None` raised TypeError while a `repo` that is not a path
        raises TypeError" names an instance and then makes a SEPARATE
        category claim.  The instance governs the first half only, so the
        second half is an over-stated trigger.
        """
        failures = self.failures_for('N3_subordinator_joined_category_claim')
        self.assertTrue(failures, 'the subordinator-joined category claim was '
                                     'NOT rejected')
        self.assertTrue(any(f.startswith('C3') for f in failures),
                        'the subordinator-joined category claim was not '
                        'rejected by C3: %r' % (failures,))

    def test_the_category_claim_that_names_another_class_is_rejected(self):
        """Issue #10403: the trigger check was BLIND to every class but TypeError.

        "a `repo` that is not a path raises ValueError" is the SAME category
        claim as the TypeError one -- a claim about EVERY non-path `repo` --
        and the measurement falsifies it: 0 of the non-path `repo` values
        raised ValueError at all.  The check's gate was a fixed `TypeError`,
        so the claim was accepted.

        `M9` is the second direction of the same defect: a category claim
        about a class the measurement never produced (`OSError`) must be
        caught by C3 too, and not only by C5's phantom-class check -- C5
        exempts the class the summary promises NOT to raise, so C3 is the
        only check that can catch this one.
        """
        for name in ('M8_overstated_trigger_value_error',
                     'M9_overstated_trigger_os_error'):
            failures = self.failures_for(name)
            self.assertTrue(failures, '%s was NOT rejected' % name)
            self.assertTrue(any(f.startswith('C3') for f in failures),
                            '%s was not rejected by C3: %r' % (name, failures))

    def test_the_subordinate_claim_that_names_another_class_is_rejected(self):
        """Issue #10403, in the SUBORDINATOR shape.

        The subordinator rule asks whether the dependent clause carries a
        claim of its own, and it looked for a `TypeError` verb there: a
        dependent clause whose own claim named ValueError was read as a
        predicate about the instance the clause already names, so the
        category claim passed unchecked.
        """
        failures = self.failures_for('N4_subordinate_value_error_claim')
        self.assertTrue(failures, 'the subordinator-joined category claim '
                                     'about another class was NOT rejected')
        self.assertTrue(any(f.startswith('C3') for f in failures),
                        'the subordinator-joined category claim about another '
                        'class was not rejected by C3: %r' % (failures,))

    def test_the_c3_message_carries_the_class_the_phrase_names(self):
        """The class the PHRASE names must reach the message.

        The class has to reach the message too, or a reader cannot tell which
        class the claim was about.  The clause names TypeError FIRST and
        ValueError after the phrase, so the message must name the class of
        the PHRASE: the one the phrase raises.
        """
        clause = ('`repo=None` raised TypeError and a `repo` that is not a '
                  'path raises ValueError')
        failure, _detail = self.checker.check_c3(clause, ['a non-path'])
        self.assertIsNotNone(failure, 'the category claim was NOT rejected')
        self.assertIn('raise ValueError', failure,
                      'the message does not carry the class the phrase names: '
                      '%r' % (failure,))

    def test_the_category_claim_with_a_capitalised_verb_is_rejected(self):
        """The raising VERB is PROSE, and prose is matched case-insensitively.

        The base's own gate carried `re.I`, so it policed "Raises TypeError"
        as well as "raises TypeError".  A generalisation of that gate must
        not NARROW it, so the capitalised verb is the same claim and the
        checker must still reject it.  A sentence-initial "Raises TypeError"
        is the shape a docstring edit actually produces.
        """
        failures = self.failures_for('M10_overstated_trigger_capital_verb')
        self.assertTrue(failures, 'the category claim with a CAPITALISED '
                                     'raising verb was NOT rejected')
        self.assertTrue(any(f.startswith('C3') for f in failures),
                        'the category claim with a capitalised raising verb '
                        'was not rejected by C3: %r' % (failures,))

    def test_the_category_claim_with_a_differently_cased_class_is_rejected(self):
        """A class spelled in another CASE is the SAME class.

        The base's own gate carried `re.I`, so it policed "raises typeerror"
        and "raises TYPEERROR" as well as "raises TypeError".  A
        generalisation of that gate must not NARROW it, so both spellings
        are the same claim and the checker must still reject them.  Each
        spelling is pinned in its own subTest, so a short-circuit in the
        first one cannot hide the second.
        """
        for name in ('M11_overstated_trigger_lowercase_class',
                     'M12_overstated_trigger_upper_class'):
            with self.subTest(direction=name):
                failures = self.failures_for(name)
                self.assertTrue(failures, '%s was NOT rejected' % name)
                self.assertTrue(any(f.startswith('C3') for f in failures),
                                '%s was not rejected by C3: %r'
                                % (name, failures))

    def test_the_differently_cased_class_is_counted_as_the_same_class(self):
        """A class spelled in another CASE is the SAME class, in the COUNT.

        The claim about `typeerror` IS the claim about `TypeError`, so the
        counter-examples are the same set: the values that raised TypeError
        are not counter-examples to either of them.  The two claims must
        therefore report the SAME number of counter-examples -- a comparison
        that took the class as SPELLED would count the values that raised
        TypeError as counter-examples to the `typeerror` claim, and the
        message would say they did not raise it.
        """
        canonical = self.failures_for('M4_overstated_trigger')
        lowered = self.failures_for('M11_overstated_trigger_lowercase_class')
        self.assertTrue(canonical, 'the TypeError category claim was NOT '
                                   'rejected')
        self.assertTrue(lowered, 'the typeerror category claim was NOT '
                                  'rejected')
        self.assertEqual(cex_count(canonical[0]), cex_count(lowered[0]),
                         'the class spelled in another case was counted as a '
                         'DIFFERENT class: %r vs %r'
                         % (canonical[0], lowered[0]))

    def test_the_ordinary_subordinate_clause_is_kept(self):
        """The GREEN positive case of issue #10398 -- the FALSE-ALARM guard.

        "`git(dir, 123)` raised TypeError because it is not path-like" is
        ONE instance-scoped claim: the dependent clause is a predicate about
        the instance the clause already names, and it carries no claim of
        its own.  A rule that treated every subordinator as a claim
        boundary would reject it -- and that is why the subordinator rule
        asks whether the dependent clause carries its own TypeError claim.
        """
        for clause in ('`git(dir, 123)` raised TypeError because it is not '
                       'path-like',
                       '`git(dir, 123)` raised TypeError while it is not '
                       'path-like',
                       '`repo=None` raised TypeError since it is not a path'):
            failure, _detail = self.checker.check_c3(clause, ['a non-path'])
            self.assertIsNone(failure,
                              'the ordinary subordinate clause %r was '
                              'rejected: %r' % (clause, failure))

    def test_the_colon_restatement_in_a_dependent_clause_is_kept(self):
        """The GREEN positive case of the COLON bound -- a FALSE-ALARM guard.

        "`git(dir, 123)` raised TypeError while it is not path-like: it
        raised TypeError" is ONE instance-scoped claim said twice: a colon
        introduces a RESTATEMENT of the claim the clause already makes, not a
        second claim.  A rule that read the restatement's verb as the
        dependent clause's own would report an over-stated trigger on prose
        that is correct -- the false alarm the colon bound exists to remove.
        """
        clause = ('`git(dir, 123)` raised TypeError while it is not '
                  'path-like: it raised TypeError')
        failure, _detail = self.checker.check_c3(clause, ['a non-path'])
        self.assertIsNone(failure,
                          'the colon restatement %r was rejected: %r'
                          % (clause, failure))

    def test_the_bracketed_restatement_is_kept_and_the_bracketed_claim_is_not(
            self):
        """The bracket-aware raising-verb search, in BOTH directions.

        A raising verb OUTSIDE the bracket is the dependent clause's own
        claim, so "`repo=None` raised TypeError while a `repo` (that is not a
        path) raises TypeError" is TWO claims and the category one must still
        be CAUGHT.  A raising verb INSIDE a bracket is NOT counted, which
        keeps "`git(dir, 123)` raised TypeError while it is not path-like (it
        raised TypeError)" -- ONE instance-scoped claim said twice -- and it
        must be KEPT.  A fix that bounded the dependent clause at the opening
        bracket instead of making the search bracket-aware would keep the
        first and lose the second, which is why this row asserts both ends.

        A bracketed verb is USUALLY a parenthetical restatement but NOT
        ALWAYS: a category claim whose ONLY raising verb is inside a bracket
        is lost by the same rule.  That residual is NOT asserted here -- a row
        for it would be green on the base and on the tip, so it pins nothing;
        it is filed as #10409 and enumerated in `_dependent_clause`'s
        docstring, and `test_the_exception_enumeration_matches_the_measured_
        residual_families` measures it against that text.
        """
        kept = ('`git(dir, 123)` raised TypeError while it is not path-like '
                '(it raised TypeError)')
        failure, _detail = self.checker.check_c3(kept, ['a non-path'])
        self.assertIsNone(failure,
                          'the bracketed restatement %r was rejected: %r'
                          % (kept, failure))
        for caught in ('`repo=None` raised TypeError while a `repo` (that is '
                       'not a path) raises TypeError',
                       '`repo=None` raised TypeError while a `repo` [that is '
                       'not a path] raises TypeError'):
            failure, _detail = self.checker.check_c3(caught, ['a non-path'])
            self.assertIsNotNone(failure,
                                 'the bracketed category claim %r was NOT '
                                 'rejected' % (caught,))

    def _variant(self, revert_colon, revert_depth):
        """-> an INDEPENDENT checker module with one or both rules reverted.

        A fresh module object is loaded and its `_dependent_clause` and/or
        `_subordinate_claim` REPLACED, so `check_c3` -- which resolves them as
        module globals -- runs the reverted rule.  Nothing is written and no
        shipped source text is matched.
        """
        mod = load_checker()
        orig_dep = mod._dependent_clause
        dep = orig_dep
        if revert_colon:
            dep = (lambda clause, start, _m=mod, _o=orig_dep:
                   dep_without_colon_bound(_o, _m, clause, start))
            mod._dependent_clause = dep
        if revert_depth:
            mod._subordinate_claim = (
                lambda gap, gap_start, clause, _m=mod, _d=dep:
                subordinate_claim_any_depth(_m, _d, gap, gap_start, clause))
        return mod

    def _check_reconstruction_is_faithful(self):
        """The derivation is the shipped rule MINUS the colon -- and no more.

        Behavioural: it calls the shipped function, so it fails only when the
        shipped rule really changed.
        """
        mod = self.checker
        for clause in _FAITHFULNESS_WITH_COLON:
            subs = mod._separators(clause, mod.SUBORDINATOR_RE)
            self.assertTrue(subs, 'no subordinator in the faithfulness probe '
                                  '%r' % (clause,))
            start = subs[-1].end()
            shipped = mod._dependent_clause(clause, start)
            derived = dep_without_colon_bound(mod._dependent_clause, mod,
                                              clause, start)
            self.assertTrue(
                derived.startswith(shipped) and len(derived) > len(shipped),
                'the shipped `_dependent_clause` does not stop at the '
                'top-level colon in %r (shipped=%r derived=%r), so the '
                'colon-free derivation is not the shipped rule minus the '
                'colon and the family classification below would measure the '
                'wrong thing' % (clause, shipped, derived))

    def _measured_residual_families(self):
        """-> (families, residual_count) measured over the generated set.

        A RESIDUAL shape is a category claim the pre-amendment rule rejects and
        the shipped rule accepts.  Its family set is the set of SINGLE reverts
        that restore the rejection; a shape that needs BOTH is a compound of
        the two named families, because the doubly-reverted module IS the
        pre-amendment rule.
        """
        shipped = self.checker
        nocolon = self._variant(True, False)
        anydepth = self._variant(False, True)
        both = self._variant(True, True)
        npath = ['a non-path']
        families = set()
        residual = 0
        for tmpl, conn, inst in itertools.product(
                _RESIDUAL_BAD_TEMPLATES, shipped.SUBORDINATOR_WORDS,
                _RESIDUAL_INSTANCES):
            text = tmpl.format(I=inst, S=' %s ' % conn)
            if both.check_c3(text, npath)[0] is None:
                continue                      # not caught before the amend
            if shipped.check_c3(text, npath)[0] is not None:
                continue                      # still caught: not a residual
            residual += 1
            found = set()
            if nocolon.check_c3(text, npath)[0] is not None:
                found.add('colon')
            if anydepth.check_c3(text, npath)[0] is not None:
                found.add('bracketed-verb')
            families |= found or {'colon', 'bracketed-verb'}
        return families, residual

    def test_the_exception_enumeration_matches_the_measured_residual_families(
            self):
        """The DISCLOSURE control: the enumeration, against the MEASUREMENT.

        `_dependent_clause`'s docstring enumerates the exception families the
        subordinator rule leaves.  This row MEASURES those families on a
        generated set that contains BOTH of them, and fails when the text
        enumerates a different NUMBER of families, or names a family the
        measurement does not produce, or leaves a measured family UNNAMED.

        It is the control for the defect that rejected this fix-forward
        twice: the tracked docstring said "THE EXCEPTION THIS LEAVES" and
        named one family when the measurement produces two, and
        `_subordinate_claim`'s docstring asserted the blanket "a raising verb
        INSIDE a bracket is a parenthetical restatement", which is false for
        the bracketed-verb family.

        ⚠ The family CLASSIFICATION is total by construction -- the reference
        IS the shipped checker with the two named amendments reverted, so a
        residual shape is by definition explained by one or both of them.  This
        row therefore pins the DISCLOSURE (the count and the names), not the
        absence of a third family; that is a separate measurement.
        """
        self._check_reconstruction_is_faithful()
        families, residual = self._measured_residual_families()

        # Coverage: a count is only as good as the set it was measured on.
        # The set must actually PRODUCE both families, or the comparison below
        # would be vacuous.
        self.assertGreater(
            residual, 0,
            'the generated set produced NO residual at all, so the '
            'enumeration cannot be compared with a measurement')
        self.assertEqual(
            families, {'colon', 'bracketed-verb'},
            'the residual families measured on the generated set are %r, not '
            'the two the enumeration is expected to name; either the rule '
            'changed or the set lost coverage of a family'
            % (sorted(families),))

        # The enumeration, parsed out of the TRACKED docstring.
        dep_doc = self.checker._dependent_clause.__doc__ or ''
        items = enumeration_items(dep_doc)
        self.assertEqual(
            [n for n, _t in items], list(range(1, len(items) + 1)),
            'the exception enumeration in `_dependent_clause` is not a '
            'contiguous `(1) .. (N)` list: %r'
            % ([n for n, _t in items],))
        self.assertEqual(
            len(items), len(families),
            'the docstring enumerates %d exception family/families, but the '
            'measurement produces %d (%s) -- an UNDER-COUNTED exception is '
            'the defect this row exists to catch'
            % (len(items), len(families), ', '.join(sorted(families))))

        for fam in sorted(families):
            marker = _FAMILY_MARKERS.get(fam)
            self.assertIsNotNone(
                marker, 'the row has no name marker for the measured residual '
                        'family %r' % (fam,))
            self.assertTrue(
                any(marker.search(text) for _n, text in items),
                'the measured residual family %r is named by NO item of the '
                'enumeration in `_dependent_clause`: %r' % (fam, dep_doc))

        # And the blanket in `_subordinate_claim` must name its exception too.
        sub_doc = self.checker._subordinate_claim.__doc__ or ''
        self.assertTrue(
            _FAMILY_MARKERS['bracketed-verb'].search(sub_doc),
            '`_subordinate_claim` does not mention the bracketed-verb '
            'residual at all: %r' % (sub_doc,))
        self.assertIn(
            '#10409', sub_doc,
            '`_subordinate_claim` does not point the reader at the issue that '
            'files the bracketed-verb residual: %r' % (sub_doc,))

    def test_the_shipped_enumeration_matches_the_measured_provenance(self):
        """The GREEN positive case of the provenance check.

        Every origin the shipped enumeration gives a kind to must be given
        the kind the measurement finds for it -- `repo` a path, `base_ref`
        an argv string or a git sha, `SCAN_ROOTS` a module constant.
        """
        provenance, _detail = self.probe.origin_provenance(TARGET)
        names, _unnamed = self.probe.origin_names(TARGET)
        self.assertEqual(sorted(provenance), names)
        flat = ' '.join((self.probe.load(TARGET).git.__doc__ or '').split())
        assigns = self.checker.enumeration_assignments(flat, set(names))
        self.assertTrue(assigns, 'the shipped enumeration assigns no kind')
        seen = set()
        for phrase, ids in assigns:
            kinds = self.checker.assigned_kinds(phrase)
            for n in ids:
                seen.add(n)
                self.assertTrue(set(provenance[n]) <= kinds,
                                'the shipped enumeration calls `%s` %r, but '
                                'the measurement shows %r'
                                % (n, phrase, provenance[n]))
        self.assertEqual(seen, set(names),
                         'the shipped enumeration assigns no kind to %r'
                         % (sorted(set(names) - seen),))

    def test_every_mutant_direction_is_rejected(self):
        p = run_checker('--mutants', TARGET)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn('CONTROL HOLDS', p.stdout)


if __name__ == '__main__':
    unittest.main()
