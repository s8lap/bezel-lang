// Codegen regression test for issue #9603 — a generic class's expression-bodied
// `T?` property whose getter returns a null field raised
// `System.NullReferenceException` instead of yielding `null`.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §7.1 "Non-nullable and nullable types" (v0.361): "A plain reference
//     type is non-nullable; a `?` suffix produces its nullable form ...
//     `string` and `string?` are distinct types."
//   * spec §7.10 "Generics and nullability" (v0.361): "`T?` always means 'the
//     nullable form of T,' regardless of constraint" and "**`?` is idempotent
//     under substitution.** When an unconstrained `T` is instantiated with a
//     nullable type `U?`, the substituted `T?` denotes `U?` itself — there is
//     no two-level optional". So a field declared `V: T?` is a NULLABLE field
//     at every instantiation, and its `null` is a legitimate value.
//   * spec §22.7 "Observing `this` during construction" (v0.361): the runtime
//     backstop is scoped to a NON-NULLABLE field — "a read of a non-nullable
//     reference field still at that null watermark raises
//     `NullReferenceException` (§31.4) in **checked disposal mode** (§28.2)".
//     A nullable field's `null` is not a watermark: §7.9's default
//     initialization gives every nullable type the default `null`.
//
// THE DEFECT (issue #9603, PRE-EXISTING: measured on staging `r30-c1`).
// The §22.7 watermark guard (`Emitter::emitFieldWatermarkGuard`,
// src/codegen/LlvmBackend_Layout.cpp) classifies the field it guards by
// resolving the field's DECLARED type through `resolveTypeParamRef` — the
// #567 substitution lookup, which resolves a bare type parameter to its
// concrete type and DROPS the `?` (its own comment says so; `T?` needs
// `nullableTypeParamConcrete`, the #568 helper). The DECLARED type of `V` is
// `T?`, so the guard saw the NON-NULLABLE `string` and raised
// NullReferenceException on the field's legitimately-null value.
//
// The read that trips it is the getter's: an expression-bodied property's
// getter body is inlined at the read site under the RECEIVER's substitution
// (`setupReceiverGenericSubst` installs `T -> string`), which is what makes
// the stripping happen at all. Reading the field directly (`w.V`) is lowered
// with NO substitution in scope, so `resolveTypeParamRef` returned `T?`
// unchanged and the guard declined — which is why the issue's control read
// `null` correctly while the property raised.
//
// MEASURED, on the base (`r30-c1`), with the issue's own repro:
//
//   bezelc --checked-disposal x01.bzl && ./x01
//     -> Unhandled exception: System.NullReferenceException   (exit 70)
//
// and in the DEFAULT (unchecked) mode the same program prints `null` and
// exits 0 — the defect is in the §22.7 checked-mode guard alone, which is
// why the checked-disposal ORACLE is the one that reproduces it.
//
// AFTER THE FIX the same program prints `null` and exits 0 in BOTH modes.
//
// THE ORACLE. `runAotChecked(src, opts)` with `opts.checkedDisposal = true`
// is the checked-disposal AOT oracle UNDER the generated-code
// AddressSanitizer/LeakSanitizer net — the one oracle that exercises the
// §22.7 guard and the memory net in the same build. `runAotChecked(src)` with
// `opts.checkedDisposal = false` is its unchecked twin: the guard is not
// emitted there at all, so that leg must be UNCHANGED by the fix (it is the
// row's own control — a fix that changed the unchecked mode would be a
// different, wrong fix).
//
// WHY EVERY ROW LOOPS 200 TIMES. The property read is repeated 200× inside
// the program, so the getter (and the guard's classification of the field it
// reads) is exercised hundreds of times and a per-read defect is not a
// one-shot accident the sanitizer can miss (CLAUDE.md, *Test and oracle
// rules*: "one-shot leak repros (loop 50–500×)"), and the row asserts
// LeakSanitizer counted nothing.
//
// THE ROWS. Row 1 is the issue's own repro at `W<string>`; row 2 is the
// issue's second instantiation, `W<(int) -> int>` (the issue names both).
// Both are RED on the base (the checked leg raises and exits 70) and GREEN
// with the fix.
//
// The controls that pin what the fix must NOT change are NOT here: they are
// the suite's existing rows — `ctor_this_observation_residual_1748`'s
// "closure_invoked_during_construction_checked_raises_nre" (a NON-NULLABLE
// reference field's watermark read must STILL raise NullReferenceException
// in checked mode) and its "generic_bare_type_param_nullable_instantiation_*"
// rows (a bare `T` field at a `string?` instantiation must NOT raise). The
// non-generic twin of this issue's shape (a `string?` field in a non-generic
// class) is green on the base, so it goes to the conformance corpus with the
// deciding sentence rather than into gtest (lane contract §7).
//
// Spec: §7.1, §7.9, §7.10, §22.7, §28.2, §31.4 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Checked disposal mode (§28.2) UNDER the generated-code ASan/LSan net: the
// one build that exercises the §22.7 watermark guard and the memory net
// together.
JitResult runCheckedSan(const std::string& program) {
    bezel::codegen::CodegenOptions opts;
    opts.checkedDisposal = true;
    return runAotChecked(program, opts);
}

// The unchecked twin (§28.2's default mode) under the same memory net.
JitResult runUncheckedSan(const std::string& program) {
    bezel::codegen::CodegenOptions opts;
    opts.checkedDisposal = false;
    return runAotChecked(program, opts);
}

// The issue's own repro, generalised over the type argument. `inst` is the
// type argument of the `W<T>` instantiation.
std::string genericNullablePropertyProgram(const std::string& inst) {
    return "module M;\n"
           "public class W<T>\n"
           "  public V: T?;\n"
           "  public constructor() V := null; end constructor;\n"
           "  public property EP: T? => V;\n"
           "end W;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    using var w := new W<" + inst + ">();\n"
           "    for var i in 0..<200 do\n"
           "      var x := w.EP;\n"
           "      if x = null then Console.WriteLine(\"null\"); "
           "else Console.WriteLine(\"set\"); end if;\n"
           "    end for;\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// 200 lines of `null` — the property read yields the field's `null` on every
// iteration.
std::string nullLines(int n) {
    std::string s;
    for (int i = 0; i < n; ++i) s += "null\n";
    return s;
}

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// ── Row 1: the issue's own repro, at `W<string>` ──────────────────────────
// §7.1 / §7.10: `V: T?` is a nullable field, so its `null` is a legitimate
// value; §22.7's watermark guard is scoped to NON-NULLABLE reference fields
// and must not fire on it. Pre-fix (checked mode): NullReferenceException,
// exit 70. Post-fix: `null`, exit 0, no leak.
BEZEL_TEST(codegen_generic_nullable_property_getter_9603,
           generic_nullable_property_getter_yields_null_checked) {
    const std::string program = genericNullablePropertyProgram("string");
    const std::string expected = nullLines(200);
    expectClean(runCheckedSan(program), 0, expected);
    // The unchecked twin: the §22.7 guard is not emitted in the default mode,
    // so this leg is unchanged by the fix (and was already `null` on the
    // base) — it pins that the fix did not move the default mode's behaviour.
    expectClean(runUncheckedSan(program), 0, expected);
}

// ── Row 2: the issue's second instantiation, at `W<(int) -> int>` ─────────
// The same shape with a FUNCTION-typed type argument — the issue names it
// ("`W<(int) -> int>` gives the same result"), and it is a distinct
// instantiation (a different erased layout, a different substitution), so it
// is its own row rather than a variant folded into row 1.
BEZEL_TEST(codegen_generic_nullable_property_getter_9603,
           generic_nullable_property_getter_yields_null_checked_function_type) {
    const std::string program = genericNullablePropertyProgram("(int) -> int");
    const std::string expected = nullLines(200);
    expectClean(runCheckedSan(program), 0, expected);
}
