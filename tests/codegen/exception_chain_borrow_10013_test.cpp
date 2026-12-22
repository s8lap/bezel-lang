// Regression tests for issue #10013 — the `using var` ADOPTION of a §31.4
// BUILT-IN exception surface's CHAIN property released the exception's OWN
// snapshot at scope end; the exception's terminal reclaim then read it freed.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §31.4 "Standard exception types" (v0.363) declares the chain
// properties as `readonly` PROPERTIES of the built-in `Exception`:
//
//   public readonly property CauseChain: Array<ExceptionInfo>;
//   public readonly property SupersededChain: Array<ExceptionInfo>;
//
// §28.3 "Producers" (v0.363) makes a property read a BORROW whose source is
// the receiver, and §28.10 (v0.363) says a `using var` over a BORROW is a
// borrow-PIN: "at scope end, no `Dispose()` is called, because the value is
// not owned by this scope".
//
// The BUILT-IN surface's chain properties carry NO `PropertySymbol` — sema
// types them (`ExprTC::excCauseChainTypeRef`) and stops — so the shared
// borrow predicate (`MethodOwnership::propertyReadIsRecognizedBorrow`) never
// saw them, and the `using var` over such a read was classified as an
// ADOPTION. Codegen then registered the scope-end collection disposal
// (`registerUsingDisposal`'s collection arm → `bz_array_free`), which freed
// the array the exception still had to release.
//
// MEASURED on the base (r30-c1 @ 5307db98c, `bezelc --sanitize=address`),
// the `using var` spelling:
//
//   1
//   AddressSanitizer:DEADLYSIGNAL
//   ==3089966==ERROR: AddressSanitizer: SEGV on unknown address //000000000028
//       #0 ... in bz_string_release src/runtime/bezel_runtime_refcounting.cpp:148
//       #1 ... in bz_exc_reclaim_causechain src/runtime/bezel_runtime_itable.cpp:528
//
// The chain read hands out the exception's OWN array with NO retain
// (`bz_exc_causechain_borrow`), so the scope that reads it owns nothing — and
// the terminal reclaim (`bz_exc_reclaim_causechain`) is what frees it.
//
// The compiler's own lint already said so: the binding drew the §28.10
// "vacuous" warning ("the RHS is a value-typed/runtime-managed value with no
// disposal obligation (§28.9)") while the generated code DID release the
// chain — the two classifiers disagreed. After the fix the code agrees with
// the lint.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The §31.4 built-in surface's chain properties are recognized as the
// borrow-producing property reads they are, by the ONE predicate §28.6's
// dispose-receiver rule and §28.10's `using var` borrow-pin already share
// (`propertyReadIsRecognizedBorrow`). The `using var` over such a read is
// therefore a borrow-PIN: no scope-end disposal is registered, and the
// exception's own terminal reclaim frees the chain exactly once.
//
// The COMPILE-TIME half of the same defect (the `Dispose()` spelling) is
// pinned by tests/ownership/exception_chain_dispose_receiver_10013_test.cpp.
//
// ── THE ROWS ───────────────────────────────────────────────────────────────
//
// Row 1: the `.` spelling — `using var c := e.CauseChain;`.
// Row 2: the `?.` spelling (§7.5) — `using var c := e?.CauseChain;`.
//
// Each program loops 200× (lane contract §8: "a leak repro that runs once
// can hide under the sanitizer's noise") over a CAUSE-CARRYING exception —
// the defect is only visible where the chain is NON-empty (§31.4: the chain
// is "empty when no cause") — and asserts the stdout, the exit code, the
// absence of an AddressSanitizer report and the absence of a leak.
//
// Both rows are RED on the base: the base's programs print `200` and then
// die in the exception's terminal reclaim (the SEGV above).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"   // runAotChecked — AOT + ASan/LSan oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The `.` spelling: the chain property read, adopted by a `using var`. The
// chain is borrowed from the exception, so the scope owns nothing and must
// release nothing.
const char* kCauseChainUsingVarProgram =
    "module M; "
    "public class Program "
    "  public static method Main(): int "
    "    var n: int := 0; "
    "    for var i in 0..<200 do "
    "      using var cause := new Exception(\"cause\"); "
    "      using var e := new Exception(\"y\", cause); "
    "      using var c := e.CauseChain; "
    "      n := n + c.Count; "
    "    end; "
    "    Console.WriteLine(n); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The `?.` spelling (§7.5): the same member, read through the same runtime
// reader (`bz_exc_causechain_borrow`), on a nullable receiver.
const char* kCauseChainUsingVarNullCondProgram =
    "module M; "
    "public class Program "
    "  public static method Main(): int "
    "    var n: int := 0; "
    "    for var i in 0..<200 do "
    "      using var cause := new Exception(\"cause\"); "
    "      using var e := new Exception(\"y\", cause); "
    "      using var c := e?.CauseChain; "
    "      n := n + (c?.Count ?? -1); "
    "    end; "
    "    Console.WriteLine(n); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The two spellings INSIDE a user subclass of the built-in exception: the
// explicit `this.CauseChain` and the BARE `CauseChain` (the implicit-`this`
// form sema resolves as the inherited §31.4 surface member, #625/#2971). Both
// read the object's OWN chain, so both must be borrow-pins.
const char* kSubclassChainUsingVarProgram =
    "module M; "
    "public class MyEx: Exception "
    "  public constructor(m: string, c: Exception) base(m, c); end constructor; "
    "  public method ReadBare(): int "
    "    using var c := CauseChain; "
    "    return c.Count; "
    "  end ReadBare; "
    "  public method ReadThis(): int "
    "    using var c := this.CauseChain; "
    "    return c.Count; "
    "  end ReadThis; "
    "end MyEx; "
    "public class Program "
    "  public static method Main(): int "
    "    var n: int := 0; "
    "    for var i in 0..<200 do "
    "      using var cause := new Exception(\"cause\"); "
    "      using var e := new MyEx(\"y\", cause); "
    "      n := n + e.ReadBare(); "
    "      n := n + e.ReadThis(); "
    "    end; "
    "    Console.WriteLine(n); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The program's own diagnostics, as one string (the ASan / leak leg's output
// arrives as diagnostics).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations =
        sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ── #10013, the `.` spelling: `using var c := e.CauseChain;` must NOT
// release the exception's own chain at scope end (§28.10: a `using var` over
// a BORROW is a borrow-pin — "at scope end, no `Dispose()` is called, because
// the value is not owned by this scope").
//
// Before the fix: the program printed `200` and then died in the exception's
// terminal reclaim (ASan SEGV in `bz_string_release` under
// `bz_exc_reclaim_causechain`).
BEZEL_TEST(codegen_exception_chain_borrow_10013,
           using_var_over_the_builtin_causechain_does_not_release_the_snapshot_28_10) {
    const JitResult r = runAotChecked(kCauseChainUsingVarProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// ── #10013, the `?.` spelling (§7.5): the same member, the same reader, the
// same borrow — the same verdict.
//
// Before the fix: the program printed `200` and then died in the exception's
// terminal reclaim (the same SEGV).
BEZEL_TEST(codegen_exception_chain_borrow_10013,
           using_var_over_the_builtin_causechain_nullcond_does_not_release_the_snapshot_28_10) {
    const JitResult r = runAotChecked(kCauseChainUsingVarNullCondProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// ── #10013, the two spellings INSIDE a user subclass of the built-in
// exception: the explicit `this.CauseChain` and the BARE `CauseChain`. Both
// read the object's OWN chain, so both are borrow-pins — and both were
// releases of the exception's snapshot before the fix.
//
// Before the fix: the program printed `400` and then died in the exception's
// terminal reclaim (the same SEGV).
BEZEL_TEST(codegen_exception_chain_borrow_10013,
           using_var_over_the_subclass_builtin_causechain_does_not_release_the_snapshot_28_10) {
    const JitResult r = runAotChecked(kSubclassChainUsingVarProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}
