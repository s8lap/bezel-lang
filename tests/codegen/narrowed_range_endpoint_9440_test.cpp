// Spec-derived regression test for issue #9440 — a §7.4-NARROWED nullable read
// used as a RANGE LITERAL's endpoint (`a.Slice(0..n)`) (the
// campaign:nullable-carrier family of #2605 / #2614 / #2618 / #6674 / #7621 /
// #2625).
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.361) ────────────────────────────────
//
// spec §16.1 "The element type of a range literal": "The literal is read as a
//   `Range<T>` when every written endpoint converts to `T` under §5.1 … and
//   each endpoint is then a `T`" — so a written endpoint is a `T` VALUE.
// spec §22.6 "The argument's static type": "a read of a binding §7.4 has
//   narrowed non-null is of its non-nullable type, as §7.11 reads it" — so a
//   §7.4-NARROWED `int?` is EXACT at that endpoint and is admitted.
// spec §5.1 "Nullable conversions": a conversion lifts to the nullable forms
//   only ("`S?` implicitly converts to `T?` whenever `S` implicitly converts to
//   `T`") — so an UN-narrowed `int?` reaches no `T` endpoint.
// spec §7.3: assigning `null` to a non-nullable target is a compile error, so
//   the `null` LITERAL is inapplicable at an endpoint too.
// spec §16.3: `Range<T>`'s T is restricted to the integer types and `char` —
//   and it is NON-nullable, so the endpoint of a `Range<int>` is an `int`.
//
// ─── THE DEFECT (MEASURED on the base r30-c1 @ a58e4fade) ──────────────────
//
// The shared unwrap is `Emitter::lowerExpr`'s #6674 unwrap, which extracts a
// narrowed read's payload ONCE — but it fires only for a read SEMA PUBLISHED
// (`SemaContext::markNarrowedValueRead`, the #7621 publish). A range
// literal's endpoints were NEVER published, so a narrowed endpoint kept its
// `{i8 hasValue; int}` carrier and every lowering that reads an endpoint
// sign-extended it:
//
//   * a §7.4-NARROWED read — a LEGAL endpoint (§22.6) — and the lowering's
//     `CreateSExt` on that carrier aborted the LLVM verifier ("SExt only
//     operates on integer"), a compile-time ICE on a legal program. Every
//     lowering that reads an endpoint was hit: the slice lowering
//     (`a.Slice(0..n)`, `a[0..n]`), the range-VALUE lowering (`var r := 0..n`),
//     the `in` fast path (`1 in 0..n`) and the counted loop
//     (`for var i in 0..n`);
//   * the same endpoint as the LOW endpoint (`a.Slice(n..2)`) was REFUSED with
//     "a `Range<T>` value requires T to be one of the integer types or `char` —
//     got `int?` (§16.3)" — a FALSE REJECTION, because the element type was
//     read from the endpoint's DECLARED type (`int?`) instead of its narrowed
//     static type (`int`);
//   * an UN-narrowed `int?` was ACCEPTED and ICEd the same way.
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

// The issue's repro shape: a narrowed `int?` local, read at a range
// literal's endpoint.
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

// A narrowed `int?` local, declared by the §7.4 "declaration's assignment"
// form, plus the early-exit null test that narrows it.
const char* kNarrowed = "    var n: int? := P.N(true, 2); "
                        "    if n = null then return 0; end;\n";

// An UN-narrowed `int?` local: the declaration's initializer is `null`, so
// no §7.4 fact is established (§7.4 "How narrowing is established").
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
// ACCEPT: a §7.4-NARROWED read is the `int` it denotes (§22.6), and every
// lowering that reads a range endpoint receives that `int` — not the carrier.
// ===========================================================================

// The ISSUE'S OWN REPRO: `a.Slice(0..n)` with a narrowed `int?` endpoint.
// Pre-fix: "SExt only operates on integer" → IR verification failed.
BEZEL_TEST(codegen_narrowed_range_endpoint_9440,
           issue_9440_slice_range_endpoint) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        "    var a := new Array<int>();\n"
        "    a.Add(1); a.Add(2); a.Add(3);\n"
        "    var sl := a.Slice(0..n);\n"
        "    Console.WriteLine(sl.Count);\n")),
        "3");
}

// Every lowering that reads a range endpoint, plus the LOW-endpoint form the
// base REFUSED outright (the §16.3 "got `int?`" false rejection).
// Pre-fix: "SExt only operates on integer" at each of them, and a false
// §16.3 rejection at the low endpoint.
BEZEL_TEST(codegen_narrowed_range_endpoint_9440,
           range_endpoint_narrowed_family) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        // the slice lowering (the issue's site)
        "    var a := new Array<int>();\n"
        "    a.Add(1); a.Add(2); a.Add(3);\n"
        "    var sl := a.Slice(0..n);\n"
        "    Console.WriteLine(sl.Count);\n"
        // the index position
        "    var sl2 := a[0..n];\n"
        "    Console.WriteLine(sl2.Count);\n"
        // the range-VALUE lowering
        "    var r := 0..n;\n"
        "    Console.WriteLine(r.End ?? 0);\n"
        // the `in` fast path
        "    Console.WriteLine(1 in 0..n);\n"
        // the counted loop
        "    for var i in 0..n do Console.WriteLine(i); end;\n"
        // the LOW endpoint — the form the base refused with "got `int?`"
        "    var sl3 := a.Slice(n..2);\n"
        "    Console.WriteLine(sl3.Count);\n")),
        "3\n3\n2\nTrue\n0\n1\n2\n1");
}

// The DISPOSAL path the fix reaches: the slice is a COPY-MATERIALISER
// (§15.6) and both the source array and the slice are discharged by their
// `using` declarations (§28.3). Looped 200x so a one-shot leak cannot hide
// under the sanitizer's noise, on the ASan/LSan oracle.
BEZEL_TEST(codegen_narrowed_range_endpoint_9440,
           range_endpoint_narrowed_slice_leak_200x) {
    expectClean(runAotChecked(prog(
        std::string(kNarrowed) +
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var a := new Array<int>();\n"
        "      a.Add(1); a.Add(2); a.Add(3);\n"
        "      using var sl := a.Slice(0..n);\n"
        "      total := total + sl.Count;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n")),
        0, "600\n");
}

// ===========================================================================
// REFUSE: an UN-narrowed `int?` (and the `null` literal) is no `T` endpoint
// (§16.1, §5.1, §7.3). Pre-fix these programs were ACCEPTED and then ICEd in
// codegen.
// ===========================================================================

BEZEL_TEST(codegen_narrowed_range_endpoint_9440,
           issue_9440_unnarrowed_endpoint_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    var a := new Array<int>();\n"
        "    a.Add(1);\n"
        "    var sl := a.Slice(0..n);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    // `!r.ran` alone cannot tell a genuine rejection from a crash: pair it
    // with the real-location discriminator.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the high endpoint of the range is nullable"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7""5.1"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

// The `null` LITERAL is inapplicable at every non-nullable target (§7.3) —
// and it is the spelling the §7.3 rule names.
BEZEL_TEST(codegen_narrowed_range_endpoint_9440,
           issue_9440_null_endpoint_refused) {
    auto r = runAot(prog(
        "    var a := new Array<int>();\n"
        "    a.Add(1);\n"
        "    var sl := a.Slice(0..null);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the high endpoint of the range is nullable"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}
