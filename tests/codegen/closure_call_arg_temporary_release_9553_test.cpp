// Regression tests for issue #9553 — a closure-returning CALL used directly as
// a call ARGUMENT leaked its 64 B closure cell on every call.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §28.9 (v0.360): "Runtime management governs the *function value itself*
//     — the heap-allocated closure object that backs it" — so every reference
//     to that object is given back exactly once, by the holder that took it.
//   * §28.3.11 (v0.360): an unbound owned temporary used only by borrowing
//     operations is released at the full-expression boundary.
//   * §28.14 (v0.360): a function-typed parameter declared without `scoped`
//     is call-bounded — the callee receives the callback for the duration of
//     the call only and may not store or return it — so the caller's
//     reference on the argument is the caller's to give back. A `scoped`
//     formal's store takes its OWN reference, so the caller's is still the
//     caller's to give back.
//   * §27.5 (v0.360): a call to a function-typed-returning callee hands the
//     caller the callee's single +1 on the returned closure.
//
// THE DEFECT.
//
//     t := t + Apply(Mk(), 5);        // Mk(): (int) -> int
//
// `Mk()` is a closure-RETURNING CALL: the caller owns the one reference the
// callee minted. Used as an argument it is bound to nothing, so no scope-end
// release ever sees it. The call-site release of a PRODUCER argument
// (`prepareCallClosureArgRelease`) recognised only a lambda literal / method
// reference (`isPlusOneClosureProducer`), not the closure-returning calls the
// closure-local bind walk already recognises (`isUserMethodClosureReturnCall`,
// `isLambdaClosureReturnCall`).
//
// MEASURED on the base (`r30-c1` @ 78c1a4eb6, the issue's own repro over 200
// iterations, `bezelc --sanitize=address`): "SUMMARY: AddressSanitizer: 12800
// byte(s) leaked in 200 allocation(s)" — one 64 B cell per call; the output
// (3000) is correct.
//
// THE STORING AND RETURNING CALLEE. A plain function-typed formal may not be
// stored into a collection or returned (§28.14: both are rejected at compile
// time — "parameter `g` is call-bounded; declare it `scoped` to store it"), and
// a `scoped` formal does not admit a closure-returning call's result (§28.14:
// "pass a lambda literal, a method reference, or a capture-free function"), so
// the double-release the call-site release would risk on such a callee has no
// admitted program to occur in; those rejections are corpus candidates, not
// rows here. At a bare type-parameter formal the call-site release stays
// fail-closed (it leaks, never frees).
//
// ORACLE. `runAotChecked` (ASan over the generated module, LeakSanitizer at
// exit). Every row loops 200 times so a per-call leak cannot hide.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro, verbatim from #9553's body.
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_arg_temporary_release_9553,
           issue_repro_closure_returning_call_as_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): (int) -> int => lambda(x: int) => x * 3;
  static method Apply(g: (int) -> int, v: int): int => g(v);
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Apply(Mk(), 5);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "3000\n");
}

// ===========================================================================
// ROW 2 — #8923's own repro shape: the call is a call through a LAMBDA-typed
// local (`g: () -> () -> int`), the `isLambdaClosureReturnCall` twin.
// RED on the base. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_arg_temporary_release_9553,
           lambda_local_call_as_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Take(f: () -> int): int => f();
  public static method Main(): int
    var g: () -> () -> int := lambda(): () -> int => lambda() => 3;
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Take(g());
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "600\n");
}

// ===========================================================================
// ROW 3 — a SYNC ITERATOR callee: the iterator's frame takes its own +1 on
// the callback at construction and drops it at Dispose (#1864), so the
// caller's reference on the closure-returning call is still the caller's to
// give back — the `rel.syncIter` arm of the same call-site release. The
// callee's values are read AFTER the call returns, so a wrongly early release
// would be a use after free the ASan leg reports.
// RED on the base. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_arg_temporary_release_9553,
           sync_iterator_callee_frame_keeps_its_own_reference_spec_28_14) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): (int) -> int => lambda(x: int) => x * 3;
  static method Gen(f: (int) -> int): IEnumerable<int>
    yield return f(1);
    yield return f(2);
  end Gen;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      for var v in Gen(Mk()) do
        t := t + v;
      end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "1800\n");
}

// ===========================================================================
// ROW 4 — two closure-returning calls in ONE argument list, one of them
// nested as the argument of the other call: each call's cell is released
// once.
// RED on the base. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(closure_call_arg_temporary_release_9553,
           several_call_arguments_each_release_once_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  static method Mk(): (int) -> int => lambda(x: int) => x * 3;
  static method Apply(g: (int) -> int, v: int): int => g(v);
  static method Two(g: (int) -> int, h: (int) -> int): int => g(1) + h(2);
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Two(Mk(), Mk()) + Apply(Mk(), Apply(Mk(), 1));
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                0, "3600\n");
}
