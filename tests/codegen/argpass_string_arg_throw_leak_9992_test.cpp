// fix #9992 (§28.3 *Exception-path discharge* / §28.9, v0.361): a string
// TEMPORARY argument (`BadS("q" + i.ToString())`) is never released when the
// callee THROWS.
//
// THE DEFECT. A +1 string producer passed DIRECTLY as a call argument holds an
// independent rc=1 reference that the CALLER owns. §429's caller-side release
// (`Emitter::lowerCallDispatch`) drops it after the call returns — on the
// NORMAL edge only, and the callee's THROW is not a divergence of the call
// site: the call is lowered, and the pending check AFTER it branches to the
// unwind edge when the callee left an exception in flight. The #429 release
// lives in that pending check's CONTINUATION, so the unwind edge skipped it
// and the temporary was stranded.
//
// MEASURED on the base (r30-c1 @ 8a0a2e0a0), this file's first row:
// "SUMMARY: AddressSanitizer: 7290 byte(s) leaked in 400 allocation(s)" — the
// producer's 32-byte header plus its data buffer, once per iteration of the
// issue's own 200-iteration loop. The generic twin (`BadT<string>`) and the
// generic callee with a concrete `string` formal (`BadS2<int>`) leak
// identically: the same #429 release site serves all three.
//
// §28.3's *Exception-path discharge* is the rule the leak violates ("every
// already-produced, not-yet-consumed unbound owned temporary is disposed during
// unwinding"; "Exceptions therefore do not produce leaks"), and §28.9's
// runtime-managed tier says the value is released exactly once.
//
// THE FIX. The call-bounded CLOSURE argument (#1864) and the borrowed-string
// PIN (#5262-ff) each already install an unwind cleanup block that drops the
// SAME temporaries on the propagating edge. This is that twin for the #429
// argument-producer release: the release SET is computed ONCE, before the
// call, and an unwind cleanup block drops the same values on the propagating
// edge, so the producer's reference is released exactly once on either edge.
//
// The CONSTRUCTOR call path has its own #429 release (LlvmBackend_Exprs2.cpp,
// the `#429 (ARGUMENT-PASS category)` loop after the ctor body) and the same
// missing throw-edge twin, so it gets the same fix — the last row below is
// that arm.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program — the issue's own repro), so a 32 B/call leak cannot hide under
// the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak
// count) and GREEN with the fix. The third row is the CARDINAL double-free
// canary: it is red under a plausible WRONG fix — one that releases the
// producer on BOTH edges, or one that releases it after the callee stored it
// in a field — because the callee's field store retains the value (rc→2), the
// caller's release takes rc→1, and a second release would free the string
// under the field (a heap-use-after-free).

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
// (`"q" + i.ToString()`) passed DIRECTLY as the argument of a callee that
// THROWS; the caller catches the exception and counts it.
//
// RED on the base (r30-c1 @ 8a0a2e0a0): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_throw_9992,
           badS_throwing_callee_reclaims_argument_temp_spec_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public static method BadS(k: string): string\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end BadS;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        acc := acc + BadS(\"q\" + i.ToString()).Length;\n"
        "      catch\n"
        "        InvalidOperationException => do acc := acc + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    // 200 caught exceptions — the program's own value, asserted exactly so a
    // silent zero-fill cannot pass.
    expectClean(r, 0, "200\n");
}

// THE GENERIC TWIN: the same shape at a bare type parameter formal
// (`BadT<T>(k: T): T`, instantiated at `string`). The issue reports it leaks
// identically, and it must: the #429 release site is the call site's, not the
// callee's, so the generic specialisation takes the same path.
//
// RED on the base (r30-c1 @ 8a0a2e0a0): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_throw_9992,
           badT_generic_throwing_callee_reclaims_argument_temp_spec_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public static method BadT<T>(k: T): T\n"
        "    throw new InvalidOperationException(\"y\");\n"
        "  end BadT;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        var v := BadT<string>(\"q\" + i.ToString());\n"
        "        acc := acc + 1;\n"
        "      catch\n"
        "        InvalidOperationException => do acc := acc + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE CARDINAL DOUBLE-FREE CANARY: the callee STORES the argument in a field
// (the §28.9 field-store path RETAINS it, rc→2) and THEN throws.
//
// On the unwind edge the caller's release takes rc→1, and the field still
// owns its own +1 — so the value stays alive under the field, and the
// holder's disposal is the only other release. A fix that released the
// producer a SECOND time (on both edges, or after the field store) would
// free the string under the field: a heap-use-after-free, which ASan reports
// and this row catches.
//
// RED on the base (r30-c1 @ 8a0a2e0a0): the caller's +1 is stranded —
// "7290 byte(s) leaked in 400 allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_throw_9992,
           field_store_then_throw_no_double_free_spec_28_9_28_3) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public Name: string;\n"
        "  public constructor() this.Name := \"init\"; end constructor;\n"
        "  public method StoreThenThrow(k: string): string\n"
        "    this.Name := k;\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end StoreThenThrow;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        using var h := new Program();\n"
        "        acc := acc + h.StoreThenThrow(\"q\" + i.ToString()).Length;\n"
        "      catch\n"
        "        InvalidOperationException => do acc := acc + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE SECOND BOUNDARY CONTROL: the same shape at an `owned` type-parameter
// formal (`BadTOwned<T>(owned k: T): owned T`, instantiated at `string`).
//
// §28.1 makes `owned` admissible on a bare type parameter, and §28.3.11 says a
// temporary that "had already transferred — into an `owned` parameter ... — is
// not disposed by this pass (its new owner's rules govern)". The callee here
// throws before it can consume the parameter, so the transfer point was never
// reached: the caller's +1 is still the caller's to drop, and the unwind edge
// must drop it. MEASURED (BEZEL_DUMP_IR): the specialisation
// `Program$BadTOwned$spec` releases the parameter nowhere, and the producer's
// `bz_string_release` appears exactly once per edge — in `argtmp.throw.cleanup`
// (the unwind edge) and in the normal continuation, never both.
//
// RED on the base (r30-c1 @ 8a0a2e0a0): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_throw_9992,
           owned_type_param_throwing_callee_reclaims_argument_temp_spec_28_3_28_1) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public static method BadTOwned<T>(owned k: T): owned T\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end BadTOwned;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        var v := BadTOwned<string>(\"q\" + i.ToString());\n"
        "        acc := acc + 1;\n"
        "      catch\n"
        "        InvalidOperationException => do acc := acc + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE CONSTRUCTOR TWIN: the same shape at the `new` site. A +1 string producer
// passed DIRECTLY as a constructor argument holds an independent rc=1 reference
// that the CALLER owns; §429's constructor-argument release (LlvmBackend_Exprs2.cpp
// — the `#429 (ARGUMENT-PASS category)` loop after the ctor body) dropped it
// after the ctor body ran, on the NORMAL edge only. A constructor whose BODY
// throws therefore stranded one string per construction.
//
// The constructor arm mirrors the method-call arm — it has the same #429
// release, the same string-PIN unwind cleanup (`stringPinArgUnwindCleanup`)
// and the same §22.9 instance cleanup — so it gets the same unwind twin: the
// release SET is computed ONCE, before the body runs, and the cleanup block
// drops the SAME values on the propagating edge.
//
// The constructor here stores NOTHING: the row is the PRODUCER's leak, which
// is the #9992 family. (A constructor that assigns a `string` field and THEN
// throws leaks that FIELD's own reference as well — the §22.9 ctor-unwind
// cleanup does not dispose an assigned field — which is a DIFFERENT defect
// and is filed separately.)
//
// RED on the base (r30-c1 @ 8a0a2e0a0): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_throw_9992,
           ctor_throwing_body_reclaims_argument_temp_spec_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public constructor(k: string)\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end constructor;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        using var p := new Program(\"q\" + i.ToString());\n"
        "        acc := acc + 1;\n"
        "      catch\n"
        "        InvalidOperationException => do acc := acc + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

}  // namespace
