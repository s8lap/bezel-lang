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
//
// ---------------------------------------------------------------------------
// fix-forward #9481 — the rows this commit ADDS, after the review
// (r43-rev-m201-9481) REJECTED 36e9dcacd for two memory-unsafety defects
// the fix itself introduced:
//
//  (1) only the FIRST `with` over a type parameter was RECORDED, while
//      codegen minted the copy for EVERY `with` — so a second `with` was
//      never checked at any instantiation: an undeclared target compiled
//      (p19), a mistyped replacement value was stored into the substituted
//      record's field (p20), and an int stored into a string field SEGFAULTED
//      under ASan (p28).  The BASE was memory-safe on all three (it dropped
//      every init-assignment silently), so the unchecked copy turned an
//      ill-typed program into UB.
//
//  (2) a `T?` source at a record substitution OVERFLOWED the stack: the
//      codegen resolved the source's type parameter to the substitution
//      (`T := R`), which carries no `?`, so the BARE-record copy ran on the
//      §7.4 TAGGED `{i8, R}` carrier (p23).
//
// The three rows below are those probes: two REJECTION rows (p19, p28) that
// pin the specific diagnostic AND the line it is reported at, and one ASan
// ACCEPT row (p23) that pins the copy's value under the sanitizer, looped
// 200×.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot / runAotChecked — AOT harness
#include "test_harness.hpp"

#include <regex>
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

// fix-forward #9481 (review r43-rev-m201-9481, probe p19): TWO `with`s over
// the SAME type parameter, the SECOND naming a field the substituted record
// does not declare.
//
// The line numbers are part of the contract below: the second `with` is at
// line 6, the instantiation at line 10.
const char* kSecondWithUndeclaredTarget =
    "module M; import System;\n"
    "public record R(A: int, B: int);\n"
    "public class Program\n"
    "  public static method F<T>(x: T): T\n"
    "    var a := x with(A := 1);\n"
    "    var b := a with(Zzz := 2);\n"
    "    return b;\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var r := F(new R(5, 6));\n"
    "    Console.WriteLine(r.A.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// fix-forward #9481 (review r43-rev-m201-9481, probe p28): the same shape,
// but the SECOND `with` names a DECLARED field and supplies a value of the
// WRONG type — an `int` for a `string` field.  §5.1 admits no implicit
// int-to-string conversion (§4.6: "The compiler does not implicitly convert
// other types to `string`"), so the instantiation must be rejected.
//
// The line numbers are part of the contract below: the second `with` is at
// line 6, the instantiation at line 10.
const char* kSecondWithMistypedValue =
    "module M; import System;\n"
    "public record R(A: int, S: string);\n"
    "public class Program\n"
    "  public static method F<T>(x: T): T\n"
    "    var a := x with(A := 1);\n"
    "    var b := a with(S := 5);\n"
    "    return b;\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var r := F(new R(5, \"hello\"));\n"
    "    Console.WriteLine(r.S);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// fix-forward #9481 (review r43-rev-m201-9481, probe p23): a NULLABLE
// type-parameter source (`x: T?`) at a RECORD substitution.  §7.4's nullable
// record is the TAGGED `{i8, R}` carrier, so the §9.5 copy is made from the
// carrier's PAYLOAD and re-wrapped with the source's own tag.
//
// The copy is minted 200× (a one-shot leak/overflow repro can hide under
// the sanitizer's noise — lane contract §8), and the accumulated value goes
// to stdout.
const char* kNullableTypeParamSource =
    "module M; import System;\n"
    "public record R(A: int, B: int);\n"
    "public class Program\n"
    "  public static method F<T>(x: T?): T?\n"
    "    return x with(A := 1);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var r := F<R>(new R(5, 6));\n"
    "      total := total + r!.A;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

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

// The driver renders a compile-time rejection as `<path>:<line>:<col>:
// <message>`, one diagnostic per line, all packed into ONE Diagnostic
// (aot_support.hpp).  This returns the LINE the diagnostic carrying
// `needle` is reported at, or 0 when there is none.  It is what pins
// "the rejection lands at the INSTANTIATION site" (§3.6 rule 2) rather than
// at the definition site — the two are different lines of the program.
int diagnosticLineFor(const JitResult& r, const std::string& needle) {
    static const std::regex kLoc(R"(:(\d+):(\d+):)");
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t start = 0;
        while (start <= d.message.size()) {
            const std::size_t nl = d.message.find('\n', start);
            const std::string text = d.message.substr(
                start, nl == std::string::npos ? std::string::npos : nl - start);
            if (text.find(needle) != std::string::npos) {
                std::smatch m;
                if (std::regex_search(text, m, kLoc))
                    return std::stoi(m[1].str());
                return 0;
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
    return 0;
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

// ---------------------------------------------------------------------------
// fix-forward #9481 (review r43-rev-m201-9481, probe p19) — the SECOND
// `with` over the SAME type parameter, naming a field the substituted record
// does not declare.
//
// The defect this row pins.  The fix's codegen half mints a §9.5 copy for
// EVERY `with`, but the sema half recorded only the FIRST `with` over a
// parameter ("one is enough"), so every LATER `with` reached codegen
// UNCHECKED: `a with(Zzz := 2)` over a `T = R` instantiation compiled clean
// and the undeclared target was copied as if it were a field (the base
// dropped the assignment silently, so the base was memory-safe and this fix
// made an ill-typed program reach codegen).
//
// §9.5: "The named fields must be auto-generated positional-field
// properties …, auto-properties declared in the record body, or public
// fields" — so the instantiation is rejected (§3.6 rule 2), at ITS site.
//
// RED on the base AND on the rejected commit 36e9dcacd: both compile the
// program clean (the base silently drops the init; 36e9dcacd mints the copy
// for the unchecked `with`).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_second_with_over_the_same_type_parameter_is_rejected_9_5) {
    auto r = runAot(kSecondWithUndeclaredTarget);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The SPECIFIC diagnostic: §9.5's target rule, naming the field the
    // substituted record does not declare and the record it was judged
    // against.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "field `Zzz` does not exist in record `R`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§9.5"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§3.6 rule 2"));
    // The offending `with` is the SECOND one (line 6) — the first `with`
    // (line 5) names a declared field and is not reported.  This is what
    // distinguishes "every `with` is judged" from "the first `with` is
    // judged".
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the offending `with` is at line 6"));
    // ... and the rejection lands at the INSTANTIATION site (line 10), not
    // at the definition site (§3.6 rule 2).
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "field `Zzz`"), 10);
}

// ---------------------------------------------------------------------------
// fix-forward #9481 (review r43-rev-m201-9481, probe p28) — the SECOND
// `with` over the SAME type parameter, with a DECLARED target but a value of
// the WRONG type: an `int` for a `string` field.
//
// The defect this row pins.  With only the FIRST `with` recorded, this
// second one was never checked against the substituted record, and the
// codegen copy STORED the int into the string field — an AddressSanitizer
// SEGV on the next read of that field (the base dropped the assignment
// silently, so the base was memory-safe).
//
// §5.1: the replacement value must be implicitly convertible to the
// target's declared type, and §4.6: "The compiler does not implicitly
// convert other types to `string`" — so the instantiation is rejected
// (§3.6 rule 2), at ITS site.
//
// RED on the base AND on the rejected commit 36e9dcacd: the base compiles
// the program clean (silent drop); 36e9dcacd compiles it clean and then
// SEGFAULTS under ASan.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_second_with_with_a_mistyped_value_is_rejected_5_1) {
    auto r = runAot(kSecondWithMistypedValue);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The SPECIFIC diagnostic: §5.1's replacement-value rule, naming the
    // target the value was checked against.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "replacement value for `S`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
    // The offending `with` is the SECOND one (line 6) — the first `with`
    // (line 5) supplies an `int` for an `int` field and is not reported.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the offending `with` is at line 6"));
    // ... and the rejection lands at the INSTANTIATION site (line 10).
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "replacement value for `S`"), 10);
}

// ---------------------------------------------------------------------------
// fix-forward #9481 (review r43-rev-m201-9481, probe p23) — a NULLABLE
// type-parameter source (`x: T?`) at a RECORD substitution.
//
// The defect this row pins.  The fix's codegen half resolved the source's
// type parameter to the SUBSTITUTION (`T := R`), and the substitution
// carries no `?` — so the source's own nullability was dropped, and the
// §9.5 copy path ran the BARE-record copy on the §7.4 TAGGED `{i8, R}`
// carrier: a 24-byte store into the 8-byte record slot (AddressSanitizer:
// stack-buffer-overflow, WRITE of size 12).
//
// The fix keeps the nullability through `lowerWith`: the resolved type is
// COPIED and the copy's `nullable` is the source's, so the copy is made
// from the carrier's PAYLOAD and re-wrapped with the source's own tag (the
// #1273 shape) — a null source stays null, a present one keeps its values.
//
// The copy is minted 200× inside ONE program (lane contract §8) and the
// accumulated value goes to stdout under the ASan/LSan oracle.
//
// RED on the rejected commit 36e9dcacd: it overflows the stack (ASan
// reports it and the program dies).  GREEN on the base (the base drops the
// init-assignment silently and prints the SOURCE's A — so the base's
// stdout is 1200, not 200).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_nullable_type_parameter_source_copies_at_a_record_substitution) {
    auto r = runAotChecked(kNullableTypeParamSource);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // A := 1 replaced (200 times over) — the copy, not the source.
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("stack-buffer-overflow") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(!sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}

// ===========================================================================
// fix-forward 2 #9481 — the rows this commit ADDS, after the second review
// (r43-rev-m201-9481-ff1) REJECTED 8107ce33a for two remaining defects:
//
//  (1) a `with` reached through a CHAIN of generics (the #9527 shape) was
//      never judged: `F<T>` passes its own `T` to `G<T>`, whose body holds
//      the `with`, so G's only instantiation site has a bare type parameter
//      as its argument (unjudgeable there) and F's instantiations carried no
//      `with` use of their own — while codegen still minted the copy at
//      `G$spec$R`.  At `R(A: string, B: int)` the `int` 1 was stored into
//      the `string` slot `A`: AddressSanitizer SEGV in bz_string_to_utf8z
//      on the next read (probe n21b; the base r30-c1 printed "hello").
//
//      §3.6 rule 2 (v0.360): "where a user declaration forms an
//      instantiation at a type argument that is or contains a type parameter
//      in scope — … a call `Eq<U>(a, b)` in the body of `F<U>` — a
//      requirement of that instantiation … is decided not at that site but at
//      the instantiations the declaration's own instantiations form by
//      substitution: … `F<R>` at each call where `Eq<R>` would be, through
//      any chain of such declarations, the diagnostic landing at the first
//      site whose argument decides the requirement and naming the chain."
//
//  (2) a FALSE rejection at a BUILT-IN record substitution: `F(0..<5)` over
//      `x with(Start := 1)` was rejected with "field `Start` does not exist
//      in record `Range`" (probe n25), while the concrete
//      `(0..<5) with(Start := 1)` is admitted and prints 1 (#9473; stdlib
//      §9.8 declares `Start` a positional component of `Range<T>`).
// ===========================================================================

namespace {

// Probe n21b of review r43-rev-m201-9481-ff1 (#9527's shape at a record
// whose `A` is a `string`).
const char* kChainMistypedValue =
    "module M; import System;\n"
    "public record R(A: string, B: int);\n"
    "public class Program\n"
    "  public static method G<T>(x: T): T\n"
    "    return x with(A := 1);\n"
    "  end G;\n"
    "  public static method F<T>(x: T): T\n"
    "    return G<T>(x);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var r := F(new R(\"hello\", 6));\n"
    "    Console.WriteLine(r.A);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Probe n22: the same chain at a NON-record substitution (`string`).
const char* kChainStringSubstitution =
    "module M; import System;\n"
    "public record R(A: int);\n"
    "public class Program\n"
    "  public static method G<T>(x: T): T\n"
    "    return x with(A := 1);\n"
    "  end G;\n"
    "  public static method F<T>(x: T): T\n"
    "    return G<T>(x);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var r := F(\"abc\");\n"
    "    Console.WriteLine(r);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The ADMITTING twin of the chain: a well-typed `with` through `F<T>` ->
// `G<T>` at a record substitution still copies — looped 200x under the
// ASan/LSan leg, the accumulated replaced field on stdout.
const char* kChainRecordCopies =
    "module M; import System;\n"
    "public record R(A: int, B: int);\n"
    "public class Program\n"
    "  public static method G<T>(x: T): T\n"
    "    return x with(A := 1);\n"
    "  end G;\n"
    "  public static method F<T>(x: T): T\n"
    "    return G<T>(x);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var r := F(new R(5, 6));\n"
    "      total := total + r.A + r.B;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Probe n25: a `with` over `T` at the BUILT-IN record `Range<int>`.
const char* kRangeSubstitution =
    "module M; import System;\n"
    "public class Program\n"
    "  public static method F<T>(x: T): T\n"
    "    return x with(Start := 1);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    var r := F(0..<5);\n"
    "    Console.WriteLine((r.Start ?? -1).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

} // namespace

// ---------------------------------------------------------------------------
// (1) THE CHAIN, a mistyped replacement value.  §5.1: the replacement value
// must be implicitly convertible to the target's declared type; §4.6: "The
// compiler does not implicitly convert other types to `string`".  At
// `F<R>`, `G<R>` would be formed, and `G<R>`'s `with` stores an `int` into
// the `string` field `A` — so `F<R>` is rejected at ITS call (line 11), the
// first site whose argument decides the requirement, naming the chain
// (G's instantiation at line 8) and the offending `with` (line 5).
//
// RED on 8107ce33a: compiles clean, then AddressSanitizer SEGV.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_with_reached_through_a_generic_chain_is_judged_at_the_chains_instantiation_3_6) {
    auto r = runAot(kChainMistypedValue);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "replacement value for `A`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the offending `with` is at line 5, reached through the generic "
           "instantiation at line 8"));
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "replacement value for `A`"), 11);
}

// ---------------------------------------------------------------------------
// (1) THE CHAIN at a NON-record substitution.  §9.5: "The source expression
// must be **record-typed**" — at `F<string>`, `G<string>` would be formed,
// so `F<string>` is rejected at its call (line 11), naming the chain.
//
// RED on 8107ce33a: compiles clean.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_with_reached_through_a_generic_chain_at_a_string_is_rejected_9_5) {
    auto r = runAot(kChainStringSubstitution);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "at type substitution `string` the source is a `string`, and "
           "`with` requires a record-typed source"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "(line 5, reached through the generic instantiation at line 8)"));
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "at type substitution `string`"), 11);
}

// ---------------------------------------------------------------------------
// (1) CONTROL: the chain's ADMITTING twin.  §9.5: at `T = R` the source IS
// record-typed, so the copy carries the replacement: (1 + 6) * 200 = 1400.
// Green on 8107ce33a by design (it pins what the chain propagation must NOT
// reject); red under the wrong fix that rejects every instantiation whose
// argument is a type parameter, and on r30-c1 (which drops the `A := 1`:
// 2200).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_well_typed_with_through_a_generic_chain_still_copies) {
    auto r = runAotChecked(kChainRecordCopies);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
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
// (2) A BUILT-IN record substitution.  Spec §16.3 / stdlib §9.8 declare
// `public record Range<T>` with `Start: T?` a positional component, and §9.5
// admits it as a `with` target — the concrete `(0..<5) with(Start := 1)` is
// admitted (#9473).  At `T = Range<int>` the copy carries the replacement.
//
// RED on 8107ce33a: REJECTED with "field `Start` does not exist in record
// `Range`".
// ---------------------------------------------------------------------------
BEZEL_TEST(with_type_param_source_9481,
           a_with_over_a_type_parameter_at_a_range_substitution_copies_9_5) {
    auto r = runAotChecked(kRangeSubstitution);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("does not exist in record") == std::string::npos);
}
