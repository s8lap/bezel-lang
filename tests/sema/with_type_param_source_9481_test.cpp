// fix #9481 (§9.5, §3.6 rule 2, §14.1, v0.360) — a `with` over a
// TYPE-PARAMETER source.
//
// THE DEFECT (#9481).  §9.5 (v0.360), verbatim: "The source expression must
// be **record-typed**; `with` produces a copy with the named fields replaced
// — the original record value is unchanged."
//
// A `with` whose source's static type is a TYPE PARAMETER compiles clean and
// SILENTLY DISCARDS its init-assignment — at every instantiation, including
// the ones where the type argument IS a record.
//
// MEASURED on r30-c1 (the branch's base) with the issue's own repro:
//
//     public record R(A: int, B: int);
//     public static method F<T>(x: T): T
//       var y := x with(A := 1);
//       return y;
//     end F;
//     ...
//     var r := F(new R(5, 6));     // T = R, a RECORD
//     Console.WriteLine(r.A.ToString());
//     Console.WriteLine(r.B.ToString());
//       -> exit 0, prints "5" then "6" — the SOURCE's A; the 1 was DROPPED.
//
// THE ROOT CAUSE.  Two halves.
//
//  (1) The §9.5 GATE (`src/sema/ExprTypecheck_Exprs.cpp`'s `ast::WithExpr`
//      arm, reading the source's DECLARED kind through
//      `src/sema/WithFamily.hpp`'s `withSourceKind`) cannot classify a type
//      PARAMETER: §3.1's taxonomy of kinds has no kind for one, and the
//      kind is unknowable at the definition site — the parameter's
//      substitution decides it.  So the gate never fired, §9.5's TARGET rule
//      (keyed on the source's DECLARATION, which a type parameter does not
//      have) never ran either, and an UNDECLARED target name was admitted.
//
//  (2) The CODEGEN (`src/codegen/LlvmBackend_Exprs2.cpp`'s `lowerWith`)
//      mints the §9.5 copy from the source's DECLARATION, so for a type
//      parameter it had no record to copy and returned the SOURCE value
//      unchanged — the init-assignment vanished.
//
// THE FIX.
//
//  (1) The gate DEFERS (§3.6 rule 2): "A generic body type-checks under the
//      weakest assumption its constraints establish", and a requirement
//      "carried by a body's use of a type parameter … belongs to the
//      declaration that declares the parameter and is checked at that
//      declaration's instantiations".  The `with` over a type parameter is
//      recorded and judged at EVERY instantiation: at a RECORD substitution
//      the §9.5 copy is minted (§9.5's target rule and §5.1's
//      replacement-value rule are checked against the SUBSTITUTED record),
//      at any other substitution the instantiation is REJECTED at its site.
//
//  (2) The codegen resolves the type parameter to its CONCRETE substituted
//      type inside the monomorphized body (§14.1's monomorphization, the
//      #567 `resolveTypeParamRef` mechanism), so the §9.5 copy is minted for
//      the substituted record.
//
// THE ROWS.  Both REJECTION/COPY rows are RED on the base — with the src
// files reverted and `--no-results-cache`: the copy row prints "5" (the
// SOURCE's A) and the rejection row COMPILES CLEAN.  The CONTROL row is
// green on the base by design (it pins what the fix must NOT change) and is
// red under the plausible wrong fix the commit body names.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot / runAotChecked — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro: a `with` over a TYPE-PARAMETER source, at an
// instantiation whose type argument IS a record.
const char* kRecordSubstitution =
    "module M; import System; "
    "public record R(A: int, B: int); "
    "public class Program "
    "  public static method F<T>(x: T): T "
    "    var y := x with(A := 1); "
    "    return y; "
    "  end F; "
    "  public static method Main(): int "
    "    var r := F(new R(5, 6)); "
    "    Console.WriteLine(r.A.ToString()); "
    "    Console.WriteLine(r.B.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The same body at a PRIMITIVE substitution: §9.5 admits a record-typed
// source only, so this instantiation must be rejected AT ITS SITE (§3.6
// rule 2), not at the definition site.
const char* kPrimitiveSubstitution =
    "module M; import System; "
    "public class Program "
    "  public static method F<T>(x: T): T "
    "    var y := x with(A := 1); "
    "    return y; "
    "  end F; "
    "  public static method Main(): int "
    "    var n := F(5); "
    "    Console.WriteLine(n.ToString()); "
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
// THE ISSUE'S REPRO, at a RECORD substitution.  §9.5: "The source expression
// must be **record-typed**; `with` produces a copy with the named fields
// replaced — the original record value is unchanged."  At `T = R` the source
// IS record-typed, so the copy is minted and carries the replacement.
//
// RED on the base: the base prints "5" — the SOURCE's A; the init-assignment
// was silently dropped.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           with_over_a_type_parameter_source_copies_at_a_record_substitution) {
    auto r = runAotChecked(kRecordSubstitution);
    // The skip is LOUD, not absorbed (aot_result_asserts.hpp): a green row
    // that ran no sanitizer proves nothing.
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // A := 1 replaced, B := 6 carried — the copy, not the source.
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n6\n");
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
// The same body at a PRIMITIVE substitution.  §9.5 admits a record-typed
// source only, and §3.6 rule 2 judges the requirement "at that
// declaration's instantiations" — so the INSTANTIATION is rejected, at its
// own site, naming the offending type argument.
//
// RED on the base: the base COMPILES CLEAN and prints 5 (the source's
// value; the init-assignment silently dropped).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           with_over_a_type_parameter_source_is_rejected_at_a_primitive_substitution) {
    auto r = runAot(kPrimitiveSubstitution);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The rejection lands at the INSTANTIATION site (§3.6 rule 2) and names
    // the offending type argument.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is used as the source of a `with` expression in the generic body"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "rejected at the instantiation site"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§9.5"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§3.6 rule 2"));
    // The offending type argument is named, and the source's REAL kind is
    // stated (never a kind it does not have — the #9446 / #9447 precedent).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "at type substitution `int`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the source is primitive-typed"));
}

// ---------------------------------------------------------------------------
// CONTROL — the ADMITTING TWIN: a USER's own record keeps the ordinary
// record path, and §9.5's copy still carries the replacement.  The row
// loops 200× inside ONE program — a one-shot leak repro can hide under the
// sanitizer's noise (lane contract §8) — and asserts the ACCUMULATED value
// on stdout (over the 8-bit exit-code channel) under the ASan/LSan leg.
//
// GREEN on the base — and RED under the plausible wrong fix that rejects
// every source that is not a user-declared record (the twin would then be
// rejected too), and under the wrong fix that rejects the `with` over a
// type parameter at the DEFINITION site (which would also reject the
// issue's own repro).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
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
