// Milestone step 1 (spec-derived tests first) for ergonomics feature F1,
// issue #2348: stdlib §2.4 `Environment` Get/Set/Variables renames
// (BREAKING), stdlib §9.6 `String.IsEmpty`, stdlib §2.6 `Guid.NewGuid` v4.
//
// Normative text (docs/Bezel_Standard_Library.md, v0.360; the changes landed
// at v0.231, Bezel_Changelog.md "small-stdlib ergonomics batch III"):
//
//   §2.4: `Get`, `Set`, `Variables` are the declared members; the long
//     spellings `GetEnvironmentVariable`, `SetEnvironmentVariable`,
//     `GetEnvironmentVariables` are not declared.
//   v0.231 Migration: "the long spellings become unknown-member errors".
//   §9.6: `public pure readonly property IsEmpty: bool;  // Length = 0 ...
//     (O(1))`. v0.231 changelog: "`IsNullOrEmpty` stays: the static is the
//     null-tolerant form, the property requires a non-null receiver".
//     §9.6 window examples: `"abc".Substring(3)` and `"abc".Substring(1, 0)`
//     are `""`, `"abc".Remove(3)` is `"abc"`; splitting the empty string
//     yields `[""]`.
//
// Every row below is expected RED on r30-c1 (the base of this lane). Rows
// that are already green on the base (Get/Set/Variables behavior, NewGuid v4,
// the `?.IsEmpty` spelling, the nullable-receiver rejection) are NOT here:
// they are conformance-corpus candidates named in the commit body.
//
// The reject rows assert only what the spec states: the long spelling is an
// error (the stdlib names no diagnostic text), reported as an Error whose
// message names the member. The base compiles each of them with only an
// `internal: ... #2434` warning (exit 0), so `r.ran` is true there.

#include <string>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

std::string prog(const std::string& body, const std::string& decls = "") {
    return "module F1;\npublic class Program\n" + decls +
           "  public static method Main()\n" + body +
           "  end Main;\nend Program;\n";
}

// True when the compile was rejected with an Error diagnostic naming `member`.
bool rejectedNaming(const std::string& source, const std::string& member) {
    auto r = runAot(source);
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(member) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// ═══════════ stdlib §9.6 String.IsEmpty (v0.231; text in v0.360) ═══════════

// §9.6: `IsEmpty: bool  // Length = 0`.
BEZEL_TEST(f1_string_isempty_spec_9_6, nonempty_and_empty_literals) {
    const std::string p = prog(
        "    var s := \"hello\";\n"
        "    var e := \"\";\n"
        "    Console.WriteLine(s.IsEmpty);\n"
        "    Console.WriteLine(e.IsEmpty);\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nTrue\n"));
}

// §9.6: `IsEmpty` is `Length = 0` for every string; strings carry 1, 2 or 4
// bytes per code point (§9.6 closing paragraph), so the sample spans all three
// widths and a one-space string (non-empty though it renders blank).
BEZEL_TEST(f1_string_isempty_spec_9_6, agrees_with_length_zero_at_every_width) {
    const std::string p = prog(
        "    var samples: Array<string> := [\"\", \"a\", \" \", \"h\\u00e9llo\", \"\\u65e5\\u672c\", \"\\U0001F600\"];\n"
        "    var empties := 0;\n"
        "    var mismatches := 0;\n"
        "    for var s in samples do\n"
        "      if s.IsEmpty then empties := empties + 1; end;\n"
        "      if s.IsEmpty <> (s.Length = 0) then mismatches := mismatches + 1; end;\n"
        "    end;\n"
        "    Console.WriteLine(empties);\n"
        "    Console.WriteLine(mismatches);\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n0\n"));
}

// §9.6 window examples: `"abc".Substring(3)` and `"abc".Substring(1, 0)` are
// `""`; `"abc".Remove(3)` is `"abc"`; `"".Split(',')` yields `[""]`.
BEZEL_TEST(f1_string_isempty_spec_9_6, on_the_results_of_string_members) {
    const std::string p = prog(
        "    var a := \"abc\";\n"
        "    Console.WriteLine(a.Substring(3).IsEmpty);\n"
        "    Console.WriteLine(a.Substring(1, 0).IsEmpty);\n"
        "    Console.WriteLine(a.Remove(3).IsEmpty);\n"
        "    var parts := \"\".Split(',');\n"
        "    Console.WriteLine(parts.Count);\n"
        "    Console.WriteLine(parts[0].IsEmpty);\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nFalse\n1\nTrue\n"));
}

// §9.6: the property reads any non-null string-typed receiver: a parameter, a
// concatenation, and `Environment.Get(..) ?? ""` (§2.4, the absent variable).
BEZEL_TEST(f1_string_isempty_spec_9_6, on_parameter_concat_and_coalesced_receivers) {
    const std::string p = prog(
        "    Console.WriteLine(Blank(\"\"));\n"
        "    Console.WriteLine(Blank(\"x\"));\n"
        "    var a := \"\";\n"
        "    var b := \"\";\n"
        "    Console.WriteLine((a + b).IsEmpty);\n"
        "    Console.WriteLine((a + \"z\").IsEmpty);\n"
        "    var e := Environment.Get(\"BZ_F1_2348_DEFINITELY_ABSENT\") ?? \"\";\n"
        "    Console.WriteLine(e.IsEmpty);\n",
        "  private static method Blank(s: string): bool\n"
        "    return s.IsEmpty;\n"
        "  end Blank;\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nFalse\nTrue\nFalse\nTrue\n"));
}

// §9.6: the declaration is `pure`, so it is callable from a `pure` method
// (language spec §22.15's purity rule over a declared-pure member).
BEZEL_TEST(f1_string_isempty_spec_9_6, callable_from_a_pure_method) {
    const std::string p = prog(
        "    Console.WriteLine(Blank(\"\"));\n"
        "    Console.WriteLine(Blank(\"abc\"));\n",
        "  public static pure method Blank(s: string): bool => s.IsEmpty;\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nFalse\n"));
}

// v0.231 migration note: `string.IsNullOrEmpty(s)` respells to
// `s = null or s.IsEmpty`: "the property requires a non-null receiver", so the
// null test comes first and narrows `s` for the right operand (§7.4).
BEZEL_TEST(f1_string_isempty_spec_9_6, null_tolerant_idiom_from_the_migration_note) {
    const std::string p = prog(
        "    Console.WriteLine(NullOrEmpty(null));\n"
        "    Console.WriteLine(NullOrEmpty(\"\"));\n"
        "    Console.WriteLine(NullOrEmpty(\"x\"));\n",
        "  private static method NullOrEmpty(s: string?): bool\n"
        "    return s = null or s.IsEmpty;\n"
        "  end NullOrEmpty;\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nFalse\n"));
}

// §9.6 as a condition and under `not` (an ordinary `bool`-typed property).
BEZEL_TEST(f1_string_isempty_spec_9_6, as_a_condition_and_under_not) {
    const std::string p = prog(
        "    var s := \"\";\n"
        "    if s.IsEmpty then Console.WriteLine(\"empty\"); else Console.WriteLine(\"full\"); end;\n"
        "    s := s + \"x\";\n"
        "    if not s.IsEmpty then Console.WriteLine(\"full\"); else Console.WriteLine(\"empty\"); end;\n");
    auto r = runAot(p);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("empty\nfull\n"));
}

// ═══════════ stdlib §2.4: the long Environment spellings are gone ══════════
// v0.231 Migration: "the long spellings become unknown-member errors".

BEZEL_TEST(f1_environment_rename_spec_2_4, get_environment_variable_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedNaming(
        prog("    var v := Environment.GetEnvironmentVariable(\"HOME\");\n"
             "    Console.WriteLine(v ?? \"<null>\");\n"),
        "GetEnvironmentVariable"));
}

BEZEL_TEST(f1_environment_rename_spec_2_4, set_environment_variable_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedNaming(
        prog("    Environment.SetEnvironmentVariable(\"BZ_F1_2348_K\", \"v\");\n"),
        "SetEnvironmentVariable"));
}

BEZEL_TEST(f1_environment_rename_spec_2_4, get_environment_variables_is_rejected) {
    BEZEL_EXPECT_TRUE(rejectedNaming(
        prog("    using var v := Environment.GetEnvironmentVariables();\n"
             "    Console.WriteLine(v.Count > 0);\n"),
        "GetEnvironmentVariables"));
}
