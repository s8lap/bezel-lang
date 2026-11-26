// Regression tests for issue #9341 — a closure LOCAL passed to a GENERIC
// bare-`T` formal that the callee only FORWARDS to a function-typed parameter
// was never released: one 64-byte closure cell leaked per call.
//
// THE DEFECT.  §28.3 (v0.360) *Set-erasing positions*: "a position declared
// `Object` … and a field …, parameter, return slot, `ref` or `out` location …
// whose declared, pre-substitution type … is a bare type parameter, at an
// instantiation substituting a function type or `Object`, nullable or not, for
// it" is a SET-ERASING position — the declared type announces no source set,
// so the callee holds no reference past the call and the CALLER keeps the
// obligation.  §14.1 (v0.360) reads the generic body at the instantiation
// (`T := () -> int`), and §28.9 (v0.360) makes the function value
// runtime-managed: the caller's own +1 on the closure cell is the caller's to
// discharge exactly once, at its scope end.
//
// The callee's use of the formal is a FORWARD: `f(x)`, handing the callback
// on to a function-typed parameter.  §28.14 (v0.360) *The call-bounded
// default* makes a plain function-typed parameter call-bounded — "the callee
// receives the callback for the duration of the call only" — and at THIS
// instantiation the forwarded position's declared type is the same bare type
// parameter, substituted with the same function type, so it is a plain
// function-typed parameter too.  The callee therefore keeps nothing past the
// call, and the caller's local must be released at its scope end.
//
// BEFORE THE FIX the argument was classified as an ESCAPE: the escape walk's
// generic-formal arm used the strict invocation-only walk
// (`calleeBodyUsesFormalOnlyByInvocation`), which declines a forward, and the
// forwarding proof declined a position declared at a bare type parameter.
// `collectClosureReleaseEligible` therefore never armed the local's scope-end
// `bz_closure_release`, and the local's own +1 was never dropped.
//
// MEASURED on the base (`r30-c1` @ c1ae98954) with the issue's own repro
// under `bezelc --sanitize=address` (LeakSanitizer), 200 iterations:
//
//   Direct leak of 12800 byte(s) in 200 object(s)
//   SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s).
//
// 64 bytes is the closure cell, once per call.
//
// ORACLE.  `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (lane contract §5:
// disposal / ownership work runs under ASan).  Every row asserts the
// program's own output AND that LeakSanitizer counted nothing, so a silent
// zero-fill cannot pass.  The rows LOOP (200 iterations inside the program),
// so the leak cannot hide under the sanitizer's noise.
//
// The rows below are RED on the base and GREEN with the fix.  The controls
// that pin the shapes this fix must NOT change — the non-generic twin, a
// formal STORED into a field, a formal RETURNED, and an explicit type
// argument that binds the type parameter to a non-function type — are green
// on the base as well and are therefore NOT gtest rows (CLAUDE.md: "a gtest
// row that is green on the base pins nothing"); they are left as corpus
// candidates under the lane's probe directory, each with the spec sentence
// that decides it.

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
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
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// THE REGRESSION ROW — the issue's own repro, verbatim in shape, amplified
// 200x (the issue's own measurement).  The closure LOCAL is passed to a
// generic bare-`T` formal whose callee only forwards it to a function-typed
// parameter; the local must be released at ITS scope end.
//
// RED on the base (12800 B / 200 allocations — the 64 B closure cell, once
// per call), GREEN with the fix.
BEZEL_TEST(generic_t_closure_arg_call_bounded_9341,
           type_param_borrow_forwarded_once_reclaims_the_caller_local_200x) {
    const std::string src =
        "module M; import System; "
        "public class G "
        "  public static method CallOnly<T>(x: T, f: (T) -> int): int "
        "    return f(x); "
        "  end CallOnly; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0 ..< 200 do "
        "      var h: () -> int := lambda() => 2; "
        "      acc := acc + G.CallOnly(h, lambda(g: () -> int) => g()); "
        "    end for; "
        "    Console.WriteLine($\"{acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "400\n");
}

// The FORWARDED-TWICE sibling — the same value handed on through a SECOND
// generic method before it reaches the function-typed parameter.  Each hop's
// position is declared at that hop's own type parameter, which the call
// binds to the forwarded value's type (a function type here), so every hop is
// a plain function-typed parameter at this instantiation and the chain keeps
// nothing past the call.
//
// RED on the base (12800 B / 200 allocations), GREEN with the fix.
BEZEL_TEST(generic_t_closure_arg_call_bounded_9341,
           type_param_borrow_forwarded_twice_through_a_second_generic_method_200x) {
    const std::string src =
        "module M; import System; "
        "public class G "
        "  public static method Inner<T>(x: T, f: (T) -> int): int "
        "    return f(x); "
        "  end Inner; "
        "  public static method Outer<T>(x: T, f: (T) -> int): int "
        "    return Inner(x, f); "
        "  end Outer; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0 ..< 200 do "
        "      var h: () -> int := lambda() => 2; "
        "      acc := acc + G.Outer(h, lambda(g: () -> int) => g()); "
        "    end for; "
        "    Console.WriteLine($\"{acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "400\n");
}

// The FORWARDED-TWICE-IN-ONE-BODY sibling — the same formal forwarded to the
// same function-typed parameter TWICE (`f(x) + f(x)`).  The callee takes no
// reference of its own either way, so the caller's local is released exactly
// ONCE at its scope end: a release that ran per forward would double free.
//
// RED on the base (12800 B / 200 allocations), GREEN with the fix.
BEZEL_TEST(generic_t_closure_arg_call_bounded_9341,
           type_param_borrow_forwarded_twice_in_one_body_releases_once_200x) {
    const std::string src =
        "module M; import System; "
        "public class G "
        "  public static method CallOnly<T>(x: T, f: (T) -> int): int "
        "    return f(x) + f(x); "
        "  end CallOnly; "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0 ..< 200 do "
        "      var h: () -> int := lambda() => 2; "
        "      acc := acc + G.CallOnly(h, lambda(g: () -> int) => g()); "
        "    end for; "
        "    Console.WriteLine($\"{acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "800\n");
}

}  // namespace
