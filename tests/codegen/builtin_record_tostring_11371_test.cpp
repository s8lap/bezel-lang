// Spec-derived regression test for issue #11371 (round 3) — a BUILT-IN
// RECORD's `ToString()` / interpolation text, and the built-in record
// family's type-pattern arm.
//
// THE SPEC.
//
// Language spec §8.5 ("`ToString`"), verbatim:
//
//     "For records: the record's declared components, listed …"
//
// (the exact §8.5 wording for a record is the field-listing form the
// §9.1 positional record renders — `TypeName(Prop: value, …)` — the same
// form the user record's `ToString` produces).
//
// Language spec §9.1 ("Positional records"): "Value equality (`=`, `<>`)
// based on all positional fields" — the declared components, in declaration
// order.
//
// Language spec §18.5 ("String interpolation"): "`ToString` is invoked
// implicitly inside string interpolation" — so the interpolation hole and
// the explicit `.ToString()` call are ONE rule with ONE answer.
//
// Language spec §19.3 / §19.5 ("Patterns" / "Type patterns"): a type
// pattern `var q: T` is the type test — it matches when the scrutinee is-a
// `T` — and only non-null values match.
//
//   spec  §31.4   `public record ExceptionInfo(TypeName: string, Message: string, StackTrace: string);`
//   stdlib §4.8   `public record DictionaryEntry<K, V>(Key: K, Value: V);`
//   stdlib §2.15  `public record JsonOptions(Indented: bool, IndentWidth: int, AllowTrailingCommas: bool, IgnoreUnknownFields: bool, MaxDepth: int);`
//
// ⇒ A built-in record is a record: it renders its declared components, it
// boxes into `Object` like a user record (§8.6), and a type pattern over it
// is the runtime type test the boxed record's own identity answers.
//
// THE DEFECT (issue #11371, round 3, MEASURED on the round-2 tip
// a987cc233).
//
//   * `o.ToString()` on a boxed `ExceptionInfo` → the EMPTY STRING;
//   * `$"{o}"` on the same boxed value → the EMPTY STRING;
//   * `r.ToString()` on an UNBOXED `ExceptionInfo` → REFUSED at compile
//     time ("member `ToString` on `ExceptionInfo` is declared via the
//     universal Object contract … but is not yet implemented by this
//     compiler for this receiver");
//   * `$"{r}"` on the same unboxed value → the EMPTY STRING;
//   * the same four for `JsonOptions` (stdlib §2.15);
//   * `de.ToString()` on an UNBOXED `DictionaryEntry` → REFUSED at compile
//     time (stdlib §4.8's own closed surface);
//   * `case o of var q: ExceptionInfo => …, _ => …` → in STATEMENT position
//     the whole `case` ran NO arm at all (the mandatory `_` skipped too);
//     in EXPRESSION position `case.end` was left unterminated (a
//     malformed-IR ICE).
//
// THE FIX.
//
//   * ONE text path for the whole family (`emitBuiltinRecordToString` —
//     `emitValueToString` + `collectBuiltinRecordMembers`, the same member
//     list the equality (§9.1) and the hash (§8.3) read), so the boxed
//     `o.ToString()`, the boxed `$"{o}"`, the unboxed `r.ToString()` and
//     the unboxed `$"{r}"` are ONE answer — the user twin's.
//
// Cite: §8.5, §9.1, §18.5, §19.3, §19.5, §31.4, v0.376; stdlib §4.8,
// stdlib §2.15, v0.376.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <vector>

#include "driver/Driver.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The USER TWIN of `ExceptionInfo` (spec §31.4) — the control every row
// compares against: the same three components, the same declaration order,
// declared as an ordinary user record. Its text is
// `EInfo(TypeName: T1, Message: M1, StackTrace: S1)`.
const char* kEInfoDecl =
    "public record EInfo(TypeName: string, Message: string, StackTrace: string);\n";

// The USER TWIN of `JsonOptions` (stdlib §2.15).
const char* kJOptDecl =
    "public record JOpt(Indented: bool, IndentWidth: int,\n"
    "                   AllowTrailingCommas: bool, IgnoreUnknownFields: bool,\n"
    "                   MaxDepth: int);\n";

// The USER TWIN of `DictionaryEntry<K, V>` (stdlib §4.8).
//
// ⚠ NOT a GENERIC twin: the BOXED text of a generic USER record is a
// PRE-EXISTING, SEPARATE defect (it reads the wrong payload slot — the
// unboxed spelling is right, the boxed one is garbage), measured on the
// base as well, and it is NOT this issue's subject. The twin here is the
// non-generic shape, whose four spellings are all right.
const char* kDEntryDecl =
    "public record DEntry(Key: string, Value: string);\n";

// A program whose body is `body`; the driver prints each line.
std::string program(const std::string& body,
                    const std::string& decls = std::string()) {
    return
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "import System.Serialization;\n"
        + decls +
        "public class Program\n"
        "  public static method Main(): int\n"
        + body +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The row's oracle: the program must COMPILE, RUN to completion, print
// EXACTLY `expected` (one line per printed line) and exit 0.
//
// `runAot` fills `diagnostics` only on a REJECT, so a row that asserts on
// the output is not vacuous on a program that compiles: the expected text is
// read off the program's own stdout, and it is compared EXACTLY — a stray
// extra line (a duplicated value, a count that did not change) fails the
// row, where a substring test would not.
void expectOutput(const std::string& body,
                  std::initializer_list<const char*> expected,
                  const std::string& decls = std::string()) {
    JitResult r = runAot(program(body, decls));
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string want;
    for (const char* e : expected) {
        if (!want.empty()) want += "\n";
        want += e;
    }
    BEZEL_EXPECT_EQ(r.stdoutText, want + "\n");
}

}  // namespace

// ── §8.5 / §9.1: the four spellings of one rule, one answer ──────────────
//
// The built-in record renders its DECLARED COMPONENTS (§9.1's
// positional-record listing) — and the equivalent user record renders the
// same shape, so the two agree.
//
// The BOXED spellings (`o.ToString()` and `$"{o}"`) and the UNBOXED ones
// (`r.ToString()` and `$"{r}"`) are ONE rule (§8.5's first sentence puts the
// interpolation hole under the same `ToString`), so all four answer alike.
//
// The BOXED pair alone is a BOUNDARY CONTROL for the `DictionaryEntry`
// member: it was already right before this fix (the entry had a text path
// of its own), so it is folded into the row that also asserts the UNBOXED
// spelling — which was REFUSED then — rather than standing as a row of its
// own.
BEZEL_TEST(builtin_record_tostring_11371,
           exceptioninfo_four_spellings_render_the_declared_components) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var o: Object := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var e := new EInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var p: Object := new EInfo(\"T1\", \"M1\", \"S1\");\n"
        "    Console.WriteLine(r.ToString());\n"
        "    Console.WriteLine($\"{r}\");\n"
        "    Console.WriteLine(o.ToString());\n"
        "    Console.WriteLine($\"{o}\");\n"
        "    Console.WriteLine(e.ToString());\n"
        "    Console.WriteLine($\"{e}\");\n"
        "    Console.WriteLine(p.ToString());\n"
        "    Console.WriteLine($\"{p}\");\n",
        {"ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)"},
        kEInfoDecl);
}

// The same four spellings for `JsonOptions` (stdlib §2.15) — FIVE
// components, in declaration order, each rendered by its own type's
// `ToString` (§8.5's component rule: a `bool` renders "True"/"False", an
// `int` renders its digits).
BEZEL_TEST(builtin_record_tostring_11371,
           jsonoptions_four_spellings_render_the_declared_components) {
    expectOutput(
        "    var r := new JsonOptions(true, 2, false, true, 5);\n"
        "    var o: Object := new JsonOptions(true, 2, false, true, 5);\n"
        "    var e := new JOpt(true, 2, false, true, 5);\n"
        "    var p: Object := new JOpt(true, 2, false, true, 5);\n"
        "    Console.WriteLine(r.ToString());\n"
        "    Console.WriteLine($\"{r}\");\n"
        "    Console.WriteLine(o.ToString());\n"
        "    Console.WriteLine($\"{o}\");\n"
        "    Console.WriteLine(e.ToString());\n"
        "    Console.WriteLine($\"{e}\");\n"
        "    Console.WriteLine(p.ToString());\n"
        "    Console.WriteLine($\"{p}\");\n",
        {"JsonOptions(Indented: True, IndentWidth: 2, AllowTrailingCommas: "
         "False, IgnoreUnknownFields: True, MaxDepth: 5)",
         "JsonOptions(Indented: True, IndentWidth: 2, AllowTrailingCommas: "
         "False, IgnoreUnknownFields: True, MaxDepth: 5)",
         "JsonOptions(Indented: True, IndentWidth: 2, AllowTrailingCommas: "
         "False, IgnoreUnknownFields: True, MaxDepth: 5)",
         "JsonOptions(Indented: True, IndentWidth: 2, AllowTrailingCommas: "
         "False, IgnoreUnknownFields: True, MaxDepth: 5)",
         "JOpt(Indented: True, IndentWidth: 2, AllowTrailingCommas: False, "
         "IgnoreUnknownFields: True, MaxDepth: 5)",
         "JOpt(Indented: True, IndentWidth: 2, AllowTrailingCommas: False, "
         "IgnoreUnknownFields: True, MaxDepth: 5)",
         "JOpt(Indented: True, IndentWidth: 2, AllowTrailingCommas: False, "
         "IgnoreUnknownFields: True, MaxDepth: 5)",
         "JOpt(Indented: True, IndentWidth: 2, AllowTrailingCommas: False, "
         "IgnoreUnknownFields: True, MaxDepth: 5)"},
        kJOptDecl);
}

// The same four spellings for `DictionaryEntry<K, V>` (stdlib §4.8) — the
// member whose components are the record's own TYPE ARGUMENTS, so the
// rendering recurses into them (§8.5's component rule).
//
// The BOXED pair was already right before this fix (the entry had a text
// path of its own); the UNBOXED pair was REFUSED. The row is red on the
// base because of the unboxed half.
BEZEL_TEST(builtin_record_tostring_11371,
           dictionaryentry_four_spellings_render_the_declared_components) {
    expectOutput(
        "    var r := new DictionaryEntry<string, string>(\"k1\", \"v1\");\n"
        "    var o: Object := new DictionaryEntry<string, string>(\"k1\", \"v1\");\n"
        "    var e := new DEntry(\"k1\", \"v1\");\n"
        "    var p: Object := new DEntry(\"k1\", \"v1\");\n"
        "    Console.WriteLine(r.ToString());\n"
        "    Console.WriteLine($\"{r}\");\n"
        "    Console.WriteLine(o.ToString());\n"
        "    Console.WriteLine($\"{o}\");\n"
        "    Console.WriteLine(e.ToString());\n"
        "    Console.WriteLine($\"{e}\");\n"
        "    Console.WriteLine(p.ToString());\n"
        "    Console.WriteLine($\"{p}\");\n",
        {"DictionaryEntry(Key: k1, Value: v1)",
         "DictionaryEntry(Key: k1, Value: v1)",
         "DictionaryEntry(Key: k1, Value: v1)",
         "DictionaryEntry(Key: k1, Value: v1)",
         "DEntry(Key: k1, Value: v1)", "DEntry(Key: k1, Value: v1)",
         "DEntry(Key: k1, Value: v1)", "DEntry(Key: k1, Value: v1)"},
        kDEntryDecl);
}

// A component that is ITSELF a record renders by its own rule (§8.5's
// component rule: "Each component renders as its own `ToString` renders
// it") — the nested `ExceptionInfo` inside the entry's `Key`.
BEZEL_TEST(builtin_record_tostring_11371,
           a_record_component_renders_by_its_own_rule) {
    expectOutput(
        "    var ei := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var r := new DictionaryEntry<ExceptionInfo, string>(ei, \"v1\");\n"
        "    var o: Object := new DictionaryEntry<ExceptionInfo, string>(ei, \"v1\");\n"
        "    var e := new DEntry2(ei, \"v1\");\n"
        "    Console.WriteLine(r.ToString());\n"
        "    Console.WriteLine(o.ToString());\n"
        "    Console.WriteLine($\"{r}\");\n"
        "    Console.WriteLine($\"{o}\");\n"
        "    Console.WriteLine(e.ToString());\n",
        {"DictionaryEntry(Key: ExceptionInfo(TypeName: T1, Message: M1, "
         "StackTrace: S1), Value: v1)",
         "DictionaryEntry(Key: ExceptionInfo(TypeName: T1, Message: M1, "
         "StackTrace: S1), Value: v1)",
         "DictionaryEntry(Key: ExceptionInfo(TypeName: T1, Message: M1, "
         "StackTrace: S1), Value: v1)",
         "DictionaryEntry(Key: ExceptionInfo(TypeName: T1, Message: M1, "
         "StackTrace: S1), Value: v1)",
         "DEntry2(Key: ExceptionInfo(TypeName: T1, Message: M1, "
         "StackTrace: S1), Value: v1)"},
        "public record DEntry2(Key: ExceptionInfo, Value: string);\n");
}

// An EMPTY component renders as the empty text — the listing's shape is
// the same, the value is the empty string (§8.5's component rule: the
// component renders as its own `ToString` renders it, and a string's
// `ToString` is identity (§9.6)).
BEZEL_TEST(builtin_record_tostring_11371,
           an_empty_component_renders_as_the_empty_text) {
    expectOutput(
        "    var r := new ExceptionInfo(\"\", \"\", \"\");\n"
        "    var o: Object := new ExceptionInfo(\"\", \"\", \"\");\n"
        "    Console.WriteLine(r.ToString());\n"
        "    Console.WriteLine($\"{r}\");\n"
        "    Console.WriteLine(o.ToString());\n"
        "    Console.WriteLine($\"{o}\");\n",
        {"ExceptionInfo(TypeName: , Message: , StackTrace: )",
         "ExceptionInfo(TypeName: , Message: , StackTrace: )",
         "ExceptionInfo(TypeName: , Message: , StackTrace: )",
         "ExceptionInfo(TypeName: , Message: , StackTrace: )"});
}

// The built-in record BOXES into `Object` (§8.6) like a user record, so a
// BOXED built-in record held in an `Array<Object>` renders by the same
// rule — and the array's own element read is the same value.
BEZEL_TEST(builtin_record_tostring_11371,
           a_built_in_record_boxed_in_an_array_object_renders_the_same) {
    expectOutput(
        "    var a := new Array<Object>();\n"
        "    a.Add(new ExceptionInfo(\"T1\", \"M1\", \"S1\"));\n"
        "    var b := new Array<Object>();\n"
        "    b.Add(new EInfo(\"T1\", \"M1\", \"S1\"));\n"
        "    Console.WriteLine(a[0].ToString());\n"
        "    Console.WriteLine($\"{a[0]}\");\n"
        "    Console.WriteLine(b[0].ToString());\n"
        "    Console.WriteLine($\"{b[0]}\");\n",
        {"ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)"},
        kEInfoDecl);
}

// A GENERIC type parameter bound to a built-in record renders by the
// SUBSTITUTED type's rule (§14.2: "all type-pattern rules then apply to
// the substituted type") — the same answer the concrete receiver gives.
BEZEL_TEST(builtin_record_tostring_11371,
           a_generic_type_parameter_bound_to_a_built_in_record_renders_it) {
    expectOutput(
        "    Console.WriteLine(Helper.Show(new ExceptionInfo(\"T1\", \"M1\", \"S1\")));\n"
        "    Console.WriteLine($\"{Helper.Show(new ExceptionInfo(\"T1\", \"M1\", "
        "\"S1\"))}\");\n"
        "    Console.WriteLine(Helper.Show(new EInfo(\"T1\", \"M1\", \"S1\")));\n"
        "    Console.WriteLine($\"{Helper.Show(new EInfo(\"T1\", \"M1\", \"S1\"))}\");\n",
        {"ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)",
         "EInfo(TypeName: T1, Message: M1, StackTrace: S1)"},
        kEInfoDecl + std::string("public class Helper\n"
                                 "  static method Show<T>(v: T): string => "
                                 "v.ToString();\n"
                                 "end Helper;\n"));
}

// ── §28.9 / §4.6: the rendering is a FRESH string, and it is discharged ───
//
// §8.5's rendering of a record is a fresh `bz.string` (the §4.6
// runtime-managed tier), so every consumer of it owes it exactly ONE
// release (§28.9: the value must be reclaimed; §28.3: "every owned value is
// disposed exactly once on every path").
//
// These rows run under the ASan/LSan oracle (`runAotChecked`), so a
// stranded reference is a FAILURE, not a silent leak.
//
// RED without this fix: the consumer-side classification
// (`Emitter::isPlusOneStringProducer`) did not recognise the built-in
// record's `.ToString()` as a producer (the built-in records carry no user
// `ast::TypeDecl`, so the arm that reads `TypeDeclKind::Record` could not
// see them), so the binding RETAINED the render instead of taking its +1 —
// and the producer's own +1 was never dropped: MEASURED, 89 bytes in 2
// allocations for the concrete spelling and 178 bytes in 4 allocations for
// the generic-`T` spelling, over a 200-iteration loop. The USER twin
// (`record EInfo(…)`) was clean on the same programs.
namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// The BIND path: `var s := r.ToString();` takes the render's +1 (it is the
// producer's own reference), and the scope-end release drops it exactly
// once.
BEZEL_TEST(builtin_record_tostring_11371,
           the_render_bound_to_a_local_is_discharged_spec_28_9) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public record EInfo(TypeName: string, Message: string, "
        "StackTrace: string);\n"
        "public class Helper\n"
        "  static method Show<T>(v: T): string => v.ToString();\n"
        "end Helper;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var r := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var e := new EInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var n := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var a := r.ToString();\n"
        "      var b := e.ToString();\n"
        "      var c := Helper.Show(r);\n"
        "      var d := Helper.Show(e);\n"
        "      n := n + a.Length + b.Length + c.Length + d.Length;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 × (56 + 48 + 56 + 48) — the two renderings' lengths, added up.
    BEZEL_EXPECT_EQ(r.stdoutText, "41600\n");
    assertNoLeak(r);
}

// The CALL-ARGUMENT path: `Console.Write(r.ToString())` renders the
// argument (§8.5) and the render is discharged after the write.
BEZEL_TEST(builtin_record_tostring_11371,
           the_render_written_to_the_console_is_discharged_spec_28_9) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public record EInfo(TypeName: string, Message: string, "
        "StackTrace: string);\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var r := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var e := new EInfo(\"T1\", \"M1\", \"S1\");\n"
        "    for var i in 0..<200 do\n"
        "      Console.Write(r.ToString());\n"
        "      Console.Write(e.ToString());\n"
        "    end;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    std::string want;
    for (int i = 0; i < 200; ++i) {
        want += "ExceptionInfo(TypeName: T1, Message: M1, StackTrace: S1)";
        want += "EInfo(TypeName: T1, Message: M1, StackTrace: S1)";
    }
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
    assertNoLeak(r);
}

// ── §19.3 / §19.5: the type pattern over a built-in record ───────────────
//
// A type pattern `var q: T` is the type test (§19.3): the scrutinee is-a
// `T`. A built-in record BOXES into `Object` (§8.6) and the box carries
// the record's own runtime type identity (§12.7), so a boxed built-in
// record IS-A built-in record — the arm runs.
//
// Before this fix the typed binding matched no arm at all: in STATEMENT
// position the whole `case` ran no arm (the mandatory `_` skipped too), and
// in EXPRESSION position `case.end` was left unterminated.
BEZEL_TEST(builtin_record_tostring_11371,
           a_type_pattern_over_a_built_in_record_runs_its_arm_in_statement_position) {
    expectOutput(
        "    var o: Object := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var n := 0;\n"
        "    case o of\n"
        "      var q: ExceptionInfo => do n := n + 1; end,\n"
        "      _ => do n := n + 10; end\n"
        "    end case;\n"
        "    Console.WriteLine(n);\n",
        {"1"});
}

// The same pattern in EXPRESSION position — the arm's value is the answer.
BEZEL_TEST(builtin_record_tostring_11371,
           a_type_pattern_over_a_built_in_record_runs_its_arm_in_expression_position) {
    expectOutput(
        "    var o: Object := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var n := (case o of var q: ExceptionInfo => 7, _ => 9);\n"
        "    Console.WriteLine(n);\n",
        {"7"});
}

// A built-in record that is NOT the pattern's type does not match it — the
// `_` arm runs instead (§19.5: the pattern matches only a value of its own
// type).
//
// The pattern's type is `JsonOptions` and the value is an `ExceptionInfo`,
// so the type test must answer FALSE. The row is RED without this fix: on
// the base the built-in record pattern matched NO arm at all (the whole
// `case` ran nothing), so the `_` arm — which MUST run here — never ran
// either and the count stayed 0. It is the boundary control for the type
// test: a fix that made every built-in record's type pattern match
// (a blanket "is a built-in record" instead of the box's own runtime type
// identity) would take the `JsonOptions` arm and fail this row.
BEZEL_TEST(builtin_record_tostring_11371,
           a_type_pattern_over_a_different_built_in_record_does_not_match) {
    expectOutput(
        "    var o: Object := new ExceptionInfo(\"T1\", \"M1\", \"S1\");\n"
        "    var n := 0;\n"
        "    case o of\n"
        "      var q: JsonOptions => do n := n + 1; end,\n"
        "      _ => do n := n + 10; end\n"
        "    end case;\n"
        "    Console.WriteLine(n);\n",
        {"10"});
}
