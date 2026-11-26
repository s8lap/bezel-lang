// fix #9445 (§9.5, v0.360) — the `with` copy of a built-in RECORD.
//
// THE DEFECT (#9445). A `with` expression on one of the built-in RECORDS the
// compiler models WITHOUT a user `TypeDecl` silently DROPPED its
// init-assignment: the new value kept the SOURCE's component.  MEASURED on
// r30-c1 (09c810252) with the issue's own repro:
//
//     var d := new DictionaryEntry<string, int>("k", 1);
//     var e := d with(Value := 2);
//     Console.WriteLine(e.Value);
//       -> COMPILES (exit 0, NO diagnostic) and PRINTS 1 — the SOURCE's
//          Value, not the 2 the init-assignment asks for.
//
// The same shape over the other declaration-less built-in records:
// `ExceptionInfo` with `Message := "other"` printed "M" (the SOURCE's
// Message) and `JsonOptions` with `IndentWidth := 4` printed 2 (the SOURCE's
// IndentWidth).  Nothing was checked at all on these sources: an UNDECLARED
// target (`d with(Bogus := 2)`) and a wrong-typed replacement
// (`d with(Value := "not-an-int")`) both compiled clean and ran.
//
// THE ROOT CAUSE. §9.5's `with` is a RECORD copy — "`with` copies field
// values directly; it does not invoke the record's constructor … The result
// has the same static type as the source" — and the compiler models
// `DictionaryEntry<K, V>` (stdlib §4.8), `ExceptionInfo` (spec §31.4) and
// `JsonOptions` (stdlib §2.15) WITHOUT a user `TypeDecl`: each resolves to a
// declaration-less Named TypeRef.  So the two places that key on "the
// source's TypeDecl is a record's":
//
//   * sema (`ExprTypecheck_Exprs.cpp`'s `with` arm) found no record
//     TypeSymbol, so NO `with` target was validated at all — a name the
//     record does not declare and a replacement value of the wrong type were
//     both admitted;
//   * codegen (`Emitter::lowerWith`) found no record TypeSymbol, so it
//     returned the SOURCE value unchanged — the copy was never minted and
//     every init-assignment was dropped.
//
// THE FIX. The DECLARED components of those records are known to the
// compiler, so §9.5's target rule and §5.1's replacement-value rule apply to
// them exactly as they apply to a user record's, and the copy is minted from
// the source's own slots with the named ones replaced (each of the three
// lowers to a plain struct whose slots ARE its declared components, in
// declaration order).  The one table of those declarations is
// `src/sema/WithFamily.hpp`.
//
// THE ROWS. Every row below is RED on the base (09c810252): the value rows
// read the SOURCE's component there, and the rejection rows are SILENTLY
// ACCEPTED there.  The two CONTROL rows are green on the base by design (they
// pin what the fix must NOT change) and are red under the plausible wrong
// fixes the commit body names.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked — AOT harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The plain AOT oracle: compile + link + run the program, capturing stdout.
JitResult run(const std::string& src) {
    return runAot(src);
}

// True iff sema rejected `src` with at least one error diagnostic.
bool rejectedAtCompile(const std::string& src) {
    auto r = runAot(src);
    return !r.ran && r.diagnostics.hasErrors();
}

// Every diagnostic of `r`, one per line — the channel the sanitizer's report
// and LSan's SUMMARY line arrive on.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO. §9.5: "`with` copies field values directly … The result
// has the same static type as the source."  `d with(Value := 2)` over a
// `DictionaryEntry<string, int>` must produce an entry whose Value is 2.
//
// RED on the base: the base prints 1 (the SOURCE's Value).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445,
           dictionary_entry_value_replaces_the_source_value_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new DictionaryEntry<string, int>(\"k\", 1); "
        "    var e := d with(Value := 2); "
        "    Console.WriteLine(e.Value); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// ---------------------------------------------------------------------------
// spec §31.4: `ExceptionInfo(TypeName: string, Message: string, StackTrace:
// string)` — the same copy over the SECOND declared component.
//
// RED on the base: the base prints M (the SOURCE's Message).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445,
           exception_info_message_replaces_the_source_message_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var e := new ExceptionInfo(\"T\", \"M\", \"S\"); "
        "    var f := e with(Message := \"other\"); "
        "    Console.WriteLine(f.Message); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "other\n");
}

// ---------------------------------------------------------------------------
// stdlib §2.15: `JsonOptions(Indented: bool, IndentWidth: int, …)` — the
// same copy over an `int` component.
//
// RED on the base: the base prints 2 (the SOURCE's IndentWidth).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445,
           json_options_indent_width_replaces_the_source_value_9_5) {
    auto r = run(
        "module M; import System; import System.Serialization; "
        "public class Program "
        "  public static method Main(): int "
        "    var o := new JsonOptions(false, 2, false, false, 64); "
        "    var p := o with(IndentWidth := 4); "
        "    Console.WriteLine(p.IndentWidth); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n");
}

// ---------------------------------------------------------------------------
// §9.5 (#876): "The named fields must be auto-generated positional-field
// properties (regardless of their read-only status), auto-properties
// declared in the record body, or public fields."  A name the record does not
// declare is a compile error.
//
// RED on the base: the base admits it SILENTLY (and drops the assignment).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445, with_rejects_an_undeclared_target_9_5) {
    BEZEL_EXPECT_TRUE(rejectedAtCompile(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new DictionaryEntry<string, int>(\"k\", 1); "
        "    var e := d with(Bogus := 2); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// ---------------------------------------------------------------------------
// §5.1 (#875): the replacement value must be assignable to the component's
// DECLARED type (`Value: V`, here `int`).  A `string` is not.
//
// RED on the base: the base admits it SILENTLY (and drops the assignment).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445,
           with_rejects_a_wrong_typed_replacement_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtCompile(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new DictionaryEntry<string, int>(\"k\", 1); "
        "    var e := d with(Value := \"not-an-int\"); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// ---------------------------------------------------------------------------
// THE LEAK ROW. The `with` copy is a VALUE (a record has no disposer, §9.7 /
// §28), so a copy must not strand an allocation.  The row loops 200× inside
// ONE program — a one-shot leak repro can hide under the sanitizer's noise
// (lane contract §8) — and asserts the ACCUMULATED value on stdout (the
// total is 400, over the 8-bit exit-code channel).
//
// RED on the base: the base's copy carries the SOURCE's value, so the total
// is 200.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445, with_over_200_iterations_is_leak_clean_9_5) {
    const std::string src =
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var d := new DictionaryEntry<string, int>(\"k\", 1); "
        "      var e := d with(Value := 2); "
        "      total := total + e.Value; "
        "    end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    // The skip is LOUD, not absorbed (aot_result_asserts.hpp): a green row
    // that ran no sanitizer proves nothing.
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(!sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}

// ---------------------------------------------------------------------------
// CONTROL 1 — the copy keeps every component the `with` does NOT name
// (§9.5: "All other fields keep their values from the source record.").  The
// Key is the source's.
//
// GREEN on the base (the base copies the source wholesale, so the Key is
// "k" there too) — and RED under the plausible wrong fix that replaces the
// WHOLE record with the replacement value, dropping the unnamed components.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445,
           the_copy_keeps_the_components_the_with_does_not_name_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new DictionaryEntry<string, int>(\"k\", 1); "
        "    var e := d with(Value := 2); "
        "    Console.WriteLine(e.Key); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "k\n");
}

// ---------------------------------------------------------------------------
// CONTROL 2 — a USER's own record keeps the ordinary record path: the
// `with` copy of a user record still carries the replacement.
//
// GREEN on the base — and RED under the plausible wrong fix that routes the
// built-in record path over the user record's too (the ADMITTING TWIN of the
// fix's own shape).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_record_9445, a_user_record_with_still_copies_9_5) {
    auto r = run(
        "module M; import System; "
        "public record Pair(A: int, B: int); "
        "public class Program "
        "  public static method Main(): int "
        "    var p := new Pair(1, 2); "
        "    var q := p with(B := 9); "
        "    Console.WriteLine(q.A); "
        "    Console.WriteLine(q.B); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n9\n");
}
