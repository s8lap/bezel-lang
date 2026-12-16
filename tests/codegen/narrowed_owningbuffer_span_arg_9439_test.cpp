// Spec-derived regression test for issue #9439 — a §7.4-NARROWED nullable read
// passed to `OwningBuffer<T>.AsSpan` / `AsReadOnlySpan`'s `start` / `length`
// (the campaign:nullable-carrier family of #2605 / #2614 / #2618 / #6674 /
// #7621 / #2625).
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.361) ────────────────────────────────
//
// spec §22.6 "The argument's static type": "a read of a binding §7.4 has
//   narrowed non-null is of its non-nullable type, as §7.11 reads it" — so a
//   §7.4-NARROWED `int?` is EXACT at an `int` parameter and is admitted.
// spec §5.1 "Nullable conversions": a conversion lifts to the nullable forms
//   only ("`S?` implicitly converts to `T?` whenever `S` implicitly converts
//   to `T`") — so `int?` NEVER converts to `int`, and an UN-narrowed `int?`
//   reaches no non-nullable parameter.
// spec §7.3: assigning `null` to a non-nullable target is a compile error, so
//   the `null` LITERAL is inapplicable at an `int` parameter.
// stdlib §4.14 (`OwningBuffer<T>`, `Span<T>`, `ReadOnlySpan<T>`): the buffer's
//   span-view factories declare a NON-nullable `int` at their `start` and
//   `length` positions — `AsSpan(start: int)`, `AsSpan(start: int, length:
//   int)` and the `AsReadOnlySpan` twins.
//
// ─── THE DEFECT (MEASURED on the base r30-c1 @ a58e4fade) ──────────────────
//
// `ExprTC::checkBuiltinCollectionCallArgs` gates the built-in COLLECTION
// surface's integer index parameters — the #2625 fix's `isIndexPosition` —
// but the `OwningBuffer<T>` family was not in that helper's recognized-family
// list, so the helper BAILED OUT before reaching the gate. The buffer's
// `start` / `length` positions were therefore ungated:
//
//   * a §7.4-NARROWED read — a LEGAL argument (§22.6) — reached the lowering
//     with its `{i8 hasValue; int}` carrier intact, and the lowering's
//     `CreateTrunc` on that carrier aborted the LLVM verifier ("Trunc only
//     operates on integer"), a compile-time ICE on a legal program;
//   * an UN-narrowed `int?` — an INADMISSIBLE argument (§5.1) — was accepted
//     at all, and the `null` LITERAL with it.
//
// The oracle is the program's OUTPUT (the accept rows) and a located §7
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

// The issue's repro shape: a narrowed `int?` local, read at
// `OwningBuffer<T>.AsSpan`'s `start` parameter.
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
const char* kNarrowed = "    var n: int? := P.N(true, 1); "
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
// ACCEPT: a §7.4-NARROWED read is the `int` it denotes (§22.6), and the
// buffer's span-view lowering receives that `int` — not the carrier.
// ===========================================================================

// The ISSUE'S OWN REPRO: `b.AsSpan(n)` with a narrowed `int?`.
// Pre-fix: "Trunc only operates on integer" → IR verification failed.
BEZEL_TEST(codegen_narrowed_owningbuffer_span_arg_9439,
           issue_9439_owningbuffer_asspan_narrowed_start) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        "    using var b := new OwningBuffer<int>(4);\n"
        "    var s := b.AsSpan(n);\n"
        "    Console.WriteLine(s.Length);\n")),
        "3");
}

// The whole family the issue names: `AsSpan` / `AsReadOnlySpan` at their
// `start` and `length` positions. Pre-fix: every one of these aborted the
// verifier.
BEZEL_TEST(codegen_narrowed_owningbuffer_span_arg_9439,
           owningbuffer_span_args_narrowed_family) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        // AsSpan(start: int)
        "    using var b := new OwningBuffer<int>(4);\n"
        "    var s1 := b.AsSpan(n);\n"
        "    Console.WriteLine(s1.Length);\n"
        // AsSpan(start: int, length: int)
        "    var s2 := b.AsSpan(n, 2);\n"
        "    Console.WriteLine(s2.Length);\n"
        // AsReadOnlySpan(start: int)
        "    var s3 := b.AsReadOnlySpan(n);\n"
        "    Console.WriteLine(s3.Length);\n"
        // AsReadOnlySpan(start: int, length: int)
        "    var s4 := b.AsReadOnlySpan(n, 2);\n"
        "    Console.WriteLine(s4.Length);\n")),
        "3\n2\n3\n2");
}

// The DISPOSAL path the fix reaches: the buffer's storage is released by its
// destructor (§4.14) and the span views are borrows of it (§28.3). Looped
// 200x so a one-shot leak cannot hide under the sanitizer's noise, on the
// ASan/LSan oracle.
BEZEL_TEST(codegen_narrowed_owningbuffer_span_arg_9439,
           owningbuffer_span_args_narrowed_leak_200x) {
    expectClean(runAotChecked(prog(
        std::string(kNarrowed) +
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var b := new OwningBuffer<int>(4);\n"
        "      var s := b.AsSpan(n);\n"
        "      total := total + s.Length;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n")),
        0, "600\n");
}

// ===========================================================================
// REFUSE: an UN-narrowed `int?` (and the `null` literal) reaches no
// non-nullable parameter (§5.1, §7.3, §22.6). Pre-fix these programs were
// ACCEPTED and then ICEd in codegen.
// ===========================================================================

BEZEL_TEST(codegen_narrowed_owningbuffer_span_arg_9439,
           issue_9439_owningbuffer_asspan_unnarrowed_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    using var b := new OwningBuffer<int>(4);\n"
        "    var s := b.AsSpan(n);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    // `!r.ran` alone cannot tell a genuine rejection from a crash: pair it
    // with the real-location discriminator.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument to `OwningBuffer<T>.AsSpan` is nullable but the "
           "target type is non-nullable"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

// The `null` LITERAL is inapplicable at every non-nullable parameter
// (§7.3) — and it is the spelling the §7.3 rule names.
BEZEL_TEST(codegen_narrowed_owningbuffer_span_arg_9439,
           issue_9439_owningbuffer_asspan_null_literal_refused) {
    auto r = runAot(prog(
        "    using var b := new OwningBuffer<int>(4);\n"
        "    var s := b.AsSpan(null);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument to `OwningBuffer<T>.AsSpan` is nullable but the "
           "target type is non-nullable"));
}
