// Codegen — issue #9499 / §22.7 / §22.8 (v0.360): a GENERIC class whose
// constructor BODY constructs an instance of its OWN class must COMPILE.
//
// THE DEFECT (issue #9499). `lowerNew` has two arms for a class with an
// explicit constructor:
//
//  * a NON-generic class: the compiled constructor is CALLED (`ctorFns_` —
//    `builder_.CreateCall(it->second, args)`), so a `new K()` inside the
//    constructor body is a RUNTIME call — the recursion is the PROGRAM's, not
//    the compiler's;
//  * a GENERIC class: `needsInlineForLayout = !subst_.llvmTypes().empty()`
//    (LlvmBackend_Exprs2.cpp) routes the body to `inlineCtorBody` — the
//    constructor body is INLINED into the caller's frame so the T-typed field
//    stores use the concrete layout (issue #585's ABI reason).
//
// The inline arm had no cycle-breaker, so a constructor body that constructs
// its own class was inlined into itself, forever:
//
//   lowerNew(K<int>) → inlineCtorBody(K<int>) → lowerExpr(the ctor body)
//                    → lowerNew(K<int>) → inlineCtorBody(K<int>) → …
//
// The compiler died with a SIGSEGV (a stack overflow in codegen): MEASURED on
// the base with the issue's own repro, `rc=139` and no diagnostic.
//
// §22.7 / §22.8 do not forbid a constructor body from constructing its own
// class: the constructed object is a DIFFERENT object from the one under
// construction, so the body observes no half-built receiver. The spec does
// not reject the program, so the compiler must COMPILE it — a SIGSEGV is
// neither a compilation nor a diagnostic, and it loses the program's exit
// status. The NON-generic twin of the same program compiles today, so the
// crash is an accident of the generic lowering path, not a rule.
//
// THE FIX (src/codegen/LlvmBackend_Setup.cpp, `inlineCtorBody`). A RE-ENTRANT
// request — one for a constructor whose body is ALREADY being inlined — does
// not inline that body a second time: it CALLS the compiled per-instantiation
// constructor, which runs the SAME body (the base chain, the class's own field
// initializers and the body itself — §22.8 steps 1/2/3), so the nested
// construction still constructs a fully-initialized instance and the recursion
// becomes a CALL. The generated program's OWN run-time recursion (the issue's
// explicitly out-of-scope half) is then the program's own business.
//
// THE ROWS.
//
//  1. `generic_self_construction_in_own_ctor_body_compiles_and_runs` — the
//     issue's shape, with the self-construction GUARDED by a parameter, so the
//     generated program TERMINATES (the issue's run-time recursion is out of
//     scope) and the row can assert the program's own output, its exit code
//     and the leak count. The program LOOPS 200×, so a leak cannot hide under
//     the sanitizer's noise.
//
//  2. `generic_self_construction_in_own_ctor_body_compiles` — the issue's
//     LITERAL repro (the generic class, its constructor body constructing
//     `new K<T>(v)`), with the construction site in a static method Main does
//     NOT call: the COMPILE-time trigger is exactly the issue's (the
//     constructor body is inlined, and it contains `new K<T>(v)`) while the
//     generated program still terminates. Pre-fix the compiler died with a
//     SIGSEGV in codegen; the oracle is the compile-success one
//     (`diagnosticMessageContains(r, "compiler CRASHED")`).
//
// ORACLE. `runAotChecked` (row 1) — the checked AOT path with the
// AddressSanitizer pass over the GENERATED module and LeakSanitizer at exit.
// Every row asserts the program's own output and exit value as well as the
// leak count. Row 2 uses the plain `runAot` path (the compile-success oracle
// needs no sanitizer leg).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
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
        std::cout << " [ LEAK COUNT ] " << leakedAllocations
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

// ROW 1's program. §22.7 / §22.8: a constructor body may construct its own
// class — the constructed object is a DIFFERENT object from the one under
// construction, so the body observes no half-built receiver — so the program
// is legal and the compiler must compile it.
//
// The self-construction is GUARDED by a `stop` parameter, so the generated
// program TERMINATES (the issue's own run-time recursion is out of scope)
// while the compiler still lowers the guarded branch, which is where the
// inlining cycle lived.
//
// The program LOOPS 200× (the issue's own repro shape): each iteration
// constructs a K<int> (which constructs one more K<int> and stops), reads
// nothing and adds its index, so a leak cannot hide under the sanitizer's
// noise. The expected output is 0 + 1 + … + 199 = 19900.
//
// Pre-fix: the COMPILER died with a SIGSEGV in codegen (the constructor body
// was inlined into itself), so the row never reached the program.
const char* kGenericSelfNewGuarded =
    "module M; "
    "class K<T> "
    "  public constructor(v: T, stop: bool) "
    "    if stop = false then "
    "      var k := new K<T>(v, true); "
    "    end if; "
    "  end constructor; "
    "end K; "
    "class C "
    "  public static method Main(): int "
    "    var total: int := 0; "
    "    for var i in 0..<200 do "
    "      var k := new K<int>(i, false); "
    "      total := total + i; "
    "    end for; "
    "    Console.WriteLine(total); "
    "    return 0; "
    "  end Main; "
    "end C;";

// ROW 2's program — the issue's LITERAL repro (the generic class, its
// constructor body constructing `new K<T>(v)`), with the construction site in
// a static method Main does NOT call. The COMPILE-time trigger is exactly the
// issue's — the constructor body IS inlined (the method's body is compiled),
// and it contains `new K<T>(v)` — while the generated program itself
// terminates.
//
// Pre-fix: `bezelc -c` died with a SIGSEGV (a stack overflow in codegen),
// exactly as the issue's own repro did.
const char* kGenericSelfNewUncalled =
    "module M; "
    "class K<T> "
    "  public constructor(v: T) "
    "    var k := new K<T>(v); "
    "  end constructor; "
    "end K; "
    "class C "
    "  public static method Main(): int "
    "    return 0; "
    "  end Main; "
    "  public static method Make(): owned K<int> "
    "    return new K<int>(1); "
    "  end Make; "
    "end C;";

}  // namespace

// ===========================================================================
// #9499 — §22.7 / §22.8: a generic constructor body may construct its own
//          class
// ===========================================================================

BEZEL_TEST(codegen_9499_generic_ctor_body_self_new,
           generic_self_construction_in_own_ctor_body_compiles_and_runs) {
    // The issue's shape, with the self-construction guarded so the generated
    // program terminates. Pre-fix the COMPILER crashed (SIGSEGV in codegen),
    // so the row was RED; post-fix the program compiles, runs, prints 19900
    // and leaks nothing over its 200 constructions.
    JitResult r = runAotChecked(kGenericSelfNewGuarded);
    expectClean(r, 0, "19900\n");
}

BEZEL_TEST(codegen_9499_generic_ctor_body_self_new,
           generic_self_construction_in_own_ctor_body_compiles) {
    // The issue's literal repro. The compile-success oracle: the compiler must
    // not have DIED. Pre-fix the compiler died with a SIGSEGV in codegen (the
    // harness reports "compiler CRASHED (signal 11)"), which is the whole
    // defect.
    JitResult r = runAot(kGenericSelfNewUncalled);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}
