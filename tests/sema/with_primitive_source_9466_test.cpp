// fix #9466 (§9.5, v0.360) — a `with` over a PRIMITIVE or a `string` source.
//
// THE DEFECT (#9466). §9.5: "The source expression must be **record-typed**;
// `with` produces a copy with the named fields replaced — the original record
// value is unchanged."  A source that is a PRIMITIVE (§3.1's "Primitive value
// types") or a `string` (§3.1 / §4.6 — a reference type that is neither a
// record nor a class) is NOT record-typed, so §9.5 admits it not at all — and
// the compiler ADMITTED it, silently DROPPING the init-assignment.
//
// MEASURED on r30-c1 (the branch's base) with the issue's own repro:
//
//     var n := 5;
//     var m := n with(X := 1);
//       -> COMPILES (exit 0, NO diagnostic) and PRINTS 5 — the SOURCE's
//          value; the init-assignment is ignored.
//
//     var s: string := "abc";
//     var t := s with(Length := 1);
//       -> COMPILES (exit 0, NO diagnostic) and PRINTS "abc" — likewise
//          ignored.
//
// THE ROOT CAUSE.  The gate is `src/sema/ExprTypecheck_Exprs.cpp`'s
// `ast::WithExpr` arm, and it reads the source's DECLARED kind through
// `src/sema/WithFamily.hpp`'s `withSourceKind`.  That function classified
// only the NAMED type references — a source the compiler models with a user
// `ast::TypeDecl` or with a synthetic built-in symbol.  A PRIMITIVE source
// (and a `string` source, which the compiler models as a Primitive TypeRef
// with `PrimitiveType::String`) has NO declaration at all, so the function
// returned `Unknown` and the §9.5 gate never fired.  The `with`-TARGET
// validation is keyed on the same declaration (`srcTs`), so no target was
// checked either, and codegen — which has no record to copy — returned the
// SOURCE value unchanged: the init-assignment vanished.
//
// THE FIX.  `withSourceKind` now decides every kind §3.1 lists — the
// primitive value types, `string`, an inline array, a function type, the unit
// type and `Object` (the root CLASS, §8.1) — from the DECLARATION, and the
// §9.5 gate rejects each of them naming §9.5.  The diagnostic states the
// source's REAL kind (§3.1's taxonomy), so the reader is never sent after a
// remedy for a kind the source does not have.
//
// THE ROWS.  The three REJECTION rows are RED on the base: there the
// programs COMPILE CLEAN and print the SOURCE's value.  The two CONTROL rows
// are green on the base by design (they pin what the fix must NOT change) and
// are red under the plausible wrong fixes the commit body names.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot / runAotChecked — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro: a `with` over an `int` — a PRIMITIVE value type
// (§3.1), never a record.
const char* kIntSource =
    "module M; import System; "
    "public class Program "
    "  public static method Main(): int "
    "    var n := 5; "
    "    var m := n with(X := 1); "
    "    Console.WriteLine(m.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The issue's SECOND measured shape: a `with` over a `string` — a reference
// type (§3.1 / §4.6) that is neither a record nor a class.
const char* kStringSource =
    "module M; import System; "
    "public class Program "
    "  public static method Main(): int "
    "    var s: string := \"abc\"; "
    "    var t := s with(Length := 1); "
    "    Console.WriteLine(t.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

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
// THE ISSUE'S REPRO. §9.5: the source must be record-typed; a primitive is
// not, so the `with` is a compile error naming §9.5.
//
// RED on the base: the base compiles it clean and prints 5 (the SOURCE's
// value) — the init-assignment is silently ignored.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_primitive_source_9466,
           with_over_an_int_source_is_rejected_9_5) {
    auto r = runAot(kIntSource);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The source's REAL kind (§3.1's "Primitive value types") — never
    // "class-typed", never "enum-typed".
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "primitive-typed (`int`)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§9.5"));
    // ... and never the class-source wording, which would send the reader
    // after a class-typed remedy for a primitive source.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "this source is class-typed"));
}

// ---------------------------------------------------------------------------
// The issue's SECOND measured shape: the same rule over a `string` source.
//
// RED on the base: the base compiles it clean and prints "abc".
// ---------------------------------------------------------------------------
BEZEL_TEST(with_primitive_source_9466,
           with_over_a_string_source_is_rejected_9_5) {
    auto r = runAot(kStringSource);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is a "
           "`string`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§9.5"));
}

// ---------------------------------------------------------------------------
// A NULLABLE primitive (`int?`) — the same kind (§3.1's "Primitive value
// types"), so the same rejection; the diagnostic names the NULLABLE type.
//
// RED on the base: the base compiles it clean and runs.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_primitive_source_9466,
           with_over_a_nullable_primitive_source_is_rejected_9_5) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var n: int? := 5; "
        "    var m := n with(X := 1); "
        "    Console.WriteLine(m.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "primitive-typed (`int?`)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§9.5"));
}

// ---------------------------------------------------------------------------
// CONTROL 1 — the ADMITTING TWIN: a USER's own record keeps the ordinary
// record path, and §9.5's copy still carries the replacement (§9.5: "The
// result has the same static type as the source").
//
// The row loops 200× inside ONE program — a one-shot leak repro can hide
// under the sanitizer's noise (lane contract §8) — and asserts the
// ACCUMULATED value on stdout (the total is 400, over the 8-bit exit-code
// channel) under the ASan/LSan leg.
//
// GREEN on the base — and RED under the plausible wrong fix that rejects
// EVERY source that is not a user-declared record (the twin would then be
// rejected too).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_primitive_source_9466,
           with_over_a_user_record_source_still_copies_9_5) {
    const std::string src =
        "module M; import System; "
        "public record Point(X: int, Y: int); "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var p := new Point(1, 2); "
        "      var q := p with(Y := 99); "
        "      total := total + q.Y; "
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
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19800\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(!sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}

// ---------------------------------------------------------------------------
// CONTROL 2 — the BUILT-IN RECORD twin (#9445): a built-in record the spec /
// stdlib declares (`public record DictionaryEntry<K, V>`, stdlib §4.8) keeps
// the §9.5 copy, and the compiler still mints it.
//
// GREEN on the base — and RED under the plausible wrong fix that classifies a
// declaration-less source as "not a record" (the built-in record would then
// be rejected, and the copy the fix must not break would be lost).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_primitive_source_9466,
           with_over_a_builtin_record_source_still_copies_9_5) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new DictionaryEntry<string, int>(\"k\", 1); "
        "    var e := d with(Value := 2); "
        "    Console.WriteLine(e.Value.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}
