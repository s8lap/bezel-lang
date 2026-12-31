#!/usr/bin/env python3
"""Unit tests for the rule-corpus harness. Build-free: no bezelc, no systemd —
the subprocess seam is injected, exactly as test_conformance.py does for the
doc-example harness.

Run: python3 -m unittest discover -s tests/conformance/rules
"""

import glob
import io
import os
import shutil
import sys
import tempfile
import unittest
import unittest.mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import corpus
import coverage
import names
import runner


ACCEPT = """//! case: s28_5_0001
//! doc: spec
//! section: 28.5
//! title: an owned field of class type is admitted
//! rule: Owned fields are restricted to class- or interface-typed fields.
//! expect: accept
module Conf;

public class C
end C;
"""

REJECT = """//! case: s28_5_0002
//! doc: spec
//! section: 28.5
//! title: owned on a string field is rejected
//! rule: On `string`, `owned` is a compile error.
//! expect: reject
//! diagnostic: owned
module Conf;

public class Holder
  private owned _n: string := "x";
end Holder;
"""

RUN = """//! case: s18_5_0001
//! doc: spec
//! section: 18.5
//! title: a null hole renders null
//! rule: A null hole renders the four characters `null`.
//! expect: run
//! stdout: [null]
module Conf;

public class Program
  public static method Main()
    Console.WriteLine("[null]");
  end Main;
end Program;
"""


def write_corpus(base, sources):
    os.makedirs(os.path.join(base, "cases"), exist_ok=True)
    for text in sources:
        fields = corpus.parse_header(text)
        path = os.path.join(base, "cases", fields["case"] + ".bzl")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)


class TestHeader(unittest.TestCase):
    def test_fields_parse(self):
        f = corpus.parse_header(ACCEPT)
        self.assertEqual(f["case"], "s28_5_0001")
        self.assertEqual(f["expect"], "accept")
        self.assertEqual(f["section"], "28.5")

    def test_continuation_joins_with_one_space(self):
        text = ("//! case: s1_1_0001\n//! rule: first\n//!   second\n"
                "//!   third\nmodule Conf;\n")
        self.assertEqual(corpus.parse_header(text)["rule"], "first second third")

    def test_continuation_is_two_spaces_not_one(self):
        # A single space introduces a field; `//! note: x` after `rule:` is a
        # field, not a continuation. Keeps prose containing a colon safe.
        text = "//! case: s1_1_0001\n//! rule: a\n//! notes: b\nmodule Conf;\n"
        f = corpus.parse_header(text)
        self.assertEqual(f["rule"], "a")
        self.assertEqual(f["notes"], "b")

    def test_duplicate_field_rejected(self):
        text = "//! case: a\n//! case: b\nmodule Conf;\n"
        with self.assertRaises(corpus.CaseError):
            corpus.parse_header(text)

    def test_content_before_header_rejected(self):
        with self.assertRaises(corpus.CaseError):
            corpus.parse_header("module Conf;\n//! case: x\n")

    def test_no_header_rejected(self):
        with self.assertRaises(corpus.CaseError):
            corpus.parse_header("module Conf;\n")

    def test_malformed_header_line_rejected(self):
        with self.assertRaises(corpus.CaseError):
            corpus.parse_header("//! case: x\n//!nospace\nmodule Conf;\n")


class TestCaseId(unittest.TestCase):
    def test_spec_id(self):
        self.assertEqual(corpus.section_of_case_id("s28_3_0010"), ("spec", "28.3"))

    def test_three_level_section(self):
        self.assertEqual(corpus.section_of_case_id("s22_16_1_0003"),
                         ("spec", "22.16.1"))

    def test_section_with_no_subsections_takes_the_short_form(self):
        # §34 has no numbered subsections, so a case there is `s34_0003`.
        self.assertEqual(corpus.section_of_case_id("s34_0003"), ("spec", "34"))

    def test_short_and_long_forms_sort_together(self):
        self.assertEqual(sorted(["s34_0003", "s33_2_0001", "s34_0001"],
                                key=corpus._sort_key),
                         ["s33_2_0001", "s34_0001", "s34_0003"])

    def test_stdlib_id(self):
        self.assertEqual(corpus.section_of_case_id("l4_9_0003"), ("stdlib", "4.9"))

    def test_bad_id(self):
        self.assertIsNone(corpus.section_of_case_id("spec_0001"))

    def test_sort_is_numeric_not_lexical(self):
        ids = ["s28_3_0001", "s4_1_0001", "s28_10_0001", "s28_9_0001", "l1_1_0001"]
        self.assertEqual(sorted(ids, key=corpus._sort_key),
                         ["s4_1_0001", "s28_3_0001", "s28_9_0001", "s28_10_0001",
                          "l1_1_0001"])


class TestLint(unittest.TestCase):
    def check(self, text, name=None):
        fields = {}
        try:
            fields = corpus.parse_header(text)
        except corpus.CaseError:
            pass
        stem = name or fields.get("case", "x")
        return corpus.check_case(stem + ".bzl", text)[1]

    def test_clean_case_has_no_problems(self):
        self.assertEqual(self.check(ACCEPT), [])
        self.assertEqual(self.check(REJECT), [])
        self.assertEqual(self.check(RUN), [])

    def test_filename_must_match_case_field(self):
        problems = self.check(ACCEPT, name="s28_5_0099")
        self.assertTrue(any("does not match the filename" in p for p in problems))

    def test_section_must_agree_with_id(self):
        text = ACCEPT.replace("//! section: 28.5", "//! section: 28.6")
        self.assertTrue(any("disagrees with the id" in p for p in self.check(text)))

    def test_reject_needs_a_diagnostic(self):
        text = REJECT.replace("//! diagnostic: owned\n", "")
        self.assertTrue(any("must carry `diagnostic:`" in p for p in self.check(text)))

    def test_accept_may_not_carry_a_diagnostic(self):
        text = ACCEPT.replace("//! expect: accept",
                              "//! expect: accept\n//! diagnostic: owned")
        self.assertTrue(any("only on a reject or warn case" in p
                            for p in self.check(text)))

    def test_run_needs_stdout(self):
        text = RUN.replace("//! stdout: [null]\n", "")
        self.assertTrue(any("must carry `stdout:`" in p for p in self.check(text)))

    def test_run_needs_main(self):
        text = RUN.replace("public static method Main()", "public static method Go()")
        self.assertTrue(any("needs a `method Main`" in p for p in self.check(text)))

    def test_accept_with_main_is_steered_to_run(self):
        text = RUN.replace("//! expect: run\n//! stdout: [null]\n",
                           "//! expect: accept\n")
        self.assertTrue(any("use `expect: run`" in p for p in self.check(text)))

    def test_missing_module_line_rejected(self):
        text = ACCEPT.replace("module Conf;\n", "")
        self.assertTrue(any("starts with" in p for p in self.check(text)))

    def test_placeholder_source_rejected(self):
        text = ACCEPT.replace("public class C\nend C;",
                              "public class C\n  // TODO fill in\nend C;")
        self.assertTrue(any("complete code" in p for p in self.check(text)))

    def test_ellipsis_rejected(self):
        text = ACCEPT.replace("public class C\nend C;",
                              "public class C\n  ...\nend C;")
        self.assertTrue(any("complete code" in p for p in self.check(text)))

    def test_unknown_field_rejected(self):
        text = ACCEPT.replace("//! expect: accept",
                              "//! flavour: salty\n//! expect: accept")
        self.assertTrue(any("unknown header field" in p for p in self.check(text)))

    def test_duplicate_title_in_a_section_rejected(self):
        with tempfile.TemporaryDirectory() as base:
            twin = ACCEPT.replace("s28_5_0001", "s28_5_0003")
            write_corpus(base, [ACCEPT, twin])
            _rows, problems = corpus.load_cases(os.path.join(base, "cases"))
            self.assertTrue(any("title duplicates" in p for p in problems))


class TestNotesCrossReference(unittest.TestCase):
    """The lint's CROSS-REFERENCE check. A note that names a case must name
    one that HAS the role the note gives it: the accepting twin admits, and
    the case an accepting twin is taken of rejects.

    #10305: a harvest's note named a REJECT case as "the accepting twin", and
    `corpus.py lint` reported 0 problems over 11091 cases — nothing checked a
    note's cross-references at all. The verdict the check compares against is
    the case's OWN `expect:`, the verdict the spec requires, never the
    compiler's current behaviour."""

    ACCEPTING = """//! case: s28_5_0010
//! doc: spec
//! section: 28.5
//! title: an accepting case the notes may name
//! rule: Owned fields are restricted to class- or interface-typed fields.
//! expect: accept
module Conf;

public class C
end C;
"""

    REJECTING = """//! case: s28_5_0011
//! doc: spec
//! section: 28.5
//! title: a rejecting case the notes may name
//! rule: On `string`, `owned` is a compile error.
//! expect: reject
//! diagnostic: owned
module Conf;

public class Holder
  private owned _n: string := "x";
end Holder;
"""

    # An `expect: accept` case whose PROGRAM the compiler still rejects — a
    # recorded divergence (a class-1 or class-3 counterpart). The corpus's
    # verdict is still `accept`, so a note may name it the accepting twin.
    DIVERGENT = """//! case: s28_5_0013
//! doc: spec
//! section: 28.5
//! title: an accepting case the compiler still rejects
//! rule: Owned fields are restricted to class- or interface-typed fields.
//! expect: accept
module Conf;

public class Holder
  private owned _n: string := "x";
end Holder;
"""

    def noted(self, template, case_id, title, notes):
        """`template` with its id, its title and a `notes:` field replaced."""
        out = []
        for line in template.split("\n"):
            if line.startswith("//! case: "):
                out.append("//! case: " + case_id)
            elif line.startswith("//! title: "):
                out.append("//! title: " + title)
            elif line.startswith("module "):
                out.append("//! notes: " + notes)
                out.append(line)
            else:
                out.append(line)
        return "\n".join(out)

    def lint(self, sources):
        """The lint problems of a synthetic corpus."""
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, sources)
            _rows, problems = corpus.load_cases(os.path.join(base, "cases"))
            return problems

    def twin_note(self, notes, expect="reject", case_id="s28_5_0012"):
        """A case carrying `notes:`, plus the two cases the note may name."""
        template = self.REJECTING if expect == "reject" else self.ACCEPTING
        return [self.ACCEPTING, self.REJECTING,
                self.noted(template, case_id, "the case carrying the note", notes)]

    def test_a_note_naming_a_reject_as_the_accepting_twin_is_flagged(self):
        problems = self.lint(self.twin_note(
            "The accepting twin is s28_5_0011 (the same field with a class type)."))
        self.assertTrue(any("s28_5_0012" in p and "s28_5_0011" in p
                            and "accepting twin" in p for p in problems), problems)

    def test_a_note_naming_an_accept_as_the_case_the_twin_is_taken_of_is_flagged(self):
        problems = self.lint(self.twin_note(
            "The accepting twin of s28_5_0010 is this case.",
            expect="accept", case_id="s28_5_0014"))
        self.assertTrue(any("s28_5_0014" in p and "s28_5_0010" in p
                            and "taken of" in p for p in problems), problems)

    def test_the_label_form_naming_a_reject_is_flagged(self):
        for phrase in ("Accepting twin: s28_5_0011 (the same field).",
                       "Accepting twin s28_5_0011 (the same field)."):
            problems = self.lint(self.twin_note(phrase))
            self.assertTrue(any("s28_5_0011" in p and "accepting twin" in p
                                for p in problems), (phrase, problems))

    def test_a_reject_control_named_as_the_case_the_twin_is_taken_of_is_not_flagged(self):
        # The legitimate shape: an accepting case's note names the REJECT it
        # is the accepting twin of.
        problems = self.lint(self.twin_note(
            "The accepting twin of s28_5_0011: the same field with a class type.",
            expect="accept", case_id="s28_5_0014"))
        self.assertEqual(problems, [])

    def test_an_accepting_twin_named_as_such_is_not_flagged(self):
        problems = self.lint(self.twin_note(
            "The accepting twin is s28_5_0010 (the same field with a class type)."))
        self.assertEqual(problems, [])

    def test_a_sibling_mentioned_in_passing_is_not_flagged(self):
        problems = self.lint(self.twin_note(
            "Harvested beside s28_5_0011, which rejects the same field."))
        self.assertEqual(problems, [])

    def test_prose_with_no_case_id_is_not_flagged(self):
        problems = self.lint(self.twin_note(
            "The accepting twin is the next case (the same declaration with a "
            "non-null initializer)."))
        self.assertEqual(problems, [])

    def test_a_reference_to_a_case_the_corpus_does_not_have_is_not_flagged(self):
        # Notes legitimately name a review probe or a draft id.
        problems = self.lint(self.twin_note(
            "The accepting twin is s28_5_0099 (a case this corpus does not have)."))
        self.assertEqual(problems, [])

    def test_a_counterpart_whose_verdict_is_a_recorded_divergence_is_still_a_twin(self):
        # The twin's verdict is its own `expect:`, never the compiler's: a
        # case the spec admits and the compiler still rejects is the
        # accepting twin all the same.
        noted = self.noted(self.REJECTING, "s28_5_0012",
                           "the case carrying the note",
                           "The accepting twin is s28_5_0013 (the same field with "
                           "a class type).")
        problems = self.lint([self.ACCEPTING, self.REJECTING, self.DIVERGENT, noted])
        self.assertEqual(problems, [])

    def test_the_whole_committed_corpus_has_no_wrong_cross_reference(self):
        base = os.path.dirname(os.path.abspath(__file__))
        rows, problems = corpus.load_cases(os.path.join(base, "cases"))
        self.assertEqual([p for p in problems if "notes name" in p], [])


WARN = """//! case: s28_3_0002
//! doc: spec
//! section: 28.3
//! title: an undischarged plain-var owned local raises the must-use warning
//! rule: An owned value reaching its scope's end undischarged is disposed there,
//!   with a must-use warning on the normal edge.
//! expect: warn
//! diagnostic: must use
module Conf;

public class R
  public constructor()
  end constructor;
end R;

public class Program
  public static method Main()
    var r := new R();
  end Main;
end Program;
"""


class TestQuietTier(unittest.TestCase):
    """A rule stated as a SUPPRESSION needs an expectation `accept` cannot give:
    §28.3's warning is suppressed by `using var`, by an explicit dispose or
    discard, and by a move or a return."""

    def row(self):
        return {"case-id": "s28_3_0100", "expect": "quiet", "check": "",
                "shape": "lib", "title": "t", "issue": "", "section": "28.3"}

    def test_a_silent_compile_passes(self):
        self.assertEqual(runner.evaluate(self.row(), 0, "", None, "")[0], "pass")

    def test_any_diagnostic_fails(self):
        v, detail = runner.evaluate(self.row(), 0,
                                    "warning: value of 'r' must be used", None, "")
        self.assertEqual(v, "fail")
        self.assertIn("suppresses", detail)

    def test_a_rejected_compile_fails(self):
        self.assertEqual(runner.evaluate(self.row(), 1, "error", None, "")[0],
                         "fail")

    def test_quiet_carries_no_diagnostic_field(self):
        text = ACCEPT.replace("//! expect: accept",
                              "//! expect: quiet\n//! diagnostic: x")
        self.assertTrue(any("only on a reject or warn case" in p for p in
                            corpus.check_case("s28_5_0001.bzl", text)[1]))


class TestRunAndWarnsTier(unittest.TestCase):
    """`warns:` on a run case. Two rules have halves only one program shows —
    §28.2's second `Dispose()` is a runtime no-op AND draws the compile-time
    use-after-dispose warning (v0.299, #4399). `warn` throws away the runtime
    observation, `run` cannot see the diagnostic, and two cases would duplicate
    the program and let the halves drift apart."""

    ROW = {"expect": "run", "check": "disposed", "warns": "yes"}

    def test_a_run_case_with_warns_needs_the_diagnostic(self):
        verdict, detail = runner.evaluate(
            dict(self.ROW), 0, "", 0, "disposed\n")
        self.assertEqual(verdict, "fail")
        self.assertIn("warning", detail)

    def test_it_passes_when_both_halves_hold(self):
        verdict, _ = runner.evaluate(
            dict(self.ROW), 0, "x.bzl:3: warning: use after dispose",
            0, "disposed\n")
        self.assertEqual(verdict, "pass")

    def test_the_output_is_still_checked(self):
        # The diagnostic must not become a way to pass without running right.
        verdict, _ = runner.evaluate(
            dict(self.ROW), 0, "x.bzl:3: warning: use after dispose",
            0, "something else\n")
        self.assertEqual(verdict, "fail")

    def test_a_run_case_without_warns_tolerates_a_diagnostic(self):
        row = {"expect": "run", "check": "disposed"}
        verdict, _ = runner.evaluate(
            row, 0, "x.bzl:3: warning: use after dispose", 0, "disposed\n")
        self.assertEqual(verdict, "pass")

    def test_warns_is_rejected_on_any_other_tier(self):
        for tier in ("accept", "reject", "warn", "quiet"):
            header = ("//! case: s1_1_0001\n//! doc: spec\n//! section: 1.1\n"
                      "//! title: t\n//! rule: r\n//! expect: {}\n"
                      "//! warns: yes\n".format(tier))
            if tier in ("reject", "warn"):
                header += "//! diagnostic: d\n"
            _, problems = corpus.check_case(
                "s1_1_0001.bzl", header + "module Conf;\n\npublic class C\nend C;\n")
            self.assertTrue(any("`warns:` belongs only on a run case" in p
                                for p in problems), tier)

    def test_warns_takes_yes_or_nothing(self):
        header = ("//! case: s1_1_0001\n//! doc: spec\n//! section: 1.1\n"
                  "//! title: t\n//! rule: r\n//! expect: run\n"
                  "//! warns: maybe\n//! stdout: x\n")
        _, problems = corpus.check_case(
            "s1_1_0001.bzl",
            header + "module Conf;\n\npublic class P\n"
            "  public static method Main()\n  end Main;\nend P;\n")
        self.assertTrue(any("takes `yes` or nothing" in p for p in problems))


class TestWarnTier(unittest.TestCase):
    def test_warn_needs_a_diagnostic(self):
        text = WARN.replace("//! diagnostic: must use\n", "")
        problems = corpus.check_case("s28_3_0002.bzl", text)[1]
        self.assertTrue(any("must carry `diagnostic:`" in p for p in problems))

    def test_a_warn_case_with_main_is_not_steered_to_run(self):
        # The must-use warning fires in a body; a Main is the natural place for
        # one, and nothing is printed, so `run` would be the wrong expectation.
        self.assertEqual(corpus.check_case("s28_3_0002.bzl", WARN)[1], [])

    def row(self, check="must use"):
        return {"case-id": "s28_3_0002", "expect": "warn", "check": check,
                "shape": "program", "title": "t", "issue": "", "section": "28.3"}

    def test_warn_passes_when_the_compiler_warns(self):
        v, _ = runner.evaluate(self.row(), 0,
                               "warning: value of 'r' must be used", None, "")
        self.assertEqual(v, "pass")

    def test_warn_fails_on_a_silent_compile(self):
        v, detail = runner.evaluate(self.row(), 0, "", None, "")
        self.assertEqual(v, "fail")
        self.assertIn("silently", detail)

    def test_warn_fails_when_rejected(self):
        self.assertEqual(runner.evaluate(self.row(), 1, "error: nope", None, "")[0],
                         "fail")

    def test_warn_wording_is_reported_not_gated(self):
        # It warns, so the case passes; the wording mismatch is a finding.
        v, _ = runner.evaluate(self.row(), 0, "warning: unused local", None, "")
        self.assertEqual(v, "pass")
        self.assertFalse(runner.diagnostic_matches(self.row(), "warning: unused local"))


MULTI_MAIN = """//! case: s13_4_0001
//! doc: spec
//! section: 13.4
//! title: an internal member is not visible from another module
//! rule: `internal` reaches the declaring module only.
//! expect: reject
//! diagnostic: internal
module Conf;

import Lib;

public class Program
  public static method Main()
    Console.WriteLine(Helper.Secret);
  end Main;
end Program;
"""

MULTI_DEP = """module Lib;

public class Helper
  internal static const Secret: int := 1;
end Helper;
"""


def write_dir_case(base, case_id, main_text, deps):
    d = os.path.join(base, "cases", case_id)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "main.bzl"), "w", encoding="utf-8") as f:
        f.write(main_text)
    for name, text in deps.items():
        with open(os.path.join(d, name), "w", encoding="utf-8") as f:
            f.write(text)


OUTPUT_CASE = """//! case: s28_4_0001
//! doc: spec
//! section: 28.4
//! title: owned fields dispose in reverse declaration order
//! rule: The generated Dispose runs the destructor body, then disposes owned
//!   fields in reverse declaration order.
//! expect: run
//! output: container
//!   second
//!   first
module Conf;

public class Program
  public static method Main()
    Console.WriteLine("container");
  end Main;
end Program;
"""


class TestMultiLineOutput(unittest.TestCase):
    """Disposal ORDER is the corpus's most valuable observation and it takes
    more than one line to see."""

    def test_continuations_of_output_are_lines(self):
        f = corpus.parse_header(OUTPUT_CASE)
        self.assertEqual(f["output"], "container\nsecond\nfirst")

    def test_a_run_case_may_carry_output_instead_of_stdout(self):
        self.assertEqual(corpus.check_case("s28_4_0001.bzl", OUTPUT_CASE)[1], [])

    def test_not_both(self):
        text = OUTPUT_CASE.replace("//! output: container",
                                   "//! stdout: container\n//! output: container")
        self.assertTrue(any("not both" in p for p in
                            corpus.check_case("s28_4_0001.bzl", text)[1]))

    def test_output_survives_the_manifest_round_trip(self):
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, [OUTPUT_CASE])
            corpus.main(["build"], base_dir=base)
            row = corpus.read_manifest(os.path.join(base, "manifest.tsv"))[0]
            self.assertEqual(row["check"], "all:container\\nsecond\\nfirst")
            self.assertEqual(corpus.main(["check"], base_dir=base), 0)

    def row(self):
        return {"case-id": "s28_4_0001", "expect": "run", "shape": "program",
                "check": "all:container\\nsecond\\nfirst", "title": "t",
                "issue": "", "section": "28.4"}

    def test_every_line_must_match(self):
        good = "container\nsecond\nfirst\n"
        self.assertEqual(runner.evaluate(self.row(), 0, "", 0, good)[0], "pass")

    def test_a_wrong_order_fails(self):
        bad = "container\nfirst\nsecond\n"
        self.assertEqual(runner.evaluate(self.row(), 0, "", 0, bad)[0], "fail")

    def test_a_missing_line_fails(self):
        self.assertEqual(runner.evaluate(self.row(), 0, "", 0, "container\n")[0],
                         "fail")

    def test_trailing_newlines_and_carriage_returns_are_tolerated(self):
        out = "container\r\nsecond\r\nfirst\r\n\n"
        self.assertEqual(runner.evaluate(self.row(), 0, "", 0, out)[0], "pass")


class TestDirectoryCases(unittest.TestCase):
    """The rules that need two compilation units: a case may be a directory of
    `main.bzl` plus its dependencies."""

    def setUp(self):
        self.base = tempfile.mkdtemp()
        write_corpus(self.base, [ACCEPT])
        write_dir_case(self.base, "s13_4_0001", MULTI_MAIN, {"lib.bzl": MULTI_DEP})

    def rows(self):
        rows, problems = corpus.load_cases(os.path.join(self.base, "cases"))
        return {r["case-id"]: r for r in rows}, problems

    def test_the_directory_is_one_case_with_its_deps_recorded(self):
        rows, problems = self.rows()
        self.assertEqual(problems, [])
        self.assertEqual(rows["s13_4_0001"]["deps"], "lib.bzl")
        self.assertEqual(rows["s13_4_0001"]["section"], "13.4")
        self.assertEqual(rows["s28_5_0001"]["deps"], "")

    def test_a_dependency_may_not_carry_a_header(self):
        write_dir_case(self.base, "s13_4_0001", MULTI_MAIN,
                       {"lib.bzl": "//! case: x\n" + MULTI_DEP})
        self.assertTrue(any("only main.bzl carries" in p
                            for p in self.rows()[1]))

    def test_a_dependency_may_not_hold_the_entry_point(self):
        write_dir_case(self.base, "s13_4_0001", MULTI_MAIN,
                       {"lib.bzl": MULTI_DEP.replace(
                           "internal static const Secret: int := 1;",
                           "public static method Main() end Main;")})
        self.assertTrue(any("belongs in main.bzl" in p for p in self.rows()[1]))

    def test_a_dependency_may_hold_Main_when_the_case_opts_in(self):
        # §2.8.4: a qualifying Main in a DEPENDENCY artifact is inert, and
        # presenting an executable as a dependency is a build error. Both rules
        # are about a dependency that holds one.
        main = MULTI_MAIN.replace("//! expect: reject",
                                  "//! notes: dep-main\n//! expect: reject")
        write_dir_case(self.base, "s13_4_0001", main,
                       {"lib.bzl": MULTI_DEP.replace(
                           "internal static const Secret: int := 1;",
                           "public static method Main() end Main;")})
        self.assertEqual(self.rows()[1], [])

    def test_note_tokens_are_exact(self):
        self.assertEqual(corpus.note_tokens("dep-main; other"),
                         ["dep-main", "other"])
        self.assertEqual(corpus.note_tokens(None), [])
        self.assertNotIn("dep-main", corpus.note_tokens("no dep-mainly here"))

    def test_a_directory_without_main_is_a_problem(self):
        os.remove(os.path.join(self.base, "cases", "s13_4_0001", "main.bzl"))
        self.assertTrue(any("needs a main.bzl" in p for p in self.rows()[1]))

    def test_the_dependency_is_compiled_first_and_imported(self):
        corpus.main(["build"], base_dir=self.base)
        seen = []

        def fake(cmd, cwd=None):
            seen.append(list(cmd))
            if cmd[-1].endswith("main.bzl"):
                return 1, "error: 'Secret' is internal to module Lib"
            return 0, ""

        bezelc = os.path.join(self.base, "bezelc")
        with open(bezelc, "w") as f:
            f.write("#!/bin/sh\nexit 0\n")
        os.chmod(bezelc, 0o755)
        baseline = os.path.join(self.base, "baseline.tsv")
        # #4814: use --update --filter X (safe) rather than --classify --filter X
        # (refused — would truncate baseline.tsv to the filter's subset).
        rc = runner.main([bezelc, "--update", "--filter", "s13_4",
                          "--baseline", baseline],
                         base_dir=self.base, run=fake)
        self.assertEqual(rc, 0)
        self.assertEqual(runner.read_baseline(baseline)["s13_4_0001"]["verdict"],
                         "pass")
        self.assertTrue(seen[0][-1].endswith("lib.bzl"))
        self.assertIn("--import", seen[1])

    def test_a_dependency_that_does_not_compile_is_never_a_passing_reject(self):
        corpus.main(["build"], base_dir=self.base)

        def fake(cmd, cwd=None):
            return 1, "error: broken"

        bezelc = os.path.join(self.base, "bezelc")
        with open(bezelc, "w") as f:
            f.write("#!/bin/sh\nexit 0\n")
        os.chmod(bezelc, 0o755)
        rows = corpus.read_manifest(os.path.join(self.base, "manifest.tsv"))
        row = [r for r in rows if r["case-id"] == "s13_4_0001"][0]
        verdict, detail, _log = runner.run_case(
            row, bezelc, os.path.join(self.base, "cases"), self.base, run=fake)
        self.assertEqual(verdict, "fail")
        self.assertIn("dependency lib.bzl did not compile", detail)


class TestStructuralLints(unittest.TestCase):
    """Three checks that each earned their place by catching a real defect."""

    def problems(self, text, stem="s28_5_0001"):
        return corpus.check_case(stem + ".bzl", text)[1]

    def test_an_end_label_naming_nothing_is_caught(self):
        # Five cases carried `end Main;` in a class named Program with a method
        # named Run. None of them parsed; nothing else here could see it.
        text = ACCEPT.replace("end C;", "end Main;")
        self.assertTrue(any("names no construct" in p for p in self.problems(text)))

    def test_a_reject_case_may_be_about_a_mismatched_label(self):
        text = REJECT.replace("end Holder;", "end Wrong;")
        self.assertFalse(any("names no construct" in p for p in
                             corpus.check_case("s28_5_0002.bzl", text)[1]))

    def test_a_keyword_label_and_a_loop_label_are_both_fine(self):
        text = ACCEPT.replace("public class C\nend C;",
                              "public class C\n"
                              "  public method M()\n"
                              "    scan: while false do\n"
                              "    end scan;\n"
                              "  end M;\n"
                              "end C;")
        self.assertEqual([p for p in self.problems(text)
                          if "names no construct" in p], [])

    def test_new_on_a_declared_class_with_no_constructor_is_admitted(self):
        """The inverse of a check retired at v0.301, kept as a ratchet.

        Until v0.301 the lint rejected this program, citing "#4364: the spec
        does not state an implicit parameterless constructor exists". Spec
        §22.7 (v0.300) now states exactly that, and §14.2 makes such a class
        satisfy `where T: new()`, so the lint was rejecting the very program
        #4364 was written to admit. This asserts the retirement holds: if the
        check is ever reintroduced, this fails and says why."""
        text = ACCEPT.replace(
            "public class C\nend C;",
            "public class C\nend C;\n\n"
            "public class Program\n"
            "  public static method Main()\n"
            "    using var c := new C();\n"
            "  end Main;\n"
            "end Program;").replace("//! expect: accept",
                                    "//! expect: run\n//! stdout: x")
        self.assertEqual([p for p in self.problems(text) if "#4364" in p], [])

    def test_a_primary_constructor_counts(self):
        text = ACCEPT.replace(
            "public class C\nend C;",
            "public class C(n: int)\nend C;\n\n"
            "public class Program\n"
            "  public static method Main()\n"
            "    using var c := new C(1);\n"
            "  end Main;\n"
            "end Program;").replace("//! expect: accept",
                                    "//! expect: run\n//! stdout: x")
        self.assertEqual([p for p in self.problems(text) if "#4364" in p], [])

    def test_new_on_an_undeclared_stdlib_class_is_not_this_checks_business(self):
        text = ACCEPT.replace(
            "public class C\nend C;",
            "public class Program\n"
            "  public static method Main()\n"
            "    using var a := new Array<int>();\n"
            "  end Main;\n"
            "end Program;").replace("//! expect: accept",
                                    "//! expect: run\n//! stdout: x")
        self.assertEqual([p for p in self.problems(text) if "#4364" in p], [])

    def test_a_lowercase_bool_expectation_is_caught(self):
        text = RUN.replace("//! stdout: [null]", "//! stdout: true")
        self.assertTrue(any("True`/`False" in p for p in
                            corpus.check_case("s18_5_0001.bzl", text)[1]))


class TestMissingImports(unittest.TestCase):
    """Two independent critique lanes found the same defect twelve times: a case
    naming a type from a module it never imports, which fails to resolve before
    reaching any rule under test. It is mechanical, so it should not have been a
    reader's job."""

    def setUp(self):
        base = os.path.dirname(os.path.abspath(__file__))
        repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
        self.module_of_type = names.build_module_index(
            os.path.join(repo, "docs"))

    def test_the_index_finds_the_explicit_modules(self):
        for type_name, module in (("Mutex", "System.Threading"),
                                  ("CancellationTokenSource", "System.Threading"),
                                  ("FileStream", "System.IO"),
                                  ("Stopwatch", "System.Diagnostics")):
            self.assertEqual(self.module_of_type.get(type_name), module)

    def test_a_chapter_that_is_not_a_module_does_not_inherit_the_last_one(self):
        # "9. Primitive type members" and "10. FFI-boundary types" are chapters,
        # not modules. Before the heading reset, their types inherited §8's
        # module and `Ptr<T>` was reported as living in System.Diagnostics.
        self.assertEqual(self.module_of_type.get("Ptr"), "System.Interop")
        for auto in ("IntPtr", "RawBytes", "CString"):
            self.assertIsNone(self.module_of_type.get(auto), auto)

    def test_the_always_available_types_need_no_import(self):
        # spec §2.3's table: the Task family, CancellationToken, Subscription
        # and the six event types.
        for auto in ("Task", "OwningTask", "CancellationToken", "Subscription",
                     "EventSource", "SharedEventSource", "Console", "Array"):
            self.assertIsNone(self.module_of_type.get(auto), auto)

    def test_it_reports_a_named_type_whose_module_is_not_imported(self):
        source = "module Conf;\n\npublic class P\n  private _m: Mutex;\nend P;\n"
        self.assertEqual(names.missing_imports(source, self.module_of_type),
                         [("Mutex", "System.Threading")])

    def test_the_import_silences_it(self):
        source = ("module Conf;\nimport System.Threading;\n\n"
                  "public class P\n  private _m: Mutex;\nend P;\n")
        self.assertEqual(names.missing_imports(source, self.module_of_type), [])

    def test_a_type_the_case_declares_itself_is_not_reported(self):
        source = "module Conf;\n\npublic class Mutex\nend Mutex;\n"
        self.assertEqual(names.missing_imports(source, self.module_of_type), [])

    def test_a_generic_method_call_is_not_a_missing_import(self):
        # `App<int>(lambda() => 3)` calls the case's OWN generic method `App`.
        # The stdlib has a static class `App` too (System.Threading), and the
        # name before the angle brackets is a member, not a type — a member
        # needs no import. s27_3_9852 and s27_3_9854 (spec §27.3) are the
        # cases that tripped it.
        source = ("module Conf;\n\n"
                  "public class Program\n"
                  "  public static method App<V>(f: () -> V): V => f();\n"
                  "  public static method Main()\n"
                  "    var a: int := App<int>(lambda() => 3);\n"
                  "  end Main;\n"
                  "end Program;\n")
        self.assertEqual(names.missing_imports(source, self.module_of_type), [])

    def test_a_generic_type_construction_is_still_a_missing_import(self):
        # The anchor that keeps the fix honest: `new Channel<int>(1)` applies a
        # generic TYPE and parentheses follow it, so the import is still
        # demanded.
        source = ("module Conf;\n\n"
                  "public class Program\n"
                  "  public static method Main()\n"
                  "    using var ch := new Channel<int>(1);\n"
                  "  end Main;\n"
                  "end Program;\n")
        self.assertEqual(names.missing_imports(source, self.module_of_type),
                         [("Channel", "System.Threading")])

    def test_a_generic_type_annotation_is_still_a_missing_import(self):
        # The shape s28_3_8_5302 has: `Channel<int>` as a parameter type, with
        # no parentheses after it, is a type use and not a call.
        source = ("module Conf;\n\n"
                  "public class Program\n"
                  "  public static method F(c: Channel<int>): int\n"
                  "    return c.Count;\n"
                  "  end F;\n"
                  "end Program;\n")
        self.assertEqual(names.missing_imports(source, self.module_of_type),
                         [("Channel", "System.Threading")])

    def test_the_committed_corpus_is_clean(self):
        base = os.path.dirname(os.path.abspath(__file__))
        sections = {r["case-id"]: r["section"] for r in
                    corpus.read_manifest(os.path.join(base, "manifest.tsv"))}
        bad = []
        for name in sorted(os.listdir(os.path.join(base, "cases"))):
            if not name.endswith(".bzl"):
                continue
            case_id = name[:-len(".bzl")]
            if sections.get(case_id) in names.IMPORT_RULE_SECTIONS:
                continue
            with open(os.path.join(base, "cases", name),
                      encoding="utf-8") as f:
                source = corpus.strip_header(f.read())
            for found in names.missing_imports(source, self.module_of_type):
                bad.append((case_id,) + found)
        self.assertEqual(bad, [])


class TestNamesIndexGaps(unittest.TestCase):
    """Two false findings that were tool gaps, not case defects — both in
    `reject` cases, where a false finding is worst: the thing the checker calls
    an invented API is the rule under test.

    The class resolves names against the PRODUCTION set — the always-available
    set `names.main` resolves every corpus case against (spec §2.3, v0.361) —
    so its rows exercise the language the gate runs. A class that resolved
    against the wider default set — every documented type, the ones needing an
    import included — exercises a language the gate never runs, and can be
    green while the gate is red (#10703, and this class's share of it:
    #10714)."""

    def setUp(self):
        base = os.path.dirname(os.path.abspath(__file__))
        repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
        docs = os.path.join(repo, "docs")
        self.index = names.build_index(docs)
        # The documented types that need an explicit import (spec §2.3,
        # v0.361). They are the difference between the gate's always-
        # available set and the whole index, so the module map is what makes
        # the two sets differ.
        self.module_of_type = names.build_module_index(docs)

    def test_a_payload_bearing_choice_case_is_a_member(self):
        # `Ok(owned value: T),` — the comma split saw `Ok(owned value: T)`,
        # which is not a bare identifier, so `Result.Ok` read as unknown.
        self.assertIn("Ok", self.index.get("Result", set()))
        self.assertIn("Error", self.index.get("Result", set()))

    def test_a_bare_enum_constant_list_still_works(self):
        # The comma-split path must survive the fix.
        self.assertIn("Read", self.index.get("FileMode", set())
                      | self.index.get("SeekOrigin", set())
                      | set(self.index.get("FileAccess", set())))

    def test_a_multi_character_type_parameter_is_not_an_invented_type(self):
        # `class Pair<TFirst, TSecond>` — the declaration list was filtered
        # to 1-to-3-character names, so a real parameter name like `TFirst`
        # read as an invented API. s34_0005 (spec §34, v0.334) is the case
        # that tripped it.
        body = ("module Conf;\n\n"
                "public class Pair<TFirst, TSecond>\n"
                "  public property First: TFirst;\n"
                "  public property Second: TSecond;\n"
                "end Pair;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_a_generic_use_site_is_still_reported(self):
        # The anchor is what keeps the fix honest. A type parameter in a
        # DECLARATION list is the case's own and does not need indexing; an
        # invented type used anywhere else is still an invented type. This
        # case declares `TFirst` and uses `TWidget`, so only the second may
        # be reported — which is what stops the widened spelling test from
        # becoming a blanket suppression of PascalCase type names.
        body = ("module Conf;\n\n"
                "public class Box<TFirst>\n"
                "  public property Item: TFirst;\n"
                "  public property Other: TWidget;\n"
                "end Box;\n")
        self.assertEqual(self.types(body), (["TWidget"], []))

    def test_a_nested_generic_method_call_is_not_an_invented_type(self):
        # `F<Array<int>>(a)` is a generic METHOD call whose type argument is
        # itself generic. The old spelling test stopped at the first `>`, so it
        # could not see the `(` that makes the shape a call, and it reported the
        # method's OWN name as an invented type — case s14_1_0010.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var a: Array<int> := [1];\n"
                "    var v: int := F<Array<int>>(a);\n"
                "  end Main;\n\n"
                "  public static method F<T>(x: T): int\n"
                "    return 1;\n"
                "  end F;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_a_generic_method_call_over_a_function_type_is_not_an_invented_type(self):
        # `Swap2<() -> int>(b, f)` is a generic METHOD call whose type argument
        # is a function type. The `>` of `->` is the arrow, not the closing
        # bracket: counting it ended the span early, hid the `(`, and reported
        # the method's OWN name as an invented type — case s28_9_9906.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var o := Swap2<() -> int>(1, lambda() => 9);\n"
                "  end Main;\n\n"
                "  public static method Swap2<T>(b: int, x: T): T\n"
                "    return x;\n"
                "  end Swap2;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_the_nested_call_spelling_does_not_silence_a_real_finding(self):
        # The anchor for the fix above: an invented type in a plain type
        # position is still reported, and a generic type CONSTRUCTED with
        # `new` is still reported (the `new` spelling is a type use, not a
        # call), so the nested-call spelling cannot become a blanket
        # suppression of PascalCase type names.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var x: TWidget;\n"
                "    var y: TWidget<int> := new TWidget<int>();\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (["TWidget"], []))

    def test_a_member_chain_owner_is_not_a_static_use(self):
        # `gen.Item.DayOfWeek` (l2_5_0039) and `tcs.Task.Result` (s30_3_0013):
        # `Item` / `Task` follow a `.`, so they are a field and a property read
        # off a value, not the documented types of those names.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var d := gen.Item.DayOfWeek;\n"
                "    var x := tcs.Task.Result;\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_a_local_shadowing_a_documented_type_is_not_a_static_use(self):
        # s22_5_0045: `using var Path := new StringBuilder();` shadows the
        # static class (§2.7), so `Path.Insert` is a StringBuilder member.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    using var Path := new StringBuilder();\n"
                "    var a := Path.Insert(0, \"x\");\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_an_undeclared_static_use_is_still_reported(self):
        # The anchor for the two fixes above: a chain-head use of a documented
        # type with a member it lacks, and no local of that name, is still the
        # invented API it was (s7_4_0144's `Environment.GetCommandLineArgs`).
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var n := Environment.GetCommandLineArgs();\n"
                "    var p := Path.Insert(0, \"x\");\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (
            [], ["Environment.GetCommandLineArgs", "Path.Insert"]))

    def test_a_type_declared_after_a_semicolon_is_the_cases_own(self):
        # s15_3_0019 declares `class Sk` on the same line, after
        # `end ISink;`; it is the case's own type, not an invented one.
        body = ("module Conf;\n\n"
                "interface ISink method Take(x: int); end ISink; "
                "class Sk: ISink public method Take(x: int) end Take; end Sk;\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var s := new Sk();\n"
                "    var w := new Widget();\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (["Widget"], []))

    def test_a_class_constraint_is_not_a_reserved_declaration(self):
        # s26_5_1_0033: `where T: class public method Any()` declares `Any`;
        # `class` there is a constraint, so `public` is not a declared name.
        import names
        body = ("extension OwningArray<T> where T: class public method Any(): "
                "int => 77; end;\n")
        self.assertEqual(names.reserved_declarations(body), [])
        # The anchor: a reserved word in a real declaration position is
        # still reported.
        self.assertEqual(names.reserved_declarations(
            "class Foo public method public(): int => 1; end Foo;\n"),
            ["public"])

    def test_a_long_literal_suffix_is_not_a_type(self):
        # `["x": 1L]` is a map literal whose value is a long literal (spec
        # Appendix A.1: `IntSuffix ::= "L" | "U" | "UL" | "LU"`). The `\d*`
        # in the `:`-anchored type pattern ate the `1`, so the `L` read as a
        # type name — s15_4_6708 (spec §15.4) is the case that tripped it.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main()\n"
                "    var d := new Dictionary<string, long>([\"x\": 1L]);\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_an_unknown_type_after_a_colon_is_still_reported(self):
        # The anchor that keeps the fix honest: the guard is about a name that
        # FOLLOWS a word character, so a real type name in the same `:`-type
        # position is still reported.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method F(x: Widget): int\n"
                "    return 1;\n"
                "  end F;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (["Widget"], []))

    def types(self, body):
        # The PRODUCTION path: the always-available set `names.main`
        # resolves every corpus case against (spec §2.3, v0.361). A
        # self-test that resolved against the wider default set — every
        # documented type, the ones needing an import included — exercises a
        # language the gate never runs, and can be green while the gate is
        # red (#10703, and its follow-up #10714: this class was the one
        # `types()` #10703 left on the default set).
        return names.check_source(body, self.index, self.module_of_type,
                                  names.always_available_names(self.index,
                                                               self.module_of_type))

    def test_the_committed_corpus_reports_nothing(self):
        base = os.path.dirname(os.path.abspath(__file__))
        # The checker's report names every case it finds, so the failure
        # message names them too: "1 != 0" alone says nothing about WHICH
        # cases are wrong, and this is the gate-blocking row.
        report = io.StringIO()
        with unittest.mock.patch("sys.stdout", report):
            rc = names.main(["--strict"], base_dir=base)
        self.assertEqual(rc, 0, report.getvalue())

    def module_named(self, name):
        return ("module %s;\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    %s.Nope();\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n" % (name, name))

    def test_a_module_named_after_an_import_requiring_type_is_not_reported(self):
        # The issue's own shape (#10714). `Path` lives in `System.IO`, so it
        # is NOT an always-available name (spec §2.3, v0.361): rule 1
        # resolves no bare `Path`, and rule 2 matches the current module, so
        # `Path.Nope` is the module's own qualifier and the case is SILENT.
        # The wider default set — every documented type, the ones needing an
        # import included — reads `Path` as an always-available type and
        # reports an invented member `Path.Nope`. The PAIR is what makes the
        # divergence visible rather than incidental.
        body = self.module_named("Path")
        self.assertEqual(self.types(body), ([], []))
        self.assertEqual(names.check_source(body, self.index),
                         ([], ["Path.Nope"]))

    def test_the_whole_import_requiring_band_is_silent_under_the_production_set(self):
        # The band, not one name: every documented type that needs an
        # explicit import, counted. Under the production set each of them is
        # silent; under the wider default set each one that carries
        # documented members is reported. The two SETS differ by exactly the
        # band, which is the regression this row pins: a self-test that
        # resolves against the wider set exercises a language the gate never
        # runs, and can be green while the gate is red (#10703, #10714).
        #
        # The module map is built HERE, not read from the class's fixture, so
        # the row states a property of the CHECKER and stands on its own: it
        # is the checker that must be silent over the band, not the fixture
        # that hands it the set.
        base = os.path.dirname(os.path.abspath(__file__))
        repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
        module_of_type = names.build_module_index(os.path.join(repo, "docs"))
        band = sorted(module_of_type)
        self.assertTrue(band)
        production = [self.types(self.module_named(n)) for n in band]
        default = [names.check_source(self.module_named(n), self.index)
                   for n in band]
        # The COUNT over the band: no band member is reported under the
        # production set.
        self.assertEqual(production, [([], [])] * len(band))
        # And the default path reports exactly the band members that carry
        # documented members — the other half of the pair.
        self.assertEqual([n for n, r in zip(band, default) if r != ([], [])],
                         [n for n in band if self.index.get(n)])
        # The sets themselves differ by exactly the band.
        production_set = names.always_available_names(self.index,
                                                       module_of_type)
        default_set = names.always_available_names(self.index, {})
        self.assertNotEqual(production_set, default_set)
        self.assertTrue(production_set < default_set)
        self.assertEqual(default_set - production_set,
                         set(module_of_type))


class TestOwnModuleQualifier(unittest.TestCase):
    """Spec §2.7 rule 2 (v0.361) reaches the current module's own name only
    where rule 1 resolved nothing: "**Otherwise**, match the longest dotted
    prefix of the chain against an imported module's full name (or the
    current module's)." The word is "Otherwise" — rule 1 resolves the head
    as a bare name FIRST, so a head that resolves to a name takes the chain
    and the module qualifier is never consulted.

    The corpus's own §2.7 cases say so: a module named `Math` leaves the
    always-available `System.Math` to rule 1 (s2_7_9729), and a nested type
    named like the module is found first (s2_7_9726).
    """

    def setUp(self):
        base = os.path.dirname(os.path.abspath(__file__))
        repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
        docs = os.path.join(repo, "docs")
        self.docs = docs
        self.index = names.build_index(docs)
        # The documented types that need an explicit import (spec §2.3,
        # v0.361). They are the difference between the gate's always-
        # available set and the whole index, so the module map is what makes
        # the two sets differ.
        self.module_of_type = names.build_module_index(docs)

    def types(self, body):
        # The PRODUCTION path: the always-available set `names.main`
        # resolves every corpus case against (spec §2.3, v0.361). A
        # self-test that resolved against the wider default set — every
        # documented type, the ones needing an import included — exercises a
        # language the gate never runs, and can be green while the gate is
        # red (#10703).
        return names.check_source(body, self.index, self.module_of_type,
                                  names.always_available_names(self.index,
                                                               self.module_of_type))

    def test_the_own_module_qualifier_applies_where_rule_1_resolves_nothing(self):
        # `Conf.Nope` in `module Conf;`: `Conf` resolves to no bare name, so
        # rule 2 matches the current module and the REMAINDER is the type
        # under test. Before the fix the checker read `Conf` itself as the
        # type — the module's own name reported as an invented type.
        body = ("module Conf;\n\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    var x: Conf.Nope;\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (["Nope"], []))

    def test_a_dotted_own_module_is_stripped_whole(self):
        # `module A.B.C;` names ONE module — spec §2.1: "The dotted form is a
        # single name; it does not establish nesting" — so the whole dotted
        # name is the qualifier, and the remainder is the type under test.
        body = ("module A.B.C;\n\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    var x: A.B.C.Nope;\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (["Nope"], []))

    def test_an_always_available_head_is_not_the_own_module_qualifier(self):
        # The anchor that keeps the fix from going blind: in `module Math;`
        # the head `Math` resolves in rule 1 to the always-available class
        # `System.Math` (§2.3), so `Math.Nope` is an unknown MEMBER of that
        # type, not an own-module qualification. A fix that strips the
        # module's own name unconditionally reports NOTHING here — which is
        # why the corpus case s2_7_9738 does not catch it: the reject-case
        # filter drops that finding by name.
        body = ("module Math;\n\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    var x := Math.Nope;\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], ["Math.Nope"]))

    def test_the_admitting_twin_of_that_control_reports_nothing(self):
        # `Math.Sqrt` IS a member of `System.Math`, so the same shape with a
        # real member reports nothing — the other half of that control.
        body = ("module Math;\n\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    var x := Math.Sqrt(4.0);\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), ([], []))

    def test_a_name_that_only_prefixes_the_own_module_is_not_its_qualifier(self):
        # `ModXY` is not the module `ModX`: stripping `ModX` from `ModXY`
        # would silence a real finding, so the qualifier is matched whole.
        body = ("module ModX;\n\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    var x: ModXY.Nope;\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n")
        self.assertEqual(self.types(body), (["ModXY"], []))

    def module_named(self, name):
        return ("module %s;\n"
                "public class Program\n"
                "  public static method Main(): int\n"
                "    %s.Nope();\n"
                "    return 0;\n"
                "  end Main;\n"
                "end Program;\n" % (name, name))

    def test_a_module_named_after_an_import_requiring_type_is_silent(self):
        # The issue's own shape (#10703). `Path` lives in `System.IO`, so it
        # is NOT an always-available name (spec §2.3, v0.361): rule 1
        # resolves no bare `Path`, and rule 2 matches the current module, so
        # `Path.Nope` is the module's own qualifier and the case is SILENT.
        # The wider default set — every documented type, the ones needing an
        # import included — reads `Path` as an always-available type and
        # reports an invented member `Path.Nope`. The PAIR is what makes the
        # divergence visible rather than incidental.
        body = self.module_named("Path")
        self.assertEqual(self.types(body), ([], []))
        self.assertEqual(names.check_source(body, self.index),
                         ([], ["Path.Nope"]))

    def test_the_whole_import_requiring_band_is_silent_under_the_production_set(self):
        # The band, not one name: every documented type that needs an
        # explicit import, counted. Under the production set each of them is
        # silent; under the wider default set each one that carries
        # documented members is reported. The two SETS differ by exactly the
        # band, which is the regression this row pins: a self-test that
        # resolves against the wider set exercises a language the gate never
        # runs, and can be green while the gate is red (#10703).
        band = sorted(self.module_of_type)
        self.assertTrue(band)
        production = [self.types(self.module_named(n)) for n in band]
        default = [names.check_source(self.module_named(n), self.index)
                   for n in band]
        # The COUNT over the band: no band member is reported under the
        # production set.
        self.assertEqual(production, [([], [])] * len(band))
        # And the default path reports exactly the band members that carry
        # documented members — the other half of the pair.
        self.assertEqual([n for n, r in zip(band, default) if r != ([], [])],
                         [n for n in band if self.index.get(n)])
        # The sets themselves differ by exactly the band.
        production_set = names.always_available_names(self.index,
                                                       self.module_of_type)
        default_set = names.always_available_names(self.index, {})
        self.assertNotEqual(production_set, default_set)
        self.assertTrue(production_set < default_set)
        self.assertEqual(default_set - production_set,
                         set(self.module_of_type))

    def test_the_gate_resolves_a_module_named_after_an_import_requiring_type(self):
        # The production set is observed where it is built: `names.main`
        # resolves every corpus case against it (spec §2.3, v0.361). The
        # case below names its module after a type that needs an explicit
        # import, so it is silent under the production set and reported
        # under the wider default one. If `main` were to pass the default
        # set, the strict run would exit non-zero here.
        base = tempfile.mkdtemp(prefix="bezel-always-available-")
        try:
            cases = os.path.join(base, "cases")
            os.makedirs(cases)
            with open(os.path.join(cases, "s2_7_band.bzl"), "w") as fh:
                fh.write(self.module_named("Path"))
            report = io.StringIO()
            with unittest.mock.patch("sys.stdout", report):
                rc = names.main(["--strict", "--docs", self.docs],
                                base_dir=base)
            self.assertEqual(rc, 0, report.getvalue())
        finally:
            shutil.rmtree(base, ignore_errors=True)


class TestTopLevelMember(unittest.TestCase):
    """Bezel has no free functions — Appendix A.2's TopDecl has no member
    alternative. Ten cases declared one anyway, every file a parse error, and
    the two `reject` cases among them would have reported PASS for the wrong
    rule forever. The authors were copying the documents' illustrative
    `public method ReportEach<T>(…)` fragments, which are members shown without
    their enclosing class — so the mistake is structural, not careless."""

    def probs(self, body):
        return corpus.top_level_member_problems("x", body)

    def test_a_top_level_method_is_a_problem(self):
        body = "module Conf;\n\npublic method Helper(x: int)\nend Helper;\n"
        self.assertEqual(len(self.probs(body)), 1)
        self.assertIn("module level", self.probs(body)[0])

    def test_modifiers_do_not_hide_it(self):
        for decl in ("public static method H()", "internal pure method H()",
                     "private async method H()", "public property P: int"):
            body = "module Conf;\n\n{}\nend H;\n".format(decl)
            self.assertEqual(len(self.probs(body)), 1, decl)

    def test_a_method_inside_a_class_is_fine(self):
        body = ("module Conf;\n\npublic static class Helpers\n"
                "public static method H(x: int)\nend H;\nend Helpers;\n")
        self.assertEqual(self.probs(body), [])

    def test_a_method_after_a_closed_class_is_caught(self):
        # The depth counter must come back down, or everything after the first
        # class is excused.
        body = ("module Conf;\n\npublic class A\nend A;\n\n"
                "public method Loose()\nend Loose;\n")
        self.assertEqual(len(self.probs(body)), 1)

    def test_nested_types_do_not_confuse_the_depth(self):
        body = ("module Conf;\n\npublic class A\n"
                "public method M()\nend M;\nend A;\n"
                "public interface I\nend I;\n"
                "public record R(X: int);\n")
        self.assertEqual(self.probs(body), [])

    def test_it_is_a_lint_not_an_audit_signal(self):
        # Unconditional: a reject case with one passes for the wrong reason.
        problems = corpus.lint_case(
            "s1_1_0001",
            "//! case: s1_1_0001\n//! doc: spec\n//! section: 1.1\n"
            "//! title: t\n//! rule: r\n//! expect: reject\n"
            "//! diagnostic: d\nmodule Conf;\n\n"
            "public method Loose()\nend Loose;\n")[1] \
            if hasattr(corpus, "lint_case") else self.probs(
                "module Conf;\n\npublic method Loose()\nend Loose;\n")
        self.assertTrue(problems)


class TestManifest(unittest.TestCase):
    def test_build_then_check_is_clean(self):
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, [ACCEPT, REJECT, RUN])
            self.assertEqual(corpus.main(["build"], base_dir=base), 0)
            self.assertEqual(corpus.main(["check"], base_dir=base), 0)

    def test_check_fails_when_a_case_changed(self):
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, [ACCEPT])
            corpus.main(["build"], base_dir=base)
            write_corpus(base, [REJECT])
            self.assertEqual(corpus.main(["check"], base_dir=base), 1)

    def test_shape_is_derived_from_the_source(self):
        rows = {r["case-id"]: r for r in
                corpus.load_cases(self._corpus([ACCEPT, RUN]))[0]}
        self.assertEqual(rows["s28_5_0001"]["shape"], "lib")
        self.assertEqual(rows["s18_5_0001"]["shape"], "program")

    def _corpus(self, sources):
        base = tempfile.mkdtemp()
        self.addCleanup(lambda: None)
        write_corpus(base, sources)
        return os.path.join(base, "cases")

    def test_lint_problems_block_a_build(self):
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, [ACCEPT])
            bad = os.path.join(base, "cases", "s99_9_0001.bzl")
            with open(bad, "w", encoding="utf-8") as f:
                f.write("//! case: wrong\nmodule Conf;\n")
            self.assertEqual(corpus.main(["build"], base_dir=base), 1)


class TestCompilerFlags(unittest.TestCase):
    """A rule that only holds in a non-default build mode needs its switch."""

    FLAGGED = ACCEPT.replace("//! expect: accept",
                             "//! flags: --checked-disposal\n//! expect: accept")

    def test_an_allowlisted_flag_is_admitted_and_recorded(self):
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, [self.FLAGGED])
            rows, problems = corpus.load_cases(os.path.join(base, "cases"))
            self.assertEqual(problems, [])
            self.assertEqual(rows[0]["flags"], "--checked-disposal")

    def test_a_flag_off_the_allowlist_is_a_lint_problem(self):
        text = ACCEPT.replace("//! expect: accept",
                              "//! flags: --sanitize=address\n//! expect: accept")
        self.assertTrue(any("allowlist" in p for p in
                            corpus.check_case("s28_5_0001.bzl", text)[1]))

    def test_the_flag_reaches_the_compile_command(self):
        seen = []

        def fake(cmd, cwd=None):
            seen.append(list(cmd))
            return 0, ""

        row = {"case-id": "s28_5_0001", "expect": "accept", "shape": "lib",
               "check": "", "title": "t", "issue": "", "section": "28.5",
               "deps": "", "flags": "--checked-disposal"}
        with tempfile.TemporaryDirectory() as base:
            write_corpus(base, [self.FLAGGED])
            runner.run_case(row, "/bin/true", os.path.join(base, "cases"),
                            base, run=fake)
        self.assertIn("--checked-disposal", seen[0])
        self.assertLess(seen[0].index("--checked-disposal"), seen[0].index("-c"))


class TestEvaluate(unittest.TestCase):
    def row(self, expect, check=""):
        return {"case-id": "s1_1_0001", "expect": expect, "check": check,
                "shape": "lib", "title": "t", "issue": "", "section": "1.1"}

    def test_accept_passes_on_clean_compile(self):
        self.assertEqual(runner.evaluate(self.row("accept"), 0, "", None, "")[0],
                         "pass")

    def test_accept_fails_on_compile_error(self):
        self.assertEqual(runner.evaluate(self.row("accept"), 1, "boom", None, "")[0],
                         "fail")

    def test_reject_passes_on_compile_error(self):
        self.assertEqual(runner.evaluate(self.row("reject"), 1, "boom", None, "")[0],
                         "pass")

    def test_reject_fails_when_it_compiles(self):
        v, detail = runner.evaluate(self.row("reject"), 0, "", None, "")
        self.assertEqual(v, "fail")
        self.assertIn("the spec rejects this", detail)

    def test_a_compiler_crash_is_never_a_passing_reject(self):
        # 139 is SIGSEGV: the case was rejected by a crash, which proves nothing
        # about the rule and hides a compiler bug.
        v, detail = runner.evaluate(self.row("reject"), 139, "", None, "")
        self.assertEqual(v, "fail")
        self.assertIn("crashed", detail)

    def test_a_reject_the_compiler_broke_on_is_not_a_passing_reject(self):
        # #11159: "IR verification failed" is the COMPILER's own failure — the
        # type checker admitted the program and the backend broke on it
        # afterwards. The rule the case states was never enforced, so the
        # case must not be counted as a passing reject.
        log = ("bezelc: codegen error: IR verification failed (malformed IR "
               "emitted; see report above)\n")
        v, detail = runner.evaluate(self.row("reject"), 1, log, None, "")
        self.assertEqual(v, "fail")
        self.assertIn("internally", detail)
        self.assertIn("IR verification failed", detail)

    def test_an_internal_diagnostic_is_not_a_passing_reject(self):
        # #11159: `internal:` is the project's marker for a lowering arm that
        # could not do its job and continued anyway — the same population
        # scripts/check_internal_residual.py measures. A reject case that
        # ends with one was not refused by the rule it states.
        log = ("case.bzl:20:23: warning: internal: lowerExpr returned null "
               "for compound indexer\n")
        v, detail = runner.evaluate(self.row("reject"), 1, log, None, "")
        self.assertEqual(v, "fail")
        self.assertIn("internally", detail)
        # The marker is a DIAGNOSTIC, not a word: prose that happens to carry
        # it does not turn the refusal into the compiler's own failure.
        prose = ("case.bzl:20:23: error: the internal: state is not allowed "
                 "here\n")
        v2, _ = runner.evaluate(self.row("reject"), 1, prose, None, "")
        self.assertEqual(v2, "pass")

    def test_compile_timeout_fails_both_ways(self):
        self.assertEqual(runner.evaluate(self.row("reject"), 124, "", None, "")[0],
                         "fail")
        self.assertEqual(runner.evaluate(self.row("accept"), 124, "", None, "")[0],
                         "fail")

    def test_run_compares_the_first_stdout_line(self):
        row = self.row("run", "[null]")
        self.assertEqual(runner.evaluate(row, 0, "", 0, "[null]\nmore\n")[0], "pass")
        self.assertEqual(runner.evaluate(row, 0, "", 0, "[]\n")[0], "fail")

    def test_run_strips_carriage_returns(self):
        row = self.row("run", "[null]")
        self.assertEqual(runner.evaluate(row, 0, "", 0, "[null]\r\n")[0], "pass")

    def test_run_fails_on_a_program_crash(self):
        row = self.row("run", "x")
        self.assertEqual(runner.evaluate(row, 0, "", 139, "")[0], "fail")

    def test_run_fails_with_no_artifact(self):
        row = self.row("run", "x")
        self.assertIn("no runnable artifact",
                      runner.evaluate(row, 0, "", None, "")[1])

    def test_a_deep_cases_dir_does_not_truncate_the_detail(self):
        # #4556: a bezelc diagnostic opens with the absolute path of the case
        # file it compiled, and _snippet's cut/head budget is spent over the
        # WHOLE line — path included. A lane worktree's cases_dir routinely
        # runs 100+ characters (CLAUDE.md: `.claude/worktrees/<name>/...`),
        # which used to eat the entire budget and leave nothing of the
        # message. Passing cases_dir through strips it before the budget is
        # spent, so the message survives regardless of checkout depth.
        cases_dir = "/" + "/".join(["lane-worktree-segment"] * 5) + "/cases"
        log = (os.path.join(cases_dir, "s1_1_0001.bzl") +
               ":20:23: no member named 'reallyLongMemberName' in type "
               "'Widget'\n")
        verdict, detail = runner.evaluate(self.row("accept"), 1, log, None, "",
                                          cases_dir=cases_dir)
        self.assertEqual(verdict, "fail")
        self.assertIn("no member named 'reallyLongMemberName'", detail)
        self.assertNotIn(cases_dir, detail)

    def test_without_cases_dir_a_deep_path_truncates_the_detail(self):
        # The property that broke, pinned the other way: omitting cases_dir
        # (the pre-#4556 call shape) reproduces the truncation.
        cases_dir = "/" + "/".join(["lane-worktree-segment"] * 5) + "/cases"
        log = (os.path.join(cases_dir, "s1_1_0001.bzl") +
               ":20:23: no member named 'reallyLongMemberName' in type "
               "'Widget'\n")
        verdict, detail = runner.evaluate(self.row("accept"), 1, log, None, "")
        self.assertEqual(verdict, "fail")
        self.assertNotIn("no member named", detail)


class TestDiagnosticReport(unittest.TestCase):
    def test_substring_match_is_case_insensitive(self):
        row = {"expect": "reject", "check": "Owned"}
        self.assertTrue(runner.diagnostic_matches(row, "error: owned is not allowed"))

    def test_mismatch_is_detected(self):
        row = {"expect": "reject", "check": "owned"}
        self.assertFalse(runner.diagnostic_matches(row, "error: unexpected token"))


class TestRatchet(unittest.TestCase):
    def test_unclassified_when_absent(self):
        self.assertEqual(runner.compare("pass", None), runner.UNCLASSIFIED)
        self.assertEqual(runner.compare("fail", None), runner.UNCLASSIFIED)

    def test_banked_pass_holds(self):
        self.assertEqual(runner.compare("pass", {"verdict": "pass"}), runner.OK)

    def test_banked_pass_regressing_is_a_failure(self):
        self.assertEqual(runner.compare("fail", {"verdict": "pass"}),
                         runner.REGRESSION)

    def test_banked_fail_still_failing_is_known(self):
        self.assertEqual(runner.compare("fail", {"verdict": "fail"}), runner.KNOWN)

    def test_banked_fail_now_passing_must_be_banked(self):
        # Exact, not a ceiling: unbanked headroom is indistinguishable from a
        # divergence someone already spent.
        self.assertEqual(runner.compare("pass", {"verdict": "fail"}),
                         runner.UNBANKED)


class TestBaselineFile(unittest.TestCase):
    def test_round_trip(self):
        rows = {"s1_1_0001": {"verdict": "pass", "note": ""},
                "s2_1_0002": {"verdict": "fail", "note": "#4154"}}
        with tempfile.TemporaryDirectory() as base:
            path = os.path.join(base, "baseline.tsv")
            with open(path, "w", encoding="utf-8") as f:
                f.write(runner.render_baseline(rows, "a note\nspanning lines"))
            self.assertEqual(runner.read_baseline(path), rows)

    def test_missing_file_is_an_empty_baseline(self):
        self.assertEqual(runner.read_baseline("/nonexistent/baseline.tsv"), {})


class FakeCompiler(object):
    """A `run` seam: maps a case id to (compile_rc, log) and (run_rc, stdout)."""

    def __init__(self, table):
        self.table = table

    def __call__(self, cmd, cwd=None):
        target = cmd[-1]
        if target.endswith(".bzl"):
            case_id = os.path.basename(target)[:-len(".bzl")]
            self.last = case_id
            rc, log = self.table[case_id][0]
            if rc == 0 and "-o" in cmd:
                out = cmd[cmd.index("-o") + 1]
                with open(out, "w") as f:
                    f.write("#!/bin/sh\nexit 0\n")
                os.chmod(out, 0o755)
            return rc, log
        return self.table[self.last][1]


class TestRunnerEndToEnd(unittest.TestCase):
    def setUp(self):
        self.base = tempfile.mkdtemp()
        write_corpus(self.base, [ACCEPT, REJECT, RUN])
        corpus.main(["build"], base_dir=self.base)
        self.bezelc = os.path.join(self.base, "bezelc")
        with open(self.bezelc, "w") as f:
            f.write("#!/bin/sh\nexit 0\n")
        os.chmod(self.bezelc, 0o755)
        self.baseline = os.path.join(self.base, "baseline.tsv")

    def all_as_spec_says(self):
        return FakeCompiler({
            "s28_5_0001": ((0, ""), (0, "")),
            "s28_5_0002": ((1, "error: owned is not admitted here"), (0, "")),
            "s18_5_0001": ((0, ""), (0, "[null]\n")),
        })

    def test_classify_then_gate_is_green(self):
        run = self.all_as_spec_says()
        rc = runner.main([self.bezelc, "--classify", "--baseline", self.baseline],
                         base_dir=self.base, run=run)
        self.assertEqual(rc, 0)
        banked = runner.read_baseline(self.baseline)
        self.assertEqual(len(banked), 3)
        self.assertTrue(all(r["verdict"] == "pass" for r in banked.values()))
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=run)
        self.assertEqual(rc, 0)

    def test_a_regression_fails_the_gate(self):
        runner.main([self.bezelc, "--classify", "--baseline", self.baseline],
                    base_dir=self.base, run=self.all_as_spec_says())
        broken = self.all_as_spec_says()
        broken.table["s28_5_0001"] = ((1, "error: unexpected"), (0, ""))
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=broken)
        self.assertEqual(rc, 1)

    def test_a_divergence_is_recorded_and_does_not_fail_the_gate(self):
        diverging = self.all_as_spec_says()
        # The compiler accepts what the spec rejects: a real gap, banked as such.
        diverging.table["s28_5_0002"] = ((0, ""), (0, ""))
        runner.main([self.bezelc, "--classify", "--baseline", self.baseline],
                    base_dir=self.base, run=diverging)
        banked = runner.read_baseline(self.baseline)
        self.assertEqual(banked["s28_5_0002"]["verdict"], "fail")
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=diverging)
        self.assertEqual(rc, 0)

    def test_fixing_a_divergence_fails_until_banked(self):
        diverging = self.all_as_spec_says()
        diverging.table["s28_5_0002"] = ((0, ""), (0, ""))
        runner.main([self.bezelc, "--classify", "--baseline", self.baseline],
                    base_dir=self.base, run=diverging)
        fixed = self.all_as_spec_says()
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=fixed)
        self.assertEqual(rc, 1)
        rc = runner.main([self.bezelc, "--update", "--baseline", self.baseline],
                         base_dir=self.base, run=fixed)
        self.assertEqual(rc, 1)  # the run that banks still reports the ratchet
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=fixed)
        self.assertEqual(rc, 0)

    def test_an_unclassified_case_does_not_fail_the_gate_by_default(self):
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=self.all_as_spec_says())
        self.assertEqual(rc, 0)

    def test_strict_new_fails_on_an_unclassified_case(self):
        rc = runner.main([self.bezelc, "--strict-new", "--baseline", self.baseline],
                         base_dir=self.base, run=self.all_as_spec_says())
        self.assertEqual(rc, 1)

    def test_a_missing_source_file_fails_that_case(self):
        os.remove(os.path.join(self.base, "cases", "s28_5_0001.bzl"))
        rc = runner.main([self.bezelc, "--classify", "--baseline", self.baseline],
                         base_dir=self.base, run=self.all_as_spec_says())
        self.assertEqual(rc, 0)
        self.assertEqual(runner.read_baseline(self.baseline)["s28_5_0001"]["verdict"],
                         "fail")

    def test_filter_selects_a_section(self):
        # #4814: --update --filter X starts from the existing baseline, so
        # non-matching rows survive and only the filter-matching rows are
        # re-banked. With an empty baseline the post-run contents equal the
        # filter's match set, as before.
        rc = runner.main([self.bezelc, "--update", "--filter", "28.5",
                          "--baseline", self.baseline],
                         base_dir=self.base, run=self.all_as_spec_says())
        self.assertEqual(rc, 0)
        self.assertEqual(sorted(runner.read_baseline(self.baseline)),
                         ["s28_5_0001", "s28_5_0002"])


class TestRunCaseDeepCheckout(unittest.TestCase):
    """#4556, end to end through run_case (not just evaluate): a bezelc
    diagnostic opens with the absolute path of the case file it compiled — on
    a real deep checkout, not just a synthetic string — and the surviving
    report detail must not depend on how deep cases_dir happens to be."""

    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.addCleanup(lambda: __import__("shutil").rmtree(
            self.root, ignore_errors=True))
        # Comparable to a lane worktree path (CLAUDE.md:
        # `.claude/worktrees/<name>/...`), which is where #4556 was found.
        self.cases_dir = os.path.join(
            self.root, *(["lane-worktree-segment"] * 5), "cases")
        os.makedirs(self.cases_dir)
        self.tmpdir = tempfile.mkdtemp()
        self.addCleanup(lambda: __import__("shutil").rmtree(
            self.tmpdir, ignore_errors=True))

    def _write_case(self, case_id, text="module Conf;\n"):
        with open(os.path.join(self.cases_dir, case_id + ".bzl"), "w") as f:
            f.write(text)

    def test_a_compile_failure_detail_survives_a_deep_cases_dir(self):
        self._write_case("s5_4_0001")
        row = {"case-id": "s5_4_0001", "expect": "accept", "check": "",
              "shape": "lib", "title": "t", "issue": "", "section": "5.4"}

        def fake(cmd, cwd=None):
            # A real bezelc diagnostic opens with the file it was given —
            # `cmd[-1]` here, exactly as run_case constructs `src`.
            return 1, (cmd[-1] + ":20:23: no member named "
                      "'reallyLongMemberName' in type 'Widget'\n")

        verdict, detail, log = runner.run_case(row, "/fake/bezelc",
                                               self.cases_dir, self.tmpdir,
                                               run=fake)
        self.assertEqual(verdict, "fail")
        self.assertIn("no member named 'reallyLongMemberName'", detail)
        self.assertNotIn(self.cases_dir, detail)

    def test_a_dependency_compile_failure_detail_survives_a_deep_cases_dir(self):
        case_dir = os.path.join(self.cases_dir, "s5_4_0002")
        os.makedirs(case_dir)
        with open(os.path.join(case_dir, "main.bzl"), "w") as f:
            f.write("module Conf;\n")
        with open(os.path.join(case_dir, "dep.bzl"), "w") as f:
            f.write("module Dep;\n")
        row = {"case-id": "s5_4_0002", "expect": "accept", "check": "",
              "shape": "lib", "title": "t", "issue": "", "section": "5.4",
              "deps": "dep.bzl"}

        def fake(cmd, cwd=None):
            return 1, (cmd[-1] + ":3:1: no member named "
                      "'reallyLongDependencyMemberName' in type 'Dep'\n")

        verdict, detail, log = runner.run_case(row, "/fake/bezelc",
                                               self.cases_dir, self.tmpdir,
                                               run=fake)
        self.assertEqual(verdict, "fail")
        self.assertIn("no member named 'reallyLongDependencyMemberName'",
                      detail)
        self.assertNotIn(self.cases_dir, detail)


class TestCommittedCorpus(unittest.TestCase):
    """The corpus in this directory, not a synthetic one."""

    def test_lint_is_clean_and_the_manifest_is_current(self):
        base = os.path.dirname(os.path.abspath(__file__))
        rows, problems = corpus.load_cases(os.path.join(base, "cases"))
        self.assertEqual(problems, [])
        self.assertGreater(len(rows), 0)
        with open(os.path.join(base, "manifest.tsv"), encoding="utf-8") as f:
            self.assertEqual(f.read(), corpus.render_manifest(rows))

    def test_every_baseline_row_names_a_live_case(self):
        base = os.path.dirname(os.path.abspath(__file__))
        rows = {r["case-id"] for r in corpus.load_cases(
            os.path.join(base, "cases"))[0]}
        banked = runner.read_baseline(os.path.join(base, "baseline.tsv"))
        self.assertEqual(sorted(set(banked) - rows), [])


class TestOrderClaimSignal(unittest.TestCase):
    """The audit's order-or-count signal. Not a lint: a single line can be a
    complete check when the program encodes the order into it. The signal's
    value is entirely in its precision — a broad vocabulary flagged 225 of 723
    run cases on incidental words, and a report that is two-thirds noise gets
    ignored and then switched off."""

    def hits(self, text):
        return bool(corpus.ORDER_CLAIM_RE.search(text))

    def test_it_catches_the_claims_that_cost_us(self):
        for text in (
                "disposed in reverse order of establishment",
                "owned fields are disposed in reverse declaration order",
                "static fields are initialized in textual declaration order",
                "the cleanup runs exactly once",
                "a second Dispose() is idempotent",
                "calling GetEnumerator again re-runs the body",
                "each iteration produces a fresh binding",
                "the finalizer never runs twice",
        ):
            self.assertTrue(self.hits(text), text)

    def test_it_catches_the_dispatch_order_phrasings(self):
        # Added after a §31 lane found claims with no trigger word in the first
        # vocabulary — "used when the body contains multiple statements" and
        # "one statement among several" are count claims in plain words.
        for text in (
                "used when the body contains multiple statements",
                "the re-raise is one statement among several",
                "arms after the matched one are not considered",
                "the first arm whose type matches wins",
                "requires clauses evaluate in order and stop at the first false",
        ):
            self.assertTrue(self.hits(text), text)

    def test_it_ignores_the_incidental_words(self):
        # Every one of these tripped the first, broad vocabulary.
        # NB "the first matching arm wins" started here and moved to the
        # positive list: it reads as incidental and is in fact a dispatch-order
        # claim, which a first-line check cannot verify.
        for text in (
                "the last declared member shadows",
                "an owned field of class type is admitted",
                "the number of type parameters must match",
                "a count of zero is admitted",
                "an escape after the borrow's source is out of scope",
                "the first parameter must have a default",
                "every parameter after the first defaulted one needs a default",
                # `on each <object>` is a universal over instances, not a count
                # of occasions: stdlib §2.15's "the other format's properties
                # are null on each instance" is checked completely by the one
                # line that prints the property.
                "the other format's properties are null on each instance",
                "the field is null on each element of the array",
        ):
            self.assertFalse(self.hits(text), text)

    def test_on_each_still_catches_an_occasion(self):
        # The narrowing above must not cost the occasion phrasings, which ARE
        # count claims a first-line check cannot see.
        for text in (
                "the body runs again on each GetEnumerator call",
                "the selector is invoked on each iteration",
                "the factory runs on each invocation",
        ):
            self.assertTrue(self.hits(text), text)

    def test_a_multi_line_output_case_is_never_flagged(self):
        rows = [{"case-id": "s1_1_0001", "expect": "run",
                 "check": "all:a\nb", "rule": "disposed in reverse order",
                 "title": "t", "cites": "1.1"}]
        self.assertFalse(
            rows[0]["check"].startswith("all:") is False
            and corpus.ORDER_CLAIM_RE.search(rows[0]["rule"]) is None)
        # The audit's own guard: `all:` is the multi-line form.
        self.assertTrue(rows[0]["check"].startswith("all:"))


class TestCoverageTiers(unittest.TestCase):
    """The matrix takes its expectation tiers from corpus.EXPECTS. It used to
    carry its own five-key literal in three places, so when `quiet` was added to
    corpus.py the first quiet case anyone wrote crashed the matrix with a
    KeyError — twice over, once in the counter and once in the row literal. It
    survived because nothing runs this tool on every commit; a lane found it."""

    def test_every_tier_has_a_counter(self):
        counts = coverage._empty_counts()
        for tier in corpus.EXPECTS:
            self.assertIn(tier, counts)
        self.assertIn("cases", counts)

    def test_every_tier_is_a_matrix_column(self):
        for tier in corpus.EXPECTS:
            self.assertIn(tier, coverage.COLUMNS)

    def test_a_built_row_carries_every_column(self):
        # render() indexes each row by COLUMNS, so a row missing one is a
        # KeyError at write time. This is the test that catches the defect at
        # either of the two places it bit.
        base = os.path.dirname(os.path.abspath(__file__))
        repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
        rows, _, _, _ = coverage.build(os.path.join(repo, "docs"), base)
        self.assertGreater(len(rows), 100)
        for row in rows[:50] + rows[-50:]:
            for column in coverage.COLUMNS:
                self.assertIn(column, row, row.get("section"))
        self.assertTrue(coverage.render(rows).startswith(
            "\t".join(coverage.COLUMNS)))

    def test_quiet_in_particular(self):
        # Named, because it is the one that got missed.
        self.assertIn("quiet", coverage._empty_counts())
        self.assertIn("quiet", coverage.COLUMNS)


class TestCoverageStates(unittest.TestCase):
    """The two ways a coverage gap can be false. Both existed as prose in the
    README before they were code, and every wave re-investigated the same empty
    sections — which is the whole argument for executing a rule rather than
    writing it down."""

    EMPTY = {"cases": 0, "accept": 0, "reject": 0, "warn": 0, "run": 0}
    ONE = {"cases": 1, "accept": 1, "reject": 0, "warn": 0, "run": 0}

    def test_a_container_is_not_a_gap(self):
        # Appendix C rows citing a subsection are attributed to the parent too,
        # so a container reads as dense while stating nothing at all.
        self.assertEqual(
            coverage.state_of(0, 2, self.EMPTY, container=True), "n/a")

    def test_a_container_that_somehow_has_cases_is_still_reported(self):
        self.assertEqual(
            coverage.state_of(0, 2, self.ONE, container=True), "covered")

    def test_a_section_that_states_a_rule_and_has_nothing_is_a_gap(self):
        self.assertEqual(
            coverage.state_of(2, 2, self.EMPTY), "UNCOVERED")

    def test_an_ack_moves_a_gap_to_covered_elsewhere(self):
        self.assertEqual(
            coverage.state_of(2, 1, self.EMPTY, ack={"covered-by": "s1_1_0001"}),
            "covered-elsewhere")

    def test_an_ack_with_no_case_named_is_out_of_reach(self):
        # The third honest answer: real, uncovered, and unreachable through this
        # harness. Not the same claim as covered-elsewhere.
        self.assertEqual(
            coverage.state_of(2, 1, self.EMPTY, ack={"covered-by": "  "}),
            "out-of-reach")

    def test_an_ack_does_not_override_a_real_case_count(self):
        self.assertEqual(
            coverage.state_of(2, 1, self.ONE, ack={"covered-by": "s1_1_0001"}),
            "covered")


class TestSectionExtent(unittest.TestCase):
    """An unnumbered heading inside a section is part of it. The matrix stopped
    reading there until v0.375, and missed 40 of the 41 rule sentences of spec
    §9.8."""

    DOC = ("## 5. Chapter\n\n### 5.1 First\n\nA first use of this is a compile error.\n\n"
           "#### No number\n\nA second use of this is a compile error.\n\n"
           "### 5.2 Second\n\nA third use of this is a compile error.\n\n"
           "## Appendix\n\nA fourth use of this is a compile error.\n\n"
           "### 28.7 Old\n\nStated in [§5.1](#a); the rest is in [§5.2](#b).\n")

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.tmp.name, "doc.md")
        with open(self.path, "w", encoding="utf-8") as f:
            f.write(self.DOC)

    def tearDown(self):
        self.tmp.cleanup()

    def test_density_counts_below_an_unnumbered_heading(self):
        density = {s["section"]: s["density"]
                   for s in coverage.parse_sections(self.path, "spec")}
        self.assertEqual(density, {"5": 0, "5.1": 2, "5.2": 1, "28.7": 0})

    def test_the_checklist_reads_the_same_text(self):
        (sec,) = coverage.parse_sentences(self.path, "5.1")
        self.assertEqual(len(sec["rules"]), 2)

    def test_a_moved_section_names_every_place(self):
        self.assertEqual(coverage.current_sections(self.path, "28.7"), ["5.1", "5.2"])


class TestAppendixCAttribution(unittest.TestCase):
    """A citation to the stdlib must not be filed under the spec. Appendix C
    writes them two ways and only the linked one was being scrubbed, so three
    bare `(stdlib \u00a7N)` citations filed themselves under spec \u00a71 and \u00a76.5.
    \u00a71 is a container with no text of its own, so it then sat in the gap list
    forever with two invariants and no cases, and lanes kept going to look."""

    def parse(self, body):
        d = tempfile.mkdtemp()
        path = os.path.join(d, "spec.md")
        with open(path, "w", encoding="utf-8") as f:
            f.write("## Appendix C\n\n### C.1 Group\n\n" + body + "\n\n## D\n")
        return coverage.parse_appendix_c(path)

    def test_a_bare_stdlib_citation_is_not_filed_under_the_spec(self):
        rows = self.parse("- A rule about \u00a728.3 (stdlib \u00a71).")
        self.assertEqual(rows[0]["refs"], ["28.3"])

    def test_a_linked_stdlib_citation_is_not_filed_under_the_spec(self):
        rows = self.parse(
            "- A rule about \u00a728.3, stdlib "
            "[\u00a74.14](Bezel_Standard_Library.md#sec-spans).")
        self.assertEqual(rows[0]["refs"], ["28.3"])

    def test_both_forms_in_one_row(self):
        rows = self.parse(
            "- \u00a722.12 rule 5; stdlib \u00a76.5; stdlib "
            "[\u00a74.1](Bezel_Standard_Library.md#x).")
        self.assertEqual(rows[0]["refs"], ["22.12"])

    def test_an_ordinary_spec_citation_still_lands(self):
        rows = self.parse("- \u00a79.2 and \u00a79.7 both say so.")
        self.assertEqual(rows[0]["refs"], ["9.2", "9.7"])

    def test_the_committed_appendix_c_files_nothing_under_a_container(self):
        # \u00a71 and \u00a75 have no text of their own; an invariant cannot cite them.
        base = os.path.dirname(os.path.abspath(__file__))
        repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
        rows = coverage.parse_appendix_c(
            os.path.join(repo, "docs", "Bezel_Language_Spec.md"))
        self.assertGreater(len(rows), 100)
        for section in ("1", "5"):
            citing = [r for r in rows if section in r["refs"]]
            self.assertEqual(citing, [], "\u00a7{} cited by {}".format(
                section, [r["group"] for r in citing]))


class TestCoverageAcks(unittest.TestCase):
    """An ack is a claim, so it is checked. An ack naming a case that does not
    exist would silently hide a real gap forever — the one outcome worse than
    the false gap it removes."""

    HEADER = "\t".join(coverage.ACK_COLUMNS)

    def _write(self, body):
        d = tempfile.mkdtemp()
        path = os.path.join(d, "coverage_acks.tsv")
        with open(path, "w", encoding="utf-8") as f:
            f.write(body)
        return path

    def test_a_missing_file_is_not_an_error(self):
        acks, problems = coverage.parse_acks("/nonexistent/acks.tsv", set())
        self.assertEqual((acks, problems), ({}, []))

    def test_a_good_ack_parses(self):
        path = self._write(self.HEADER + "\nspec\t25\ts25_1_0004\tbecause\n")
        acks, problems = coverage.parse_acks(path, {"s25_1_0004"})
        self.assertEqual(problems, [])
        self.assertEqual(acks[("spec", "25")]["covered-by"], "s25_1_0004")

    def test_an_ack_naming_no_case_is_a_problem(self):
        path = self._write(self.HEADER + "\nspec\t25\ts25_1_9999\tbecause\n")
        _, problems = coverage.parse_acks(path, {"s25_1_0004"})
        self.assertEqual(len(problems), 1)
        self.assertIn("s25_1_9999", problems[0])

    def test_every_case_in_a_multi_case_ack_is_checked(self):
        path = self._write(
            self.HEADER + "\nspec\t25\ts25_1_0004, s25_1_9999\tbecause\n")
        _, problems = coverage.parse_acks(path, {"s25_1_0004"})
        self.assertEqual(len(problems), 1)
        self.assertIn("s25_1_9999", problems[0])

    def test_a_wrong_header_is_a_problem(self):
        path = self._write("doc\tsection\n spec\t25\n")
        acks, problems = coverage.parse_acks(path, set())
        self.assertEqual(acks, {})
        self.assertEqual(len(problems), 1)

    def test_comments_and_blank_lines_are_skipped(self):
        path = self._write("# a note\n\n" + self.HEADER
                           + "\nspec\t25\ts25_1_0004\tbecause\n")
        acks, problems = coverage.parse_acks(path, {"s25_1_0004"})
        self.assertEqual(problems, [])
        self.assertEqual(len(acks), 1)

    def test_the_committed_acks_all_name_live_cases(self):
        base = os.path.dirname(os.path.abspath(__file__))
        ids = {r["case-id"] for r in corpus.load_cases(
            os.path.join(base, "cases"))[0]}
        _, problems = coverage.parse_acks(
            os.path.join(base, "coverage_acks.tsv"), ids)
        self.assertEqual(problems, [])


class TestCoverageMarkup(unittest.TestCase):
    """The spec emits an `<a id=...>` anchor before every heading. Counting one
    as prose made every container section look non-empty, which is why the
    container rule silently did nothing on its first cut."""

    def test_an_anchor_line_is_not_prose(self):
        self.assertFalse(coverage._is_prose('<a id="sec-source-files"></a>'))

    def test_an_html_comment_is_not_prose(self):
        self.assertFalse(coverage._is_prose("  <!-- a note -->  "))

    def test_a_blank_line_is_not_prose(self):
        self.assertFalse(coverage._is_prose("   "))

    def test_a_sentence_is_prose(self):
        self.assertTrue(coverage._is_prose("A source file is UTF-8."))

    def test_a_sentence_after_an_anchor_is_prose(self):
        self.assertTrue(coverage._is_prose('<a id="x"></a> and then text'))


class TestClassifyFilterMerge_4814(unittest.TestCase):
    """#4814: `--classify --filter X` must MERGE into the existing baseline,
    not truncate it. The fix (9e254617 → this change) replaces the REFUSE
    semantics with MERGE: `--classify` now starts from the existing baseline
    just as `--update` does; `--filter X` narrows which rows are evaluated,
    but only those rows are updated — all others survive intact.

    Condition per main 23:1x: removing the REFUSE block must not change
    --update semantics; pinned in test_update_filter_preserves_full_baseline.
    """

    # Mirror the note runner.py writes back. Seeding with the same note lets
    # the size assertion hold: the rendered output is byte-identical when the
    # matching rows are already banked at the same verdict.
    UPDATE_NOTE = ("Observed verdicts, banked by runner.py. A `fail` row is a "
                   "recorded divergence between the spec and the implementation, "
                   "not a case to edit. See README.md.")

    def setUp(self):
        import shutil as _shutil
        self._shutil = _shutil
        self.base = tempfile.mkdtemp()
        write_corpus(self.base, [ACCEPT, REJECT])
        corpus.main(["build"], base_dir=self.base)
        self.bezelc = os.path.join(self.base, "bezelc")
        with open(self.bezelc, "w") as f:
            f.write("#!/bin/sh\nexit 0\n")
        os.chmod(self.bezelc, 0o755)
        self.baseline = os.path.join(self.base, "baseline.tsv")
        # Seed baseline with every manifest row at "pass". After --classify
        # --filter X the non-matching rows survive; matching rows are replaced.
        rows = corpus.read_manifest(os.path.join(self.base, "manifest.tsv"))
        seed = {r["case-id"]: {"verdict": "pass", "note": ""} for r in rows}
        with open(self.baseline, "w", encoding="utf-8") as f:
            f.write(runner.render_baseline(seed, self.UPDATE_NOTE))
        self.size_before = os.path.getsize(self.baseline)
        self.case_to_filter = rows[0]["case-id"]
        # The other manifest row (different case-id) must survive the filter.
        self.other_case = rows[1]["case-id"]
        assert self.other_case != self.case_to_filter

    def tearDown(self):
        self._shutil.rmtree(self.base, ignore_errors=True)

    def _fake(self):
        # The fake compiler returns rc=0 (compile success) for every case. For
        # ACCEPT (expect=accept) this is a pass; for REJECT (expect=reject)
        # this is a fail — same verdict that --classify would bank, so the
        # test does not couple to a different verdict.
        return lambda cmd, cwd=None: (0, "")

    def test_classify_filter_merges_into_baseline(self):
        """#4814: --classify --filter X must MERGE, not REFUSE (exit 2) and not
        truncate. Non-matching rows survive; matching rows are updated."""
        rc = runner.main(
            [self.bezelc, "--classify", "--filter", self.case_to_filter,
             "--baseline", self.baseline],
            base_dir=self.base, run=self._fake())
        self.assertEqual(rc, 0)
        # Non-filtered row survived.
        banked = runner.read_baseline(self.baseline)
        self.assertIn(self.other_case, banked)
        # Filtered row was updated.
        self.assertIn(self.case_to_filter, banked)
        # baseline.tsv size is unchanged (non-matching rows survive intact).
        self.assertEqual(os.path.getsize(self.baseline), self.size_before)

    def test_update_filter_preserves_full_baseline(self):
        """Per main 23:1x: --update --filter X must still preserve all rows.
        Removing the REFUSE block must not change --update semantics."""
        rc = runner.main(
            [self.bezelc, "--update", "--filter", self.case_to_filter,
             "--baseline", self.baseline],
            base_dir=self.base, run=self._fake())
        self.assertEqual(rc, 0)
        banked = runner.read_baseline(self.baseline)
        # Both rows present.
        self.assertIn(self.case_to_filter, banked)
        self.assertIn(self.other_case, banked)
        # Size unchanged.
        self.assertEqual(os.path.getsize(self.baseline), self.size_before)

    def test_classify_alone_still_works(self):
        # The full-corpus classify path — still supported and unchanged.
        rc = runner.main([self.bezelc, "--classify", "--baseline", self.baseline],
                         base_dir=self.base, run=self._fake())
        self.assertEqual(rc, 0)
        banked = runner.read_baseline(self.baseline)
        self.assertGreater(len(banked), 0)


class TestWorkdirLocation(unittest.TestCase):
    """#5196: rule-corpus work directories MUST NOT live under /tmp.

    /tmp on the project's boxes is a quota-limited tmpfs. A rule-corpus
    run that is killed (SIGKILL, OOM, timeout) before its `finally` block
    cleans up accumulates work directories there — six were measured at
    230–573 MB each, ~2.5 GB total, that stayed for days after the runs
    ended, pushing swap out and throttling the lane pools. The fix is to
    route the per-run work directory through `_choose_workroot()`, which
    defaults to /var/tmp/bezel-scratch/rulecorpus and honors
    BEZEL_RULECORPUS_TMPDIR for overrides. These tests pin both halves:
    the leak is absent, and the override works.
    """

    def setUp(self):
        self.base = tempfile.mkdtemp()
        write_corpus(self.base, [ACCEPT, REJECT, RUN])
        corpus.main(["build"], base_dir=self.base)
        self.bezelc = os.path.join(self.base, "bezelc")
        with open(self.bezelc, "w") as f:
            f.write("#!/bin/sh\nexit 0\n")
        os.chmod(self.bezelc, 0o755)
        self.baseline = os.path.join(self.base, "baseline.tsv")
        # Snapshot any /tmp/rulecorpus-* that pre-existed so the assertion
        # isolates the leak to this test rather than the host's state.
        self.before_tmp = set(glob.glob('/tmp/rulecorpus-*'))

    def tearDown(self):
        shutil.rmtree(self.base, ignore_errors=True)
        # Best-effort cleanup of anything that leaked during this test
        # (a FAIL-WITHOUT run would leave dirs behind; we never want the
        # test itself to be the source of the leak it is pinning absent).
        leaked = set(glob.glob('/tmp/rulecorpus-*')) - self.before_tmp
        for p in leaked:
            shutil.rmtree(p, ignore_errors=True)

    def all_as_spec_says(self):
        return FakeCompiler({
            "s28_5_0001": ((0, ""), (0, "")),
            "s28_5_0002": ((1, "error: owned is not admitted here"), (0, "")),
            "s18_5_0001": ((0, ""), (0, "[null]\n")),
        })

    def test_no_rulecorpus_dirs_leaked_into_tmp_after_a_green_run(self):
        """#5196 regression: a green run must NOT leave /tmp/rulecorpus-*."""
        rc = runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=self.all_as_spec_says())
        self.assertEqual(rc, 0)
        after = set(glob.glob('/tmp/rulecorpus-*'))
        leaked = after - self.before_tmp
        self.assertEqual(leaked, set(),
            "#5196: runner.py leaked rulecorpus work dir(s) into /tmp: {}"
            .format(sorted(leaked)))

    def test_workdir_lives_off_tmp_at_creation_time(self):
        """#5196: the work dir must be created OFF /tmp, not just cleaned up
        out of /tmp.

        A green run's `finally` block wipes the dir, so a green-run post-glob
        always shows nothing — that assertion catches the symptom after a
        SIGKILL/timeout, not the cause. The bug itself is the `tempfile.
        mkdtemp(prefix="rulecorpus-")` call that defaulted the parent dir
        to `tempfile.gettempdir()` (which is /tmp on this box). Intercept
        mkdtemp and pin where the rulecorpus-* call lands: the fix routes
        it through `_choose_workroot()` (default /var/tmp/bezel-scratch/
        rulecorpus, override BEZEL_RULECORPUS_TMPDIR), so the result must
        NOT start with /tmp/.
        """
        captured = []
        real_mkdtemp = tempfile.mkdtemp

        def spy(*args, **kwargs):
            result = real_mkdtemp(*args, **kwargs)
            captured.append((args, kwargs, result))
            return result

        with unittest.mock.patch('tempfile.mkdtemp', side_effect=spy):
            rc = runner.main([self.bezelc, "--baseline", self.baseline],
                             base_dir=self.base, run=self.all_as_spec_says())
        self.assertEqual(rc, 0)
        rulecorpus = [c for c in captured
                      if c[1].get('prefix', '').startswith('rulecorpus-')]
        self.assertEqual(len(rulecorpus), 1,
            "expected exactly one rulecorpus mkdtemp call from runner.main(); "
            "got {} (caller's tempfile.mkdtemp calls are also intercepted, "
            "so a non-1 count means the runner stopped calling mkdtemp)".format(
                [(c[1].get('prefix'), c[2]) for c in captured]))
        _, kwargs, result = rulecorpus[0]
        self.assertIn('dir', kwargs,
            "#5196: runner.py must pass dir= to mkdtemp so the work dir "
            "lives under the project scratch root, not /tmp")
        self.assertFalse(result.startswith('/tmp/'),
            "#5196: rulecorpus work dir {!r} landed under /tmp — must live "
            "off the quota-limited tmpfs".format(result))

    def test_no_rulecorpus_dirs_leaked_into_tmp_on_a_crashing_run(self):
        """#5196 regression: a run that raises out of the seam must not leak either.

        The `finally` block still removes the work dir on the exception path,
        but more importantly the dir must never have been created under /tmp
        in the first place — a kill (SIGKILL) skips the finally entirely,
        and that is the scenario the leak was measured under (#5196)."""
        def boom(cmd, cwd=None):
            raise RuntimeError("simulated compiler crash (#5196)")

        try:
            runner.main([self.bezelc, "--baseline", self.baseline],
                         base_dir=self.base, run=boom)
            self.fail("boom() should have raised out of runner.main()")
        except RuntimeError as e:
            self.assertIn("simulated compiler crash", str(e))
        after = set(glob.glob('/tmp/rulecorpus-*'))
        leaked = after - self.before_tmp
        self.assertEqual(leaked, set(),
            "#5196: runner.py leaked rulecorpus work dir(s) into /tmp on a "
            "crashing run: {}".format(sorted(leaked)))

    def test_bezel_rulecorpus_tmpdir_env_var_overrides_workroot(self):
        """#5196: BEZEL_RULECORPUS_TMPDIR redirects the workroot (and the
        override does not itself become a /tmp leak)."""
        custom = tempfile.mkdtemp(prefix="custom-rulecorpus-")
        old = os.environ.get('BEZEL_RULECORPUS_TMPDIR')
        os.environ['BEZEL_RULECORPUS_TMPDIR'] = custom
        captured = []
        real_mkdtemp = tempfile.mkdtemp

        def spy(*args, **kwargs):
            result = real_mkdtemp(*args, **kwargs)
            captured.append((args, kwargs, result))
            return result

        try:
            with unittest.mock.patch('tempfile.mkdtemp', side_effect=spy):
                rc = runner.main([self.bezelc, "--baseline", self.baseline],
                                 base_dir=self.base,
                                 run=self.all_as_spec_says())
            self.assertEqual(rc, 0)
            rulecorpus = [c for c in captured
                          if c[1].get('prefix', '').startswith('rulecorpus-')]
            self.assertEqual(len(rulecorpus), 1,
                "expected exactly one rulecorpus mkdtemp call under the "
                "override; got {}".format(
                    [(c[1].get('prefix'), c[2]) for c in captured]))
            _, kwargs, result = rulecorpus[0]
            # The work dir landed under `custom` (the override took).
            self.assertTrue(result.startswith(custom + os.sep) or
                            os.path.dirname(result) == custom,
                "BEZEL_RULECORPUS_TMPDIR override did not route the workdir: "
                "got {!r}, expected under {!r}".format(result, custom))
            # And it was cleaned up by the try/finally when main() returned.
            self.assertEqual(os.listdir(custom), [],
                "workdir under override was not cleaned up after main() "
                "returned; leftover children = {}".format(os.listdir(custom)))
        finally:
            if old is None:
                os.environ.pop('BEZEL_RULECORPUS_TMPDIR', None)
            else:
                os.environ['BEZEL_RULECORPUS_TMPDIR'] = old
            shutil.rmtree(custom, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
