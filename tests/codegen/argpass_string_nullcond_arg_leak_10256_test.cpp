// fix #10256 (§7.5 / §28.3 *Exception-path discharge* / §28.9, v0.361): a
// string TEMPORARY argument of a `?.`-spelled call is never released — on the
// normal edge AND on the throwing edge.
//
// THE DEFECT. A +1 string producer passed DIRECTLY as the argument of a
// `?.`-spelled call (`p?.Consume("q" + i.ToString())`) holds an independent
// rc=1 reference that the CALLER owns. The `?.` call lowering
// (`Emitter::lowerNullCondCall`) carried NO producer release at all: the #429
// caller-side argument-producer release (`Emitter::lowerCallDispatch`) is not
// mirrored into the `?.` call shape, so the producer's reference was stranded
// on every `?.` call — whether the callee returned or threw.
//
// MEASURED on the base (r30-c1 @ 7a43828d4), this file's first row:
// "SUMMARY: AddressSanitizer: 7290 byte(s) leaked in 400 allocation(s)" — the
// producer's 32-byte header plus its data buffer, once per iteration of the
// issue's own 200-iteration loop. The THROWING callee leaks identically, the
// `?.` CHAIN leaks identically, and the `.` spelling of the same program
// (`p!.Consume("q" + i.ToString())`) is clean: the only difference between
// the two programs is the SPELLING of the receiver access.
//
// §7.5 is the rule the leak violates: "`x?.M` returns null if `x` is null;
// otherwise it performs the access" — the `?.` spelling performs the SAME
// access as the `.` spelling, so the same argument-pass discharge is owed.
// §28.3's *Exception-path discharge* is the rule the throwing edge violates
// ("Exceptions therefore do not produce leaks"), and §28.9's runtime-managed
// tier says the value is released exactly once.
//
// THE FIX. The release SET is computed ONCE, before the call, from #429's own
// predicate (`isPlusOneStringProducer`) and #429's own gates (the #4322/#4342
// call-wide suppression and #8307's `Object`-formal suppression — unchanged),
// and an unwind cleanup block drops the SAME values on the propagating edge —
// the twin the call-bounded CLOSURE argument (#1864) and the borrowed-string
// PIN (#5262-ff) already had. ONE implementation now serves both spellings
// (`Emitter::prepareCallArgProducerRelease`), so they cannot drift.
//
// THE SHORT-CIRCUIT EDGE OWES NOTHING. §7.5's Evaluation paragraph: "if it
// is null the access does not occur and nothing to its right in the chain is
// evaluated — no member is read, no call is performed, and the argument and
// index expressions of the skipped suffixes are not evaluated either". The
// `?.` path evaluates its arguments INSIDE the non-null arm, so a null
// receiver never produces a producer and owes no release. That shape is
// green on the base too, so it is a CORPUS CANDIDATE, not a row here (see
// the handback).
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program — the issue's own repro), so a 32 B/call leak cannot hide under
// the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak
// count) and GREEN with the fix. The last row is the CARDINAL double-free
// canary: it is red under a plausible WRONG fix — one that releases the
// producer on BOTH edges, or one that releases it after the callee stored it
// in a field — because the callee's field store retains the value (rc→2), the
// caller's release takes rc→1, and a second release would free the string
// under the field (a heap-use-after-free, which ASan reports).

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
// (`"q" + i.ToString()`) passed DIRECTLY as the argument of a `?.`-spelled
// call whose callee does NOT throw.
//
// RED on the base (r30-c1 @ 7a43828d4): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_nullcond_10256,
           nullcond_call_reclaims_argument_temp_spec_7_5_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public method Consume(k: string): int\n"
        "    return k.Length;\n"
        "  end Consume;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var p: Program? := new Program();\n"
        "    for var i in 0..<200 do\n"
        "      acc := acc + p?.Consume(\"q\" + i.ToString())!;\n"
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

// THE THROWING CALLEE: the same shape with a callee that throws. §28.3's
// *Exception-path discharge* is the rule this edge violates ("Exceptions
// therefore do not produce leaks"): the callee's throw is not a divergence of
// the call site, so the call is lowered and the pending check AFTER it
// branches to the unwind edge — which must drop the producer's reference.
//
// RED on the base (r30-c1 @ 7a43828d4): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_nullcond_10256,
           nullcond_throwing_callee_reclaims_argument_temp_spec_7_5_28_3_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public method BadS(k: string): string\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end BadS;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var p: Program? := new Program();\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        acc := acc + p?.BadS(\"q\" + i.ToString())!.Length;\n"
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

// THE CHAIN: a `?.` chain whose SECOND segment is the `?.` call
// (`p?.Get()?.Consume("q" + i.ToString())`). §7.5: "The chain is the whole
// postfix sequence" — the argument of the second segment's call is the
// producer, and the chain's inner segment is non-null here, so the call
// happens and the producer is the CALLER's to drop.
//
// RED on the base (r30-c1 @ 7a43828d4): "7290 byte(s) leaked in 400
// allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_nullcond_10256,
           nullcond_chain_reclaims_argument_temp_spec_7_5_28_9) {
    const std::string source =
        "module P;\n"
        "class Inner\n"
        "  public method Consume(k: string): int\n"
        "    return k.Length;\n"
        "  end Consume;\n"
        "end Inner;\n"
        "class Program\n"
        "  public owned Box: Inner?;\n"
        "  public constructor() this.Box := new Inner(); end constructor;\n"
        "  public method Get(): Inner?\n"
        "    return this.Box;\n"
        "  end Get;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var p: Program? := new Program();\n"
        "    for var i in 0..<200 do\n"
        "      acc := acc + (p?.Get()?.Consume(\"q\" + i.ToString()) ?? 0);\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "690\n");
}

// THE CARDINAL DOUBLE-FREE CANARY: the callee STORES the argument in a field
// (the §28.9 field-store path RETAINS it, rc→2) and THEN throws.
//
// On the unwind edge the caller's release takes rc→1, and the field still
// owns its own +1 — so the value stays alive under the field, and the
// holder's disposal is the only other release. A fix that released the
// producer a SECOND time (on both edges, or after the field store) would free
// the string under the field: a heap-use-after-free, which ASan reports and
// this row catches.
//
// RED on the base (r30-c1 @ 7a43828d4): the caller's +1 is stranded —
// "7290 byte(s) leaked in 400 allocation(s)". GREEN with the fix.
BEZEL_TEST(codegen_argpass_string_nullcond_10256,
           nullcond_field_store_then_throw_no_double_free_spec_28_9_28_3) {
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
        "    var p: Program? := new Program();\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        acc := acc + (p?.StoreThenThrow(\"q\" + i.ToString()) ?? \"\").Length;\n"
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
