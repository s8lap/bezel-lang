// Spec-derived regression test for issue #10756 — a `case` PATTERN whose
// OPERAND is a nullable `int?` (a range pattern's bound, a relational
// pattern's operand) ICEd the compiler (the campaign:nullable-carrier family
// of #2605 / #2614 / #2618 / #6674 / #7621 / #2625 / #9440).
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.361) ────────────────────────────────
//
// spec §19.3 "Inclusive and exclusive ranges", verbatim: "A range pattern's
//   bounds are read at the scrutinee's type as a range literal is target-typed
//   at the left operand of `in` (§16.1, §17.5): over an integer or `char`
//   scrutinee each written bound converts to the scrutinee's type under §5.1
//   (a constant by its value, and a bound that does not is a compile error at
//   the pattern — a pattern has no fallback to the bounds' own type, since it
//   converts its scrutinee to nothing)"; §19.3 "Relational patterns", verbatim:
//   "Compares the scrutinee against the right-hand operand, under the
//   intrinsic ordering of the scrutinee's type".
// spec §5.1 "Nullable conversions", verbatim: "Each implicit conversion of
//   this section also lifts to the nullable forms: `S?` implicitly converts to
//   `T?` whenever `S` implicitly converts to `T`" — so `int?` NEVER converts
//   to `int`.
// spec §7.4 "How narrowing is established" + §22.6 "The argument's static
//   type", verbatim: "a read of a binding §7.4 has narrowed non-null is of its
//   non-nullable type" — so a NARROWED `int?` operand IS the `int` it denotes
//   and converts (identity) over an `int` scrutinee.
// spec §7.3: `null` is a compile error at a non-nullable target.
//
// ⇒ a NARROWED `int?` operand is admitted and must be lowered AT `int`; an
//   operand that is STILL nullable is a compile error AT THE PATTERN (§19.3 +
//   §5.1) — never a compiler ICE.
//
// ─── THE DEFECT (MEASURED on the base r30-c1 @ 245fe4a20) ──────────────────
//
// A pattern's operands are visited as ORDINARY EXPRESSIONS (the arm walk
// visits the range's `lo` / `hi` and the relational pattern's operand one by
// one), so the `RangeExpr` arm of `visitChildren` — where #9440's publish and
// §7 gate live for a range LITERAL's endpoint — never runs for them: the
// narrowed read was never PUBLISHED (`SemaContext::markNarrowedValueRead`), so
// codegen's shared #6674 unwrap never extracted the payload of the
// `{i8 hasValue; int}` carrier, and the carrier reached the ICmp:
//
//   case x of 0..n => …   (n a §7.4-NARROWED `int?`)
//       Both operands to ICmp instruction are not of the same type!
//         %10 = icmp sle i32 %7, { i8, i32 } %9
//       bezelc: codegen error: IR verification failed (malformed IR emitted)
//   case x of 0..n => …   (n an UN-narrowed `int?`)   → the same ICE
//   case x of > n  => …   (both spellings)           → the same ICE
//
// The oracle is the program's OUTPUT (the accept rows) and a located
// diagnostic (the refuse rows).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

// The issue's repro shape: a narrowed `int?` local, read at a pattern's
// operand.
std::string prog(const std::string& body) {
    return "module M; "
           "public class P "
           "  private static method N(f: bool, k: int): int? "
           "    if f then return k; end; return null; "
           "  end N; "
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end P;";
}

// A §7.4-NARROWED `int?` local: the declaration's initializer is a call that
// may return null, and the early-exit null test narrows it (§7.4 "How
// narrowing is established").
const char* kNarrowed = "    var n: int? := P.N(true, 5); "
                        "    if n = null then return 0; end;\n";

// An UN-narrowed `int?` local: the declaration's initializer is `null`, so no
// §7.4 fact is established.
const char* kUnnarrowed = "    var n: int? := null;\n";

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// with the program's own exit code and the exact expected output, and
// neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// ACCEPT: a §7.4-NARROWED read is the `int` it denotes (§22.6, §19.3), so
// the pattern's operand is lowered AT `int` — not as the carrier.
// ===========================================================================

// The ISSUE'S OWN REPRO: `case x of 0..n` with a narrowed `int?` bound.
// Pre-fix: "Both operands to ICmp instruction are not of the same type!" →
// IR verification failed.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           issue_10756_narrowed_range_bound) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        "    var x := 3;\n"
        "    case x of 0..n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n")),
        "in");
}

// The WHOLE family of comparing patterns, in the two `case` FORMS (the
// statement and the expression) and the relational spelling — every operand
// read at the scrutinee's type.
// Pre-fix: the same ICE at each of them.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           narrowed_pattern_operand_family) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        // the range pattern, in-range
        "    var x := 3;\n"
        "    case x of 0..n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n"
        // the range pattern, out-of-range
        "    var y := 7;\n"
        "    case y of 0..n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n"
        // the RELATIONAL pattern (the same §19.3 rule family)
        "    case x of > n => Console.WriteLine(\"gt\"), "
        "_ => Console.WriteLine(\"le\") end case;\n"
        // the `case` EXPRESSION form — the same helper, the same arms
        "    var r := (case x of 0..n => 1, _ => 2);\n"
        "    Console.WriteLine(r);\n"
        // the LOW bound of the range — the spelling is `(n)..n`: a BARE
        // identifier at the head of a pattern is a NamedPattern (§A.7), so
        // the low bound must be a parenthesized expression.
        "    case x of (n)..n => Console.WriteLine(\"eq\"), "
        "_ => Console.WriteLine(\"ne\") end case;\n")),
        "in\nout\nle\n1\nne");
}

// The §7.4 "declaration's assignment" narrowing form — the local is assigned
// a value the compiler knows is non-null, so the read is narrowed without a
// null test.
// Pre-fix: the same ICE.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           narrowed_pattern_operand_decl_narrowing) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        "    var n: int? := 5;\n"
        "    var x := 3;\n"
        "    case x of 0..n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n")),
        "in");
}

// An alternative list's members are comparing patterns of the same kinds
// (§19.3), so the same rule applies to each of them.
// Pre-fix: the same ICE.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           narrowed_pattern_operand_alt_member) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        "    var n: int? := 5;\n"
        "    var x := 3;\n"
        "    case x of 0..n | 10..20 => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n")),
        "in");
}

// The ASAN/LSAN leg of the accept rows: the narrowed operand is lowered at
// `int` and read through the carrier's payload on every path.
// Pre-fix: the compiler aborted before the program ran.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           narrowed_pattern_operand_leak_200x) {
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "in\n";
    expectClean(runAotChecked(prog(
        std::string(kNarrowed) +
        "    var x := 3;\n"
        "    for var i in 0..<200 do\n"
        "      case x of 0..n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n"
        "    end;\n")),
        0, expected);
}

// ===========================================================================
// REFUSE: an operand that is STILL nullable is a compile error AT THE
// PATTERN (§19.3 + §5.1 + §7.3) — never an ICE in codegen.
// ===========================================================================

BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           issue_10756_unnarrowed_range_bound_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    var x := 3;\n"
        "    case x of 0..n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    // `!r.ran` alone cannot tell a genuine rejection from a crash: pair it
    // with the real-location discriminator.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the high bound of the range pattern is nullable"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7""19.3"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7""5.1"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

// The RELATIONAL pattern's operand is read the same way (§19.3 "Relational
// patterns") — so it is refused the same way.
// Pre-fix: the same ICE.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           issue_10756_unnarrowed_relational_operand_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    var x := 3;\n"
        "    case x of > n => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the operand of the relational pattern is nullable"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7""19.3"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

// The `case` EXPRESSION form is refused the same way (the same helper, the
// same arms).
// Pre-fix: the same ICE.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           issue_10756_unnarrowed_case_expression_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    var x := 3;\n"
        "    var r := (case x of 0..n => 1, _ => 2);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the high bound of the range pattern is nullable"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

// The LOW bound is refused the same way (§19.3 speaks of "each written
// bound"). The spelling is `(n)..5`: a BARE identifier at the head of a
// pattern is a NamedPattern (§A.7), so the low bound must be a parenthesized
// expression.
// Pre-fix: the same ICE.
BEZEL_TEST(codegen_narrowed_range_pattern_bound_10756,
           issue_10756_unnarrowed_low_bound_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    var x := 3;\n"
        "    case x of (n)..5 => Console.WriteLine(\"in\"), "
        "_ => Console.WriteLine(\"out\") end case;\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the low bound of the range pattern is nullable"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}
