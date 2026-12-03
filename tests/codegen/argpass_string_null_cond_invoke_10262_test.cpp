// fix #10262 (§7.6 / §28.3 *Auto-drop (affine)* / §28.9, v0.361): a string
// PRODUCER argument of a `?(args)` null-conditional INVOCATION of a function
// value is never released.
//
// THE DEFECT. A +1 string producer passed DIRECTLY as the argument of a
// `?(args)` null-conditional call (`h?("q" + i.ToString())`, where `h` is a
// function value of nullable function type) holds an independent rc=1
// reference that the CALLER owns (§28.9). §7.6's `?(args)` has its OWN
// lowering — the `ast::NullCondCallExpr` arm in `LlvmBackend_Exprs.cpp` — and
// that lowering carried NO producer release at all: the arguments were
// lowered with `lowerExpr(*a.value)` and pushed into the call's operand list,
// and nothing dropped the producer's reference. The #429 caller-side
// argument-producer release (`Emitter::lowerCallDispatch`) and, from #10256,
// `Emitter::prepareCallArgProducerRelease` were not mirrored into it.
//
// MEASURED on the base (r44-m154-10256 @ f316ce06d), this file's first row:
// "SUMMARY: AddressSanitizer: 7290 byte(s) leaked in 400 allocation(s)" — the
// producer's 32-byte header plus its data buffer, once per iteration of the
// issue's own 200-iteration loop. The DISCARDED-result row leaks identically,
// and the `?.`-then-`?(` CHAIN row leaks identically, while the `.` spelling
// of the same program (`h("q" + i.ToString())`) is clean: the only difference
// between the two programs is the SPELLING of the invocation.
//
// §7.6 is the rule the leak violates: "**Evaluation** is §7.5's: the
// function-valued operand is evaluated first, and when it is null the
// invocation does not occur and the argument expressions are not evaluated —
// `handler?(Next())` does not call `Next` when `handler` is null". The `?(…)`
// spelling performs the SAME access as the `.` spelling, so the same
// argument-pass discharge is owed. §28.3's *Auto-drop (affine)* is the rule
// the leak violates ("every owned value is disposed exactly once on every
// path"), and §28.9's runtime-managed tier is the tier the released value
// belongs to.
//
// THE FIX. The release SET is computed ONCE, before the call, by
// `Emitter::prepareCallArgProducerRelease` — the SAME helper the `.` spelling
// (`lowerCallDispatch`) and the `?.` spelling (`lowerNullCondCall`) use, so
// the three spellings of one argument pass cannot drift. This callee is a
// FUNCTION VALUE, so the helper is given the function TYPE instead of a
// `MethodSymbol`: the callee's formal types come from the type's parameter
// list, and the #4322 alias hazard is taken for every shape (the callee's
// body is not known at the call site, so the safe direction — a leak, never a
// use-after-free — is taken). An unwind cleanup block drops the SAME values
// on the propagating edge.
//
// THE SHORT-CIRCUIT EDGE OWES NOTHING. §7.6's Evaluation paragraph (quoted
// above): a null function value means "the invocation does not occur and the
// argument expressions are not evaluated", so no producer is ever created
// there and nothing is owed. That shape is green on the base too, so it is a
// CORPUS CANDIDATE, not a row here (see the handback).
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program — the issue's own repro), so a 32 B/call leak cannot hide under
// the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak
// count) and GREEN with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

// THE REGRESSION ROW: the issue's own repro, verbatim. A +1 string producer
// (`"q" + i.ToString()`) passed DIRECTLY as the argument of a `?(args)`
// null-conditional invocation of a FUNCTION VALUE.
//
// RED on the base (r44-m154-10256 @ f316ce06d): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_null_cond_invoke_10262,
           null_cond_invoke_reclaims_argument_temp_spec_7_6_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var h: ((string) -> int)? := lambda(s: string): int => s.Length;\n"
        "    for var i in 0..<200 do\n"
        "      acc := acc + (h?(\"q\" + i.ToString()) ?? 0);\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    // 200 x the one-character producer — the program's own value, asserted
    // exactly so a silent zero-fill cannot pass.
    expectClean(r, 0, "690\n");
}

// THE DISCARDED RESULT: the `?(args)` call's value is dropped. The producer
// is the CALLER's reference whatever the call's result is used for, so the
// discharge is owed here too (§28.3: "every owned value is disposed exactly
// once on every path").
//
// RED on the base (r44-m154-10256 @ f316ce06d): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_null_cond_invoke_10262,
           null_cond_invoke_discarded_result_reclaims_argument_temp_spec_7_6_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var h: ((string) -> int)? := lambda(s: string): int => s.Length;\n"
        "    for var i in 0..<200 do\n"
        "      h?(\"q\" + i.ToString());\n"
        "      acc := acc + 1;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE CHAIN: a `?.` chain whose SECOND segment is the `?(` invocation
// (`q?.H?("q" + i.ToString())`). §7.5: "The chain is the whole postfix
// sequence" — the argument of the second segment's invocation is the
// producer, and the chain's inner segment is non-null here, so the
// invocation happens and the producer is the CALLER's to drop.
//
// RED on the base (r44-m154-10256 @ f316ce06d): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_null_cond_invoke_10262,
           null_cond_invoke_chain_reclaims_argument_temp_spec_7_6_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public H: ((string) -> int)?;\n"
        "  public constructor()\n"
        "    this.H := lambda(s: string): int => s.Length;\n"
        "  end constructor;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var q: Program? := new Program();\n"
        "    for var i in 0..<200 do\n"
        "      acc := acc + (q?.H?(\"q\" + i.ToString()) ?? 0);\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "690\n");
}

}  // namespace
