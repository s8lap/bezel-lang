// Codegen — issue #9448 / §22.8 (v0.360): a class whose OWN field
// initializer constructs an instance of its OWN class must COMPILE.
//
// THE DEFECT (issue #9448). The no-explicit-ctor construction path INLINES
// the class's own field-initializer sequence at the construction site
// (`lowerNew`'s no-ctor branch → `emitOwnFieldInit`), and the initializer
// itself contains a `new K()`:
//
//   lowerNew(K) → emitOwnFieldInit(K) → lowerExpr(the initializer)
//               → lowerNew(K) → emitOwnFieldInit(K) → …
//
// The inlining never terminated: the compiler died with a SIGSEGV (a stack
// overflow in codegen) on every program of that shape. MEASURED on the base
// (the issue's own repro files): `d5_exact_orig.bzl`, `e6_self_new_only.bzl`
// and `e2_user_method.bzl` all killed `bezelc -c` with signal 11, and so did
// a two-class cycle (A's initializer makes a B, B's makes an A).
//
// §22.8 (v0.360) ADMITS the initializer: "Field initializers may reference:
// constants, literals, static members of any type … `new` expressions …" and
// forbids only "… `this`, instance members, `base`, virtual methods, or any
// expression that would observe `this` indirectly". `(new K()).ToString()`
// observes a DIFFERENT object, not the half-built receiver — so the program
// is legal and the compiler must COMPILE it. A compiler crash is the worst
// possible answer: the diagnostic is lost and the exit status carries no
// information about the program.
//
// THE FIX (src/codegen/LlvmBackend_Setup.cpp, `emitOwnFieldInit`). A
// RE-ENTRANT request — one for a class whose own field-initializer sequence
// is ALREADY being lowered — does not inline that sequence a second time: it
// CALLS the compiled per-class function that runs the SAME sequence, so the
// nested construction still runs the class's own field initializers
// (§22.8: they run exactly once per instance construction) and the recursion
// becomes a CALL. The generated program's OWN run-time recursion (the issue's
// explicitly out-of-scope half) is then the program's own business.
//
// THE ROWS.
//
//  1. `self_new_expr_in_own_field_initializer_compiles_and_runs` — the
//     issue's shape with the self-construction GUARDED by a static depth
//     counter, so the generated program TERMINATES (the issue's run-time
//     recursion is out of scope) and the row can assert the program's own
//     output, its exit code and the leak count. The program LOOPS 200×
//     (the issue's own repro shape), so a leak cannot hide under the
//     sanitizer's noise.
//
//  2. `self_new_expr_own_field_initializer_compiles` — the issue's shape 1
//     ("the class's initializer constructs `new K()`, and the program
//     constructs one"): the construction site is a static method Main does
//     NOT call, so the COMPILE-time trigger is exactly the issue's (the
//     field-initializer sequence is lowered, and it contains `new K()`) while
//     the generated program still terminates. Pre-fix the compiler died with
//     a SIGSEGV in codegen; the oracle is the compile-success one
//     (`diagnosticMessageContains(r, "compiler CRASHED")`).
//
//  3. `self_new_expr_user_method_own_field_initializer_compiles` — the
//     issue's shape 3 ("the initializer calls a USER method instead of the
//     root's `ToString`: `(new K()).M2()`"). The issue measured that the
//     root's `ToString` is not what matters — a user-declared method
//     reproduces it exactly.
//
// The issue's other two shapes (the initializer constructs `new K()` and the
// program constructs NONE — the field-initializer sequence is then never
// lowered, so the compiler never sees the cycle; and a PLAIN LITERAL
// initializer) are green on the base and pin nothing as gtest rows: they are
// in the probe directory under `corpus-candidates/`.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row
// asserts the program's own output and exit value as well as the leak count.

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

// ROW 1's program. §22.8: the field initializer may reference a `new`
// expression, so a class whose OWN initializer constructs its own class is
// legal and the compiler must compile it. The self-construction is GUARDED by
// a static depth counter, so the generated program TERMINATES — the issue's
// own run-time recursion is out of scope — while the compiler still lowers
// the guarded branch, which is where the §22.8 cycle lived.
//
// The program LOOPS 200× (the issue's own repro shape): each iteration
// constructs a K, reads its `X` and adds its length, so a leak (or a
// zero-filled field) cannot hide under the sanitizer's noise. The expected
// output is 200 × len("leaf") = 800.
//
// Pre-fix: the COMPILER died with a SIGSEGV in codegen (the field-initializer
// sequence was inlined into itself), so the row never reached the program.
const char* kSelfNewGuarded =
    "module M; "
    "class K "
    "  private static readonly depth: int := 0; "
    "  public property X: string := "
    "    (if K.depth = 0 then \"leaf\" else (new K()).ToString()); "
    "end K; "
    "class C "
    "  public static method Main(): int "
    "    var total: int := 0; "
    "    for var i in 0..<200 do "
    "      var k := new K(); "
    "      total := total + k.X.Length; "
    "    end for; "
    "    Console.WriteLine(total); "
    "    return 0; "
    "  end Main; "
    "end C;";

// ROW 2's program — the issue's shape 1. The class's own field initializer
// constructs an instance of its OWN class (`(new K()).ToString()`), and the
// program constructs one too — in a static method Main does NOT call, so the
// COMPILE-time trigger is exactly the issue's (the field-initializer sequence
// IS lowered, because the method's body is compiled, and it contains
// `new K()`) while the generated program itself terminates.
//
// Pre-fix: `bezelc -c` died with a SIGSEGV (a stack overflow in codegen).
const char* kSelfNewUncalled =
    "module M; "
    "class K "
    "  public property X: string := (new K()).ToString(); "
    "end K; "
    "class C "
    "  public static method Main(): int "
    "    return 0; "
    "  end Main; "
    "  public static method Make(): owned K "
    "    return new K(); "
    "  end Make; "
    "end C;";

// ROW 3's program — the issue's shape 3: the initializer calls a USER-declared
// method instead of the root's `ToString`. The issue measured that the root's
// members are not what matters ("a user-declared method reproduces it
// exactly"): what is needed is a `new K()` (anywhere) plus K's own field
// initializer constructing a K.
//
// Pre-fix: `bezelc -c` died with a SIGSEGV, exactly as shape 1 did.
const char* kSelfNewUserMethodUncalled =
    "module M; "
    "class K "
    "  public method M2(): string => \"m\"; "
    "  public property X: string := (new K()).M2(); "
    "end K; "
    "class C "
    "  public static method Main(): int "
    "    return 0; "
    "  end Main; "
    "  public static method Make(): owned K "
    "    return new K(); "
    "  end Make; "
    "end C;";

}  // namespace

// ===========================================================================
// #9448 — §22.8: a field initializer may construct the class it belongs to
// ===========================================================================

BEZEL_TEST(codegen_9448_field_init_own_field_self_new,
           self_new_expr_in_own_field_initializer_compiles_and_runs) {
    // The issue's shape, with the self-construction guarded so the generated
    // program terminates. Pre-fix the COMPILER crashed (SIGSEGV in codegen),
    // so the row was RED; post-fix the program compiles, runs, prints 800 and
    // leaks nothing over its 200 constructions.
    JitResult r = runAotChecked(kSelfNewGuarded);
    expectClean(r, 0, "800\n");
}

BEZEL_TEST(codegen_9448_field_init_own_field_self_new,
           self_new_expr_own_field_initializer_compiles) {
    // The compile-success oracle: the compiler must not have DIED. Pre-fix
    // the compiler died with a SIGSEGV in codegen (the harness reports
    // "compiler CRASHED (signal 11)"), which is the whole defect.
    JitResult r = runAotChecked(kSelfNewUncalled);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    expectClean(r, 0, "");
}

BEZEL_TEST(codegen_9448_field_init_own_field_self_new,
           self_new_expr_user_method_own_field_initializer_compiles) {
    // The issue's shape 3: a USER-declared method in the initializer instead
    // of the root's `ToString`. The compile-success oracle, as above.
    JitResult r = runAotChecked(kSelfNewUserMethodUncalled);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    expectClean(r, 0, "");
}
