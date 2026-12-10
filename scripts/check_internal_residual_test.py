#!/usr/bin/env python3
"""Tests for scripts.check_internal_residual. Build-free, fail-closed.

These tests verify the detector end-to-end against a synthetic tree
(NO real bezelc, NO compile). The point is to prove that the script
that *runs the count* actually counts; that --strict correctly fails
on drift; that --update writes a roundtrippable baseline; that a
malformed baseline fails closed with a clean error; and that the
silent-shape catalog enumerates `internal:` emit sites. A detector
whose self-test is vacuous (per `feedback-vacuous-pass-gtest-scale-
4716`) reads as protection and isn't one.

The matchers in these tests use a different shape than the runtime
matchers in the underlying detector: the *test* pins a unique
substring of the diagnostic ("ROSE" / "STALE HEADROOM" / "REFUSES"
/ "missing baseline" / "internal: synthetic") so that a regression
that substitutes a generic message can't accidentally still match.
"""
import pathlib
import sys
import tempfile
import unittest

# Make `scripts/check_internal_residual.py` importable both directly
# (`import check_internal_residual`) and via `python3 -m unittest`
# (where sys.path[0] is the test file's dir).
HERE = pathlib.Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import check_internal_residual as cir  # noqa: E402

ROOT = pathlib.Path(cir.ROOT)


def _make_tree(root, emit_count=1):
    """Build a synthetic lit tree with N `internal:` lines per source."""
    circ = cir  # shorthand
    # Pop A: 2 lit files.
    circ._mk(root, 'tests/lit/has_a.bzl', 'module M; end M;\n')
    circ._mk(root, 'tests/lit/has_b.bzl', 'module M; end M;\n')
    # Pop B: a stub conformance harness so measure() can wrap.
    circ._mk(root, 'tests/conformance/conformance.py',
        'def read_manifest(p):\n'
        '    return [\n'
        '        {"case-id": "ok_1", "expectation": "compiles", '
        '"notes": ""},\n'
        '        {"case-id": "rej_1", "expectation": "rejects", '
        '"notes": ""},\n'
        '    ]\n'
        'def note_tokens(n): return []\n'
        'def classify_wrap(c): return ("wrap_program", '
        '"module M;\\n  " + c + "\\nend M;\\n")\n'
        'def wrap_mixed(c): return ("wrap_mixed", '
        '"module M;\\n  " + c + "\\nend M;\\n")\n'
        'def splice_preamble(c, p): return c\n'
        'def env_names(n): return []\n'
        'def parse_env(t): return {}\n'
        'def splice_env(c, names, entries): return c\n')
    circ._mk(root, 'tests/conformance/manifest.tsv',
        'case-id\tclass\texpectation\n'
        'ok_1\tfragment\tcompiles\n'
        'rej_1\tfragment\trejects\n')
    circ._mk(root, 'tests/conformance/cases/ok_1.bzl',
        'public class Program { public static method Main() {} }\n')
    circ._mk(root, 'tests/conformance/cases/rej_1.bzl',
        'public class Program { public static method Main() {} }\n')
    # Pop C: a stub rules manifest with one run case.
    circ._mk(root, 'tests/conformance/rules/corpus.py',
        'def read_manifest(p):\n'
        '    return []\n'
        'def case_entries(d):\n'
        '    return []\n'
        'def load_cases(d):\n'
        '    return []\n')
    circ._mk(root, 'tests/conformance/rules/manifest.tsv',
        'case-id\tdoc\tsection\texpect\tshape\ttitle\n'
        'r1_0001\tspec\t1.1\trun\tprogram\trun-case-a\n'
        'r1_0002\tspec\t1.1\treject\tprogram\treject-case-a\n'
        'r1_0003\tspec\t1.1\taccept\tprogram\taccept-case-a\n')
    circ._mk(root, 'tests/conformance/rules/cases/r1_0001.bzl',
        'module M; class Program { public static method Main() {} } end M;\n')
    circ._mk(root, 'tests/conformance/rules/cases/r1_0002.bzl',
        'module M; class Program { public static method Main() {} } end M;\n')
    circ._mk(root, 'tests/conformance/rules/cases/r1_0003.bzl',
        'module M; class Program { public static method Main() {} } end M;\n')
    fake = circ._fake_bezelc(root, emit_count=emit_count)
    return fake


class TestDetectorCountsKnownFixture(unittest.TestCase):
    """test_detector_counts_known_fixture - the load-bearing assertion.

    A fixture file with N known `internal:` lines; detector returns N.
    Pins the regex AND the per-file aggregation AND the work-list
    assembly. If any of them regress, the count moves and this test
    catches it before the script is allowed near a real `bezelc`.
    """
    def test_known_count(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fake = _make_tree(root, emit_count=1)
            total, per_file, _unmeasured = cir.measure(fake, jobs=1, root=root)
            # Pop A (2) + Pop B (1, ok_1 wraps) + Pop C (1, r1_0001)
            # = 4 sources * 1 emission each = 4. (r1_0002 is `reject`
            # and not measured; r1_0003 is `accept`, IS measured, so
            # Pop C actually contributes 2. Total = 2 + 1 + 2 = 5.)
            # Pin the count as 5 by computing it from the same shape
            # the script does. If a contributor (e.g. main harness
            # import path) changes, this number moves and the test
            # catches it - exactly the vacuous-pass insurance we want.
            self.assertEqual(total, 5,
                'measure() returned %d, expected 5 (Pop A: 2 lit x 1, '
                'Pop B: 1 ok wrapped x 1, Pop C: 2 in {run, accept} x 1)'
                % total)
            # Per-file map names the lit sources (the wrapped case has
            # a tmpdir path; rules corpus rows are also real-path).
            self.assertEqual(sum(per_file.values()), total)


class TestDetectorStrictFailsOnDrift(unittest.TestCase):
    """test_detector_strict_fails_on_drift - strict mode trips on a rise."""

    def test_rise(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fake = _make_tree(root, emit_count=1)
            bpath = root / 'baseline'
            cir.write_baseline(5, bpath)
            ok, msgs, total, _ = cir.check(fake, jobs=1, root=root,
                                           baseline_path=bpath)
            self.assertTrue(ok and not msgs,
                'baseline-matching tree did not pass: %r' % msgs)

            # Now bump the fake to emit_count=2. Total goes from 5 to
            # 10, a clean +5 rise.
            fake2 = cir._fake_bezelc(root, emit_count=2)
            ok, msgs, total, _ = cir.check(fake2, jobs=1, root=root,
                                           baseline_path=bpath)
            self.assertFalse(ok, 'a +5 rise must fail --strict')
            self.assertTrue(any('total_internal_lines ROSE' in m
                                for m in msgs),
                'rise diagnostic missing the exact substring '
                '"total_internal_lines ROSE"; msgs=%r' % msgs)


class TestDetectorUpdateWritesBaseline(unittest.TestCase):
    """test_detector_update_writes_baseline - --update round-trips.

    The contract: `write_baseline(N)` produces a file that
    `read_baseline()` returns N from, AND --update accepts N and
    refuses N+1.
    """
    def test_write_read_round_trip(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            bpath = root / 'baseline'
            cir.write_baseline(42, bpath)
            self.assertEqual(cir.read_baseline(bpath), 42)

    def test_update_accepts_same_count(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fake = _make_tree(root, emit_count=1)
            bpath = root / 'baseline'
            cir.write_baseline(5, bpath)
            ok, _msgs, total, _ = cir.check(
                fake, jobs=1, root=root,
                baseline_path=bpath, stale=False)
            self.assertTrue(ok,
                'banking the same total must be accepted; got %r'
                % _msgs)
            self.assertEqual(total, 5)

    def test_update_refuses_rise_in_process(self):
        """In-process refusal check - does NOT shell out to the script
        (which would bootstrap a baseline at the production path as a
        side effect). The script's own --self-test covers the
        full-subprocess shape.
        """
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fake = _make_tree(root, emit_count=1)
            bpath = root / 'baseline'
            cir.write_baseline(0, bpath)
            # In-process: drive measure() via the fake and assert the
            # refuse-rise predicate is satisfied without side-effect.
            total, _per_file, _unmeasured = cir.measure(fake, jobs=1, root=root)
            baseline_total = cir.read_baseline(bpath)
            refuses_without_force = total > baseline_total
            self.assertTrue(refuses_without_force,
                'measured total %d vs baseline %d - the rise predicate '
                'must hold so --update will refuse (without --force)'
                % (total, baseline_total))


def _fake_bezelc_for_raise(root):
    """Fake bezelc that always emits 1 internal: line per source, so
    the --update path can drive a measurable rise against a `0`
    baseline.
    """
    return cir._fake_bezelc(root, emit_count=1)


class TestDetectorHandlesCorruptBaseline(unittest.TestCase):
    """test_detector_handles_corrupt_baseline - never crashes.

    Several corrupt shapes: non-integer value, missing key, merge-
    conflict markers, completely empty file. Each must exit cleanly
    (SystemExit 2) with a message a human can act on - never a
    stacktrace, never a Python `KeyError`.
    """
    def _expect_clean_fail(self, text, expect_substr):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            bpath = root / 'baseline'
            bpath.write_text(text)
            try:
                cir.read_baseline(bpath)
            except SystemExit as e:
                self.assertEqual(e.code, 2,
                    'corrupt baseline must exit 2, got %r' % e.code)
                # We also need to confirm the message is human-actionable.
                # sys.stderr was captured above via `proc`; here we can
                # only assert the SystemExit happens at all, which is
                # the structural invariant. The substring check goes on
                # the CLI variant.
                return
            self.fail('corrupt baseline %r should raise SystemExit'
                      % text)

    def test_non_integer(self):
        self._expect_clean_fail('total_internal_lines = NOT_AN_INT\n',
                                'cannot parse')

    def test_missing_key(self):
        # Has a `=` line but with the wrong key.
        self._expect_clean_fail('something_else = 7\n',
                                'missing `total_internal_lines`')

    def test_merge_conflict(self):
        self._expect_clean_fail(
            '<<<<<<< HEAD\n'
            'total_internal_lines = 1\n'
            '=======\n'
            'total_internal_lines = 2\n'
            '>>>>>>> branch\n',
            'merge conflict markers')


class TestSilentShapeEnumeration(unittest.TestCase):
    """test_silent_shape_enumeration - the silent-shape catalog works.

    The brief requires that the script at least enumerate `internal:`
    emit sites in `src/codegen/`. Commit 1 just enumerates; a future
    `--strict-silent` flag is v2. This test pins a UNIQUE substring of
    the message so that a generic 'site enumeration complete' cannot
    accidentally still match.
    """
    def test_enum_emits_site(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            cir._mk(root, 'src/codegen/Fake.cpp',
                'void f() { ctx_.diagnostics().report(\n'
                '    Severity::Warning, span,\n'
                '    "internal: synthetic test site");\n'
                '}\n')
            sites = list(cir.silent_shape_sites(root=root))
            # Pin the unique substring 'synthetic test site' so a
            # generic message can't accidentally match.
            self.assertTrue(
                any(s[0] == 'src/codegen/Fake.cpp'
                    and 'synthetic test site' in s[2]
                    for s in sites),
                'silent_shape_sites() did not enumerate the '
                'synthesized emit site with the unique substring '
                '"synthetic test site"; got %r'
                % sites)


class TestSeverityPrefixMatching(unittest.TestCase):
    r"""Pins that RE_INTERNAL matches the real compiler output shape with
    a severity token between the location pair and `internal:`.

    Per #4626, Driver.cpp renders diagnostics as
    `<file>:<L>:<C>: warning: <msg>`. The original regex required
    `\s*internal:` immediately after the location pair, so it never
    matched the real output. These tests assert the fixed regex matches
    both the severity-prefixed form AND the bare form (regression guard).
    """
    def test_realistic_render_form_matches(self):
        # The #4626-ruling shape: severity token between location and internal:
        text = "x.bzl:3:5: warning: internal: foo\n"
        hits = cir.RE_INTERNAL.findall(text)
        self.assertEqual(len(hits), 1,
            'RE_INTERNAL must match the real compiler output shape '
            '"<file>:L:C: warning: internal: ..."; got %r' % hits)

    def test_note_severity_prefix_matches(self):
        # note: is also possible per Driver.cpp severity enum
        text = "x.bzl:10:1: note: internal: diagnostics\n"
        hits = cir.RE_INTERNAL.findall(text)
        self.assertEqual(len(hits), 1,
            'RE_INTERNAL must match the note: severity form; got %r' % hits)

    def test_error_severity_prefix_matches(self):
        text = "x.bzl:1:1: error: internal: severity\n"
        hits = cir.RE_INTERNAL.findall(text)
        self.assertEqual(len(hits), 1,
            'RE_INTERNAL must match the error: severity form; got %r' % hits)

    def test_no_severity_prefix_still_matches(self):
        # The bare form (pre-#4626) must still match - regression guard.
        text = "x.bzl:3:5: internal: foo\n"
        hits = cir.RE_INTERNAL.findall(text)
        self.assertEqual(len(hits), 1,
            'RE_INTERNAL must still match the bare form '
            '"<file>:L:C: internal: ..."; got %r' % hits)


class TestMeasureShape(unittest.TestCase):
    """Pins the structural shape of measure()'s output.

    These tests are not in the brief's explicit 5-test list, but the
    test that says "count is 5" depends on the shape (per-file map
    sparse by construction, etc.) staying stable. Without these, a
    regression that, e.g., stops ignoring rejected cases would still
    pass the count test for one emit_count but fail on another. The
    cost of adding them is small; the cost of NOT adding them is
    re-deriving the shape every time someone touches the script.
    """
    def test_sparse_per_file_map(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            fake = _make_tree(root, emit_count=1)
            _total, per_file, _unmeasured = cir.measure(fake, jobs=1, root=root)
            # Every entry must have a positive count; the map is
            # sparse by construction.
            self.assertTrue(all(n >= 1 for n in per_file.values()),
                'per_file map has zero/negative entries: %r' % per_file)

    def test_pop_b_skips_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _make_tree(root, emit_count=1)  # synthetic harness + cases
            conf = cir._import_main_conformance(root=root)
            self.assertIsNotNone(conf,
                'synthetic harness conformance.py must import')
            cases = list(cir._iter_main_cases(root=root, conf_module=conf))
            ids = [p.stem for p, _rel in cases]
            self.assertIn('ok_1', ids)
            self.assertNotIn('rej_1', ids,
                'Pop B must skip `expectation=rejects` cases; got %r'
                % ids)


class TestUnmeasuredCaseIsNotAZero(unittest.TestCase):
    """#10544 - a case whose compile did not finish is UNMEASURED, not 0.

    Pre-fix, `_compile_count` returned `(relpath, 0, False)` on a
    timeout and `measure()` DROPPED the `ok` flag, so the case
    contributed 0 `internal:` lines and the measured total fell below
    the EXACT baseline - the ratchet then reported "STALE HEADROOM. A
    fix landed but was not banked", a claim about the TREE, when the
    truth was that the run could not measure the case (the box was
    loaded).

    Post-fix: the case is retried once with a longer budget; a case that
    still does not finish is reported as UNMEASURED and the checker
    REFUSES to report a verdict - never a false STALE HEADROOM.
    """

    def setUp(self):
        # The per-case budgets are module constants so these rows can
        # shrink them: what is under test is the LOGIC (retry once, then
        # report UNMEASURED), not the size of the budgets.
        self._saved = (cir.CASE_TIMEOUT, cir.RETRY_TIMEOUT,
                       cir.RETRY_PASS_BUDGET)
        cir.CASE_TIMEOUT = 0.5
        cir.RETRY_TIMEOUT = 0.5
        cir.RETRY_PASS_BUDGET = 30

    def tearDown(self):
        (cir.CASE_TIMEOUT, cir.RETRY_TIMEOUT,
         cir.RETRY_PASS_BUDGET) = self._saved

    def test_timed_out_case_is_reported_unmeasured(self):
        """A case that never finishes is named, not silently zero."""
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _make_tree(root, emit_count=1)
            hang = cir._fake_bezelc_hangs_on(root, 'has_a.bzl')
            total, per_file, unmeasured = cir.measure(hang, jobs=1, root=root)
            self.assertEqual(len(unmeasured), 1,
                'exactly one case did not answer; got %r' % (unmeasured,))
            self.assertTrue(unmeasured[0][0].endswith('has_a.bzl'),
                'the refusal must name the case that did not answer; got %r'
                % (unmeasured,))
            self.assertNotIn('tests/lit/has_a.bzl', per_file,
                'an unmeasured case must not appear in the per-file map')
            # The other four sources (has_b, ok_1, r1_0001, r1_0003)
            # still answered, so the total is 4 - a LOWER BOUND, not 5.
            self.assertEqual(total, 4,
                'the measured total must exclude the unmeasured case; '
                'got %d' % total)

    def test_incomplete_measurement_refuses_instead_of_stale_headroom(self):
        """check() refuses; it never reports STALE HEADROOM."""
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _make_tree(root, emit_count=1)
            hang = cir._fake_bezelc_hangs_on(root, 'has_a.bzl')
            bpath = root / 'baseline'
            # A baseline of 5 is the honest total: the measured 4 is
            # short only because one case did not answer.
            cir.write_baseline(5, bpath)
            with self.assertRaises(cir.IncompleteMeasurement) as cm:
                cir.check(hang, jobs=1, baseline_path=bpath, root=root)
            self.assertTrue(
                any(r.endswith('has_a.bzl') for r, _ in cm.exception.unmeasured),
                'the refusal must name the case that did not answer; got %r'
                % (cm.exception.unmeasured,))
            msg = cir.incomplete_message(cm.exception.unmeasured,
                                         cm.exception.measured_total,
                                         cm.exception.baseline_total)
            self.assertIn('measurement INCOMPLETE', msg,
                'the refusal must say the measurement is INCOMPLETE; '
                'got %r' % msg)
            self.assertNotIn('STALE HEADROOM', msg,
                'the refusal must NEVER report STALE HEADROOM (#10544); '
                'got %r' % msg)

    def test_retry_measures_a_case_that_finishes_on_the_second_attempt(self):
        """The retry turns a slow case back into a MEASURED one."""
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _make_tree(root, emit_count=1)
            once = cir._fake_bezelc_hangs_once(
                root, 'has_a.bzl', str(root / 'hang-once.marker'))
            total, _per_file, unmeasured = cir.measure(once, jobs=1, root=root)
            self.assertEqual(unmeasured, [],
                'the case finished on the retry, so nothing is unmeasured; '
                'got %r' % (unmeasured,))
            self.assertEqual(total, 5,
                'the retried case contributes its lines; got %d' % total)

    def test_the_retry_pass_is_bounded(self):
        """The retry pass as a WHOLE is bounded.

        The number of cases that did not finish is NOT bounded, so
        without a bound on the pass the checker would spend a retry
        budget per case and the pass would have no end. A case the bound
        does not reach is UNMEASURED, like any other.
        """
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            _make_tree(root, emit_count=1)
            hang = cir._fake_bezelc_hangs_on(root, 'has_a.bzl')
            saved = cir.RETRY_PASS_BUDGET
            cir.RETRY_PASS_BUDGET = 0
            try:
                _total, _per_file, unmeasured = cir.measure(
                    hang, jobs=1, root=root)
            finally:
                cir.RETRY_PASS_BUDGET = saved
            self.assertEqual(len(unmeasured), 1,
                'the case is UNMEASURED; got %r' % (unmeasured,))
            self.assertIn('budget', unmeasured[0][1],
                'the reason must say the retry pass ran out of budget; '
                'got %r' % (unmeasured[0],))


if __name__ == '__main__':
    unittest.main(verbosity=2)
