// fix #10257 (§22.9 *Owned fields and exception safety* / §28.4 *The
// `destructor`* / §28.9 *Runtime-managed types*, v0.361): a constructor whose
// BODY assigns a runtime-managed (`string`) FIELD and then throws leaks the
// FIELD's own reference.
//
// THE DEFECT. A class field of a runtime-managed type holds a reference of its
// OWN: the field store retains it (§28.9's refcount discipline, the #429
// field-store category — rc→2 for a value the caller also holds), and the
// generated `Dispose()` releases it in §28.4's field-disposal pass. §22.9's
// CONSTRUCTION UNWIND runs that same pass ("the owned-field disposals of
// §28.4's generated Dispose() — that pass and nothing before it"), so the
// construction-unwind edge must release the runtime-managed field's reference
// too — the instance is discarded there, so nothing else ever would.
//
// THE GAP. `Emitter::emitConstructorBody` installed the §22.9 `ctor.cleanup`
// block only when the class declared an OWNED-bearing field, or had an
// explicit base class, or was a `this(...)`-chaining constructor with a
// destructor. A class whose only reference-holding field is runtime-managed
// matched none of them, so NO cleanup block was created at all: the
// constructor body's throw edge went straight to the bare `propagate` block
// and the field's +1 was never released. The instance block itself is
// reclaimed raw by the `new` site (`Emitter::emitNewPendingCheck`), so the
// string survived with rc=1.
//
// MEASURED on the base (r30-c1), this file's first row:
// "SUMMARY: AddressSanitizer: 7290 byte(s) leaked in 400 allocation(s)" — the
// 32-byte string header plus its data buffer, once per iteration of the
// issue's own 200-iteration loop. The non-throwing twin is clean: the
// instance's generated `Dispose()` releases the field's reference on the
// normal path.
//
// THE FIX. The `ctor.cleanup` block is now installed for a class that holds a
// RUNTIME-MANAGED field as well, so the SAME §28.4 field-disposal pass the
// normal `Dispose()` runs decides what to release on the construction-unwind
// edge — each of its walks keeps its own admission rules, and every release it
// emits is null-guarded and nulls the slot, so an unassigned field disposes
// nothing and a re-entrant pass cannot release twice.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program — the issue's own repro), so a 32 B/construction leak cannot
// hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak
// count) and GREEN with the fix. The second row is the CARDINAL double-free
// canary: it is red under a plausible WRONG fix — one that releases the
// DISPLACED value at the unwind as well as the current one — because the
// field store's drop-on-overwrite (§28.7) already released the displaced
// value, so a second release of it would free the string under the field (a
// heap-use-after-free, which ASan reports and this row catches).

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

// THE REGRESSION ROW: the issue's own repro, verbatim. A constructor whose
// body assigns a `string` FIELD and then throws; the caller catches the
// exception and counts it.
//
// RED on the base (r30-c1): "7290 byte(s) leaked in 400 allocation(s)".
// GREEN with the fix.
BEZEL_TEST(codegen_ctor_string_field_throw_10257,
           ctor_body_assigns_string_field_then_throws_releases_it_spec_22_9_28_4_28_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public Name: string;\n"
        "  public constructor(k: string)\n"
        "    this.Name := k;\n"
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
    // 200 caught exceptions — the program's own value, asserted exactly so a
    // silent zero-fill cannot pass.
    expectClean(r, 0, "200\n");
}

// THE CARDINAL DOUBLE-FREE CANARY: the field is assigned TWICE before the
// throw, the second assignment to a FRESH producer.
//
// §28.7's drop-on-overwrite releases the DISPLACED value at the second store
// (the field store's `release-old`), so at the throw edge the slot holds
// exactly ONE reference — the second value's. The construction unwind must
// release THAT one and nothing else: a fix that also released the displaced
// value would free it under the field (a heap-use-after-free), which ASan
// reports and this row catches.
//
// RED on the base (r30-c1): "7490 byte(s) leaked in 400 allocation(s)" — the
// second value's pair, once per iteration. GREEN with the fix.
BEZEL_TEST(codegen_ctor_string_field_throw_10257,
           reassigned_string_field_released_once_no_double_free_spec_28_7_22_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public Name: string;\n"
        "  public constructor(k: string)\n"
        "    this.Name := k;\n"
        "    this.Name := k + \"!\";\n"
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

// THE RUNTIME-MANAGED TIER TWIN: the same construction-unwind shape with a
// FUNCTION-TYPED field (a closure cell) instead of a `string` field.
//
// §28.9's runtime-managed tier covers `string`, `Type`, boxed values and
// function values alike, and the §28.4 field-disposal pass releases each of
// them the same way — so the construction unwind must cover the whole tier,
// not the `string` arm of it.
//
// RED on the base (r30-c1): "14400 byte(s) leaked in 400 allocation(s)" — the
// closure cell and its environment, once per iteration. GREEN with the fix.
BEZEL_TEST(codegen_ctor_string_field_throw_10257,
           closure_field_throw_releases_runtime_managed_field_spec_28_9_22_9) {
    const std::string source =
        "module P;\n"
        "class Program\n"
        "  public F: (int) -> int;\n"
        "  public constructor()\n"
        "    this.F := lambda(x: int) => x + 1;\n"
        "    throw new InvalidOperationException(\"x\");\n"
        "  end constructor;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        using var p := new Program();\n"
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
