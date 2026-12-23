#!/usr/bin/env python3
"""Tests for scripts.check_ownership_machinery. Build-free, fail-closed.

These tests verify the detector end-to-end against a SYNTHETIC tree (no real
bezelc, no compile, no real src/codegen).  The point is to prove that the
script that *runs the counts* actually counts them; that a RISE is RED and
says WHICH identifier or file caused it; that a FALL is green and can be
banked; that `--update` refuses to bank a rise; that the raw-site allowlist
really excludes a file and cannot be used silently; and that the verdict line
carries the ratchet identity (`scripts/ratchet_sweep.sh` REDs a checker that
prints none - #10365).

A detector whose self-test is vacuous reads as protection and isn't one, so
every case here pins a SPECIFIC number or a SPECIFIC substring of the
diagnostic, not merely "it did not crash".

THE CASES, and what each one is FOR:

  * the fixture measures exactly what it contains - the load-bearing
    assertion: if any pattern regresses, these numbers move;
  * a COMMENT-ONLY mention of a predicate is NOT counted, and the decision is
    documented in the test's docstring (a prose mention is not a decision);
  * a NEW predicate REDS and NAMES the predicate that caused it;
  * the two UNDERCOUNTS the #9543 ratchet review measured are closed: a
    predicate whose name ends in `_` is counted, and a `Disposal` rc flag
    assigned from an EXPRESSION is counted (and a flag CLEARED to `false` is
    not);
  * REMOVING a predicate passes (the ratchet may only go down);
  * a NEW wrapper call REDs (the wrapper call sites are what track the
    machinery);
  * an ALLOWLISTED file's raw sites are NOT counted;
  * an allowlist entry with no design-note step is REFUSED (an exemption from
    a ratchet must say which step it is exempting);
  * `--update` REFUSES to bank a rise, ACCEPTS a fall, and `--force` banks a
    rise deliberately;
  * a missing baseline and a malformed baseline FAIL CLOSED (exit 2), never
    pass by default;
  * the verdict line carries the ratchet identity.

Run it directly:  python3 scripts/check_ownership_machinery_test.py
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

# Make `scripts/check_ownership_machinery.py` importable both directly
# (`import check_ownership_machinery`) and via `python3 -m unittest`
# (where sys.path[0] is the test file's dir).
HERE = pathlib.Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import check_ownership_machinery as com  # noqa: E402

# The predicate name that appears ONLY inside a comment in the fixture.  It
# MATCHES the predicate pattern on purpose (`is` + `Fresh` + `OnlyInAComment`),
# so the "a comment is not a decision" row is load-bearing rather than
# vacuous: a name that did not match the pattern would prove nothing.
COMMENT_ONLY_PREDICATE = 'isFreshOnlyInAComment'

# The synthetic tree.  Every element is countable and the expected numbers
# are spelled out in the test that uses them.
CPP = '''\
// Synthetic fixture for the ownership-machinery ratchet.
// %s is spelled here in a COMMENT and must never be counted:
// it is a prose mention, not a decision about ownership.
namespace bezel {

struct StringEscapeWalker { };

void lowerSynthetic(llvm::Value* v) {
    if (isFreshValue(v)) {
        emitStringRelease(v);
    }
    declare("bz_string_release", "void (*fn)(void*)");
}

void registerSynthetic(Disposal& d) {
    d.stringRelease = true;
}

}  // namespace bezel
''' % COMMENT_ONLY_PREDICATE

HPP = '''\
// Synthetic header for the ownership-machinery ratchet.
namespace bezel {

struct Disposal {
    bool stringRelease = false;
};

std::set<llvm::Value*> stringReleaseEligible_;

}  // namespace bezel
'''


def _mk(root, rel, text):
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text)
    return p


def _fixture(root):
    """Build the synthetic tree.  -> the root path."""
    _mk(root, 'src/codegen/Synthetic.cpp', CPP)
    _mk(root, 'src/codegen/Synthetic.hpp', HPP)
    return root


def _bank(root):
    """Write a baseline matching the fixture exactly.  -> the baseline path."""
    counts, names, per_file = com.measure(root)
    path = root / 'baseline'
    com.write_baseline(counts, names, per_file, path)
    return path


class TestFixtureMeasuresWhatItContains(unittest.TestCase):
    """The load-bearing assertion: the fixture's numbers are KNOWN.

    If a pattern regresses - if the predicate pattern stops matching, if the
    walker pattern starts matching `struct Disposal`, if the raw-site pattern
    starts matching a comment - these numbers move and this test catches it
    before the script is allowed near a real tree.
    """
    def test_the_fixture_measures_exactly_what_it_contains(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            counts, names, per_file = com.measure(root)
            self.assertEqual(counts['predicates'], 1,
                             'exactly one predicate (isFreshValue); got %r'
                             % sorted(names['predicates']))
            self.assertEqual(counts['walkers'], 1,
                             'exactly one walker (StringEscapeWalker); got %r'
                             % sorted(names['walkers']))
            self.assertEqual(counts['raw_sites'], 1,
                             'exactly one raw site (the declare string '
                             'literal); got %r' % per_file['raw_sites'])
            self.assertEqual(counts['wrapper_sites'], 1,
                             'exactly one wrapper call; got %r'
                             % per_file['wrapper_sites'])
            self.assertEqual(counts['disposal_rc_registrations'], 1,
                             'exactly one Disposal rc registration; got %d'
                             % counts['disposal_rc_registrations'])
            self.assertEqual(counts['eligible_sets'], 1,
                             'exactly one *Eligible_ member; got %r'
                             % sorted(names['eligible_sets']))
            self.assertEqual(counts['legacy_guards'], 0,
                             'no LegacyOwnership guard yet; got %d'
                             % counts['legacy_guards'])

    def test_a_comment_only_mention_is_NOT_counted(self):
        """A prose mention is not a decision about ownership.

        THE DECISION, stated here so nobody has to re-derive it: COMMENTS are
        stripped before every count, so a predicate spelled in a comment is
        NOT counted.  The reason is the same one
        `scripts/check_localdecl_only_walkers.py` gives: counting mentions
        would make the ratchet fire on documentation, which trains readers to
        route around it.  The OPPOSITE decision is taken for STRING LITERALS
        in `raw_sites` only - a `declare("bz_string_release", ...)` IS the
        raw site - and that asymmetry is documented in the checker's docstring.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _counts, names, _per_file = com.measure(root)
            self.assertNotIn(COMMENT_ONLY_PREDICATE, names['predicates'],
                             'a predicate mentioned only in a comment was '
                             'counted')
            # And the raw site IS a string literal: the one place where the
            # literal's CONTENT is kept.
            self.assertEqual(
                1, len([m for m in names['predicates']]),
                'sanity: the comment must not have disturbed the real '
                'predicate')

    def test_a_raw_site_inside_a_string_literal_IS_counted(self):
        """The OTHER side of the asymmetry, pinned as well.

        `raw_sites` keeps string-literal CONTENTS, because every one of the
        37 real raw sites in src/codegen is a `declare("bz_...")` literal.
        Stripping them would drive the counter to a permanent 0 and make it
        VACUOUS - a counter that can never be non-zero detects nothing.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            counts, _names, _per_file = com.measure(root)
            self.assertEqual(1, counts['raw_sites'],
                             'the declare string literal is a raw site')
            # And the predicate count is unaffected by string stripping.
            self.assertEqual(1, counts['predicates'])


class TestOutOfClassDefinitions(unittest.TestCase):
    """A wrapper defined outside its class is a definition, not a call."""

    def test_an_out_of_class_definition_is_not_a_call_site(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _mk(root, 'src/codegen/Bodies.cpp',
                'void RefCounting::emitStringRetain(llvm::Value* s) {\n'
                '    emitCall("x", s);\n'
                '}\n'
                'llvm::Value* bezel::codegen::Emitter::emitBoxRetainIf(bool b) {\n'
                '    if (b) refs_->emitBoxRetain(v);\n'
                '    RefCounting::emitBoxRelease(v);\n'
                '    return v;\n'
                '}\n')
            _counts, _names, per_file = com.measure(root)
            # The two calls in the body count, the qualified one included;
            # neither definition line does.
            self.assertEqual(per_file['wrapper_sites']['src/codegen/Bodies.cpp'],
                             2)


class TestRiseIsRed(unittest.TestCase):
    """A RISE is a RED, and the diagnostic says WHAT caused it."""
    def test_adding_a_predicate_REDS_and_names_it(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nbool isFreshOwnedClass(llvm::Value* v) { return true; }\n')
            problems, notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertTrue(problems, 'a new predicate must RED')
            self.assertTrue(any('predicates ROSE' in m for m in problems),
                            'the rise must be named as a predicates rise; '
                            'got %r' % problems)
            self.assertTrue(any('isFreshOwnedClass' in m for m in problems),
                            'the rise must NAME the new predicate; got %r'
                            % problems)

    def test_adding_a_walker_REDS_and_names_it(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.hpp',
                HPP + '\nstruct BoxEscapeWalker { };\n')
            problems, _notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertTrue(problems, 'a new walker must RED')
            self.assertTrue(any('BoxEscapeWalker' in m for m in problems),
                            'the rise must NAME the new walker; got %r'
                            % problems)

    def test_adding_a_wrapper_call_REDs(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP.replace('        emitStringRelease(v);',
                            '        emitStringRelease(v);\n'
                            '        emitClosureRelease(v);'))
            problems, _notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertTrue(problems, 'a new wrapper call must RED')
            self.assertTrue(any('wrapper_sites ROSE' in m for m in problems),
                            'got %r' % problems)

    def test_a_new_raw_site_REDS_and_names_the_file(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Other.cpp',
                'namespace bezel { void f() { declare("bz_box_release", "x"); } }\n')
            problems, _notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertTrue(problems, 'a new raw site must RED')
            self.assertTrue(
                any('raw_sites ROSE' in m and 'Other.cpp' in m
                    for m in problems),
                'the rise must name the FILE that caused it; got %r'
                % problems)

    def test_a_legacy_guard_without_a_wrapper_fall_REDS(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nvoid g(Emitter& e) { LegacyOwnership g_(e); }\n')
            problems, _notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertTrue(problems,
                            'a guard with no wrapper site removed must RED')
            self.assertTrue(any('legacy_guards ROSE' in m for m in problems),
                            'got %r' % problems)

    def test_a_legacy_guard_WITH_a_wrapper_fall_is_allowed(self):
        """The ONE allowed rise, and the direction it requires.

        The campaign installs a `LegacyOwnership` guard in a consumer BEFORE
        that consumer is moved off the raw wrapper (design note §4 step
        P0.4), so the guard count rises while the wrapper count FALLS.  A
        guard with no wrapper fall is the opposite: a new mechanism growing
        next to the old one.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP.replace('        emitStringRelease(v);',
                            '        // the wrapper call is gone')
                   + '\nvoid g(Emitter& e) { LegacyOwnership g_(e); }\n')
            problems, notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertFalse(problems,
                             'a guard together with a wrapper fall is the '
                             'migration and must be allowed; got %r'
                             % problems)
            self.assertTrue(any('legacy_guards ROSE' in n for n in notes),
                            'the allowed rise must still be REPORTED; got %r'
                            % notes)


class TestFallIsGreenAndBankable(unittest.TestCase):
    """A FALL is the desired direction: green, with a hint to bank it."""
    def test_removing_a_predicate_passes(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP.replace('if (isFreshValue(v))', 'if (v)'))
            problems, notes, _c, _b, _n, _p = com.check(root, bpath)
            self.assertFalse(problems,
                             'removing a predicate must pass; got %r'
                             % problems)
            self.assertTrue(any('predicates FELL' in n for n in notes),
                            'the fall must be reported as a note to bank; '
                            'got %r' % notes)
            self.assertTrue(any('--update' in n for n in notes),
                            'the note must carry the --update hint; got %r'
                            % notes)


class TestTheTwoBlindSpots(unittest.TestCase):
    """The two UNDERCOUNTS the #9543 ratchet review measured.

    The review of the first version of this ratchet found two blind spots, and
    both of them are UNDERCOUNTS - a rise the ratchet could not see:

      * the predicate pattern ended the name with `[A-Za-z]*\\b`, so a
        predicate whose name ends in `_` never matched.
        `isProvablyFreshImportedRecordFactoryMethod_` is a real ownership
        predicate and was NOT counted: 72 predicates, not 73.
      * the `Disposal` rc-flag list held fifteen flags and the pattern was
        `= true`, so `dictEntryKeyReleaseDeferred` (4 registrations) and
        `dictEntryForReleaseInFlightKey` (1, assigned from an EXPRESSION)
        were invisible: 81 registrations, not 86 over 17 flags.

    Each case below pins the FIXED shape, so a regression to the old pattern
    fails here rather than in a tree.
    """
    def test_a_trailing_underscore_predicate_IS_counted(self):
        """A predicate whose name ends in `_` is a predicate.

        The old pattern's closing `\\b` cannot match a name that ends in `_`:
        the boundary after the trailing `_` needs a word character, and the
        name has none.  So this predicate was invisible and a RISE in
        underscore-named predicates would have passed.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nbool isFreshOwnedClass_(llvm::Value* v) { return true; }\n')
            counts, names, _per_file = com.measure(root)
            self.assertEqual(2, counts['predicates'],
                             'the underscore-named predicate must be counted; '
                             'got %r' % sorted(names['predicates']))
            self.assertIn('isFreshOwnedClass_', names['predicates'],
                          'the predicate must be counted under its own name')

    def test_a_disposal_flag_assigned_from_an_expression_IS_counted(self):
        """`d.dictEntryForReleaseInFlightKey = isStringKey && !escaping;`

        The registration is assigned from an EXPRESSION, so a `= true` grep
        cannot see it.  The design note counts it (86 registrations over 17
        flags), and a rise in it was invisible.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nvoid reg(Disposal& d, bool k, bool e) {\n'
                     '    d.dictEntryForReleaseInFlightKey = k && !e;\n}\n')
            counts, _names, _per_file = com.measure(root)
            self.assertEqual(2, counts['disposal_rc_registrations'],
                             'the expression-assigned registration must be '
                             'counted; got %d'
                             % counts['disposal_rc_registrations'])

    def test_the_deferred_dict_key_release_flag_IS_counted(self):
        """`d.dictEntryKeyReleaseDeferred = true;` - a flag the list missed.

        It is assigned `true` like the rest, but the flag was not in the
        list, so its four registrations in `src/codegen` were invisible.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nvoid reg(Disposal& d) {\n'
                     '    d.dictEntryKeyReleaseDeferred = true;\n}\n')
            counts, _names, _per_file = com.measure(root)
            self.assertEqual(2, counts['disposal_rc_registrations'],
                             'the deferred dict-key release registration must '
                             'be counted; got %d'
                             % counts['disposal_rc_registrations'])

    def test_a_flag_cleared_to_false_is_NOT_a_registration(self):
        """A CONTROL: clearing a flag requests no release.

        `d.stringRelease = false;` is a CLEARING, not a registration site,
        so it is not counted.  This row is GREEN on the base as well (the
        old `= true` pattern also skipped it) - it is here to catch the
        over-broad fix that counts EVERY assignment, which would inflate the
        counter with clearings and RED the ratchet for no machinery.
        """
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nvoid clear(Disposal& d) {\n'
                     '    d.stringRelease = false;\n}\n')
            counts, _names, _per_file = com.measure(root)
            self.assertEqual(1, counts['disposal_rc_registrations'],
                             'clearing a flag is not a registration; got %d'
                             % counts['disposal_rc_registrations'])


class TestRawSiteAllowlist(unittest.TestCase):
    """An exemption from a ratchet must be visible, and must WORK."""
    def test_an_allowlisted_file_s_raw_sites_are_not_counted(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            _mk(root, 'src/codegen/Other.cpp',
                'namespace bezel { void f() { declare("bz_box_release", "x"); } }\n')
            plain, _n, _p = com.measure(root)
            self.assertEqual(2, plain['raw_sites'],
                             'both files count without an allowlist')
            allowed, _n2, _p2 = com.measure(
                root, allowlist={'src/codegen/Other.cpp':
                                 'design note §4 step S3'})
            self.assertEqual(1, allowed['raw_sites'],
                             'the allowlisted file contributes nothing')
            self.assertEqual(1, plain['predicates'],
                             'the fixture has one predicate')
            self.assertEqual(plain['predicates'], allowed['predicates'],
                             'the allowlist touches raw_sites only')

    def test_an_allowlist_entry_without_a_design_note_step_is_REFUSED(self):
        bad = com.validate_allowlist(
            {'src/codegen/Other.cpp': 'because I said so'})
        self.assertTrue(bad, 'an exemption with no design-note step must be '
                             'refused')
        self.assertTrue(any('design-note step' in m for m in bad),
                        'the refusal must say what is missing; got %r' % bad)
        good = com.validate_allowlist(
            {'src/codegen/Other.cpp': 'design note §4 step S3'})
        self.assertEqual([], good,
                         'a cited step is accepted; got %r' % good)


class TestUpdate(unittest.TestCase):
    """`--update` lowers a count and REFUSES to raise one."""
    def test_update_REFUSES_to_bank_a_rise(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            before = bpath.read_text()
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nbool isFreshOwnedClass(llvm::Value* v) { return true; }\n')
            rc, lines = com.update_baseline(root, bpath)
            self.assertEqual(1, rc, '--update must refuse a rise')
            self.assertTrue(any('REFUSES' in l for l in lines),
                            'the refusal must be explicit; got %r' % lines)
            self.assertEqual(before, bpath.read_text(),
                             'a refused update must not touch the baseline')

    def test_update_ACCEPTS_a_fall(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP.replace('if (isFreshValue(v))', 'if (v)'))
            rc, lines = com.update_baseline(root, bpath)
            self.assertEqual(0, rc, 'a fall must be bankable; got %r' % lines)
            base, _sections = com.read_baseline(bpath)
            self.assertEqual(0, base['predicates'],
                             'the banked baseline must carry the fall')

    def test_force_banks_a_rise_deliberately(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nbool isFreshOwnedClass(llvm::Value* v) { return true; }\n')
            rc, lines = com.update_baseline(root, bpath, force=True)
            self.assertEqual(0, rc, '--force must bank a rise; got %r' % lines)
            base, _sections = com.read_baseline(bpath)
            self.assertEqual(2, base['predicates'],
                             'the forced baseline must carry the rise')


class TestBaselineFailsClosed(unittest.TestCase):
    """A missing or malformed baseline must NEVER read as a pass."""
    def test_a_missing_baseline_fails_closed(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            with self.assertRaises(SystemExit) as cm:
                com.check(root, root / 'no-such-baseline')
            self.assertEqual(2, cm.exception.code)

    def test_a_malformed_baseline_fails_closed(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bad = root / 'baseline'
            bad.write_text('predicates = 1\nwalkers = 1\n')
            with self.assertRaises(SystemExit) as cm:
                com.check(root, bad)
            self.assertEqual(2, cm.exception.code)

    def test_a_baseline_whose_sections_disagree_fails_closed(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            text = bpath.read_text().replace('predicates = 1', 'predicates = 9')
            bpath.write_text(text)
            with self.assertRaises(SystemExit) as cm:
                com.check(root, bpath)
            self.assertEqual(2, cm.exception.code,
                             'a baseline whose names section contradicts its '
                             'count must fail closed')

    def test_the_baseline_round_trips(self):
        with tempfile.TemporaryDirectory() as td:
            root = _fixture(pathlib.Path(td))
            bpath = _bank(root)
            counts, names, per_file = com.measure(root)
            base, sections = com.read_baseline(bpath)
            self.assertEqual(counts, base)
            self.assertEqual(sorted(names['predicates']),
                             sorted(sections['predicate_names']))
            self.assertEqual(sorted(names['walkers']),
                             sorted(sections['walker_names']))
            self.assertEqual(sorted(per_file['raw_sites']),
                             sorted(sections['raw_site_files']))
            self.assertEqual(sorted(per_file['wrapper_sites']),
                             sorted(sections['wrapper_site_files']))


    def test_a_tree_with_no_codegen_fails_closed(self):
        """A tree with nothing to scan is NOT a tree with no machinery.

        Zeros are below every baseline, so a checker that measured NOTHING
        would read as "all the ownership machinery was removed" and be GREEN.
        That is the vacuous pass this family keeps paying for, so the
        measurement REFUSES instead: a tree this checker cannot read is not
        a pass.
        """
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            with self.assertRaises(SystemExit) as cm:
                com.measure(root)
            self.assertEqual(2, cm.exception.code)
            # And the same refusal covers a tree whose src/codegen exists but
            # holds no scanned file.
            (root / 'src' / 'codegen').mkdir(parents=True)
            (root / 'src' / 'codegen' / 'notes.txt').write_text('not code\n')
            with self.assertRaises(SystemExit) as cm:
                com.measure(root)
            self.assertEqual(2, cm.exception.code)


class TestVerdictCarriesTheIdentity(unittest.TestCase):
    """`scripts/ratchet_sweep.sh` REDs a checker that prints no identity.

    #10365: a verdict line that names NO tree cannot be traced to one, and
    this repository has ~70 worktrees plus a deliberately STALE main checkout
    that is a SELF-CONSISTENT measurement - it prints a green, confident
    number about a tree nobody was asking about.  So the identity is not
    decoration: the sweep enforces it.
    """
    def test_the_verdict_line_carries_the_ratchet_identity(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            (root / 'scripts').mkdir(parents=True)
            for name in ('check_ownership_machinery.py', 'ratchet_identity.py'):
                shutil.copy(str(HERE / name), str(root / 'scripts' / name))
            _fixture(root)
            counts, names, per_file = com.measure(root)
            com.write_baseline(counts, names, per_file,
                               root / 'scripts' / 'ownership_machinery.baseline')
            proc = subprocess.run(
                [sys.executable, str(root / 'scripts'
                                     / 'check_ownership_machinery.py'),
                 '--strict'],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=str(root))
            out = proc.stdout.decode('utf-8', 'replace')
            self.assertEqual(0, proc.returncode,
                             'the synthetic tree must be green; got %r' % out)
            self.assertRegex(
                out, r'\[tree=[^]]+ @ [^]]+ checker=[^]]+ dirty=(yes|no|unknown)\]',
                'the verdict line must carry the ratchet identity; got %r'
                % out)

    def test_a_rise_is_red_in_strict_mode(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            (root / 'scripts').mkdir(parents=True)
            for name in ('check_ownership_machinery.py', 'ratchet_identity.py'):
                shutil.copy(str(HERE / name), str(root / 'scripts' / name))
            _fixture(root)
            counts, names, per_file = com.measure(root)
            com.write_baseline(counts, names, per_file,
                               root / 'scripts' / 'ownership_machinery.baseline')
            _mk(root, 'src/codegen/Synthetic.cpp',
                CPP + '\nbool isFreshOwnedClass(llvm::Value* v) { return true; }\n')
            proc = subprocess.run(
                [sys.executable, str(root / 'scripts'
                                     / 'check_ownership_machinery.py'),
                 '--strict'],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=str(root))
            out = proc.stdout.decode('utf-8', 'replace')
            self.assertNotEqual(0, proc.returncode,
                                '--strict must fail on a rise')
            self.assertIn('isFreshOwnedClass', out,
                          'the failure must name the new predicate; got %r'
                          % out)


if __name__ == '__main__':
    unittest.main(verbosity=2)
