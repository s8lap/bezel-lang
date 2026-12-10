// Regression tests for issue #9319 — a generic method with NO RETURN TYPE
// ("void") accepted two arguments that bind the same type parameter to
// different types, while its non-void twin refused the same call.
//
// THE ISSUE'S REPRO (v0.361, §14.5 *Agreement* / §14.1 / #896):
//
//     public static method PushIt<T>(st: Stack<T>, x: T)
//     G.PushIt(st, f);          // st: Stack<Object>, f: () -> int
//
// `st` binds `T` to `Object` (the invariant `Stack<T>` position) and `f` binds
// `T` to `() -> int` (the bare-`T` position) — two different bindings for one
// type parameter.
//
// THE RULE. §14.5 (v0.361), *Agreement*: "All bindings a type parameter
// receives — across arguments, lambda returns, and the target — must be the
// **same type**. Two different bindings are an inference failure: a compile
// error naming the type parameter and both types, remedied with explicit type
// arguments or an explicit cast. The compiler computes no common supertype and
// no widened join." The rule reads the ARGUMENTS; the callee's return type is
// not part of it, so a void generic method is no more exempt than a
// non-void one.
//
// MEASURED on r30-c1 (db69d8c9d, `bezelc -c`): the program compiled CLEAN (rc=0,
// no diagnostic) and printed `ok`; the issue's runtime leg then died with
// `Unhandled exception: System.NullReferenceException` (rc 70) because the
// function value had gone into an `Object` slot unboxed. The NON-VOID twin of
// the same call — `Put<T>(b: Box<T>, x: T): int` with `Box<Object>` and a
// `string` — is refused with the house diagnostic:
//
//     inconsistent type-argument inference: type parameter `T` cannot be
//     bound to both `Object` and a different type — all arguments for a type
//     parameter must agree (§14.1, #896)
//
// so the two arms of the SAME inference disagreed on the SAME shape: the
// disagreement was detected in both, and REPORTED only in the non-void one.
//
// THE SITE. `ExprTC::typeCall` has two arms for a generic METHOD call — the
// non-void arm (`md->returnType` ascribed) and the void arm (`!md->returnType`).
// Both run the §14.5 phase-1 unification (`ExprTC::unifyArgSubst`), and both
// collect the disagreeing bindings in `inferConflicts`. Only the non-void arm
// REPORTED them: the void arm's own comment said so — "a disagreeing
// inference on a void generic method is accepted here today, and reporting it
// is a separate §14.5 concern" — and it left the call admitted.
//
// THE FIX. The void arm now reports the disagreement with the non-void arm's
// own diagnostic and abandons the call (no constraint check, no codegen),
// exactly as the sibling arm does. The diagnostic text is the house text, so
// the two arms cannot drift.
//
// ORACLE. `runAot`. The reject row asserts the rejection AND the diagnostic's
// own wording, so the row cannot pass on an unrelated rejection, and it
// asserts the reject was a COMPILE-time reject with a real location (never a
// crash, a timeout or a sanitizer report).
//
// The ACCEPT row is the suite's NAMED BOUNDARY CONTROL: it is green on the
// base and on the fix, and it is RED under the wrong fix the commit body
// names (a fix that refuses the EXPLICIT type-argument form, which is §14.5's
// own remedy: "remedied with explicit type arguments or an explicit cast").
// The other admitting twins of this shape are corpus candidates under the
// lane's probe directory (`corpus-candidates/`).
//
// Cite: spec §14.5 (*Agreement* — all bindings for a type parameter must be
// the same type), §14.1 (the diagnostic's own citation), §22.6 (the argument's
// static type at the call), v0.361. Related: #896 (the diagnostic's own
// citation), #10449 / #8703 / #10107 (the §14.2 bound arm of the same
// inference).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The house §14.1 / #896 disagreement diagnostic, in the compiler's own
// wording — the text the NON-VOID arm has always reported for this shape.
constexpr const char* kInconsistentInference =
    "inconsistent type-argument inference: type parameter `T` cannot be bound "
    "to both `Object` and a different type — all arguments for a type "
    "parameter must agree (\xC2\xA7" "14.1, #896)";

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
// LSan prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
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

}  // namespace

// ═════════ The issue's repro ══════════════════════════════════════════════
//
// `G.PushIt(st, f)` with `st: Stack<Object>` and `f: () -> int`: `T` is bound
// to `Object` at the invariant `Stack<T>` position and to `() -> int` at the
// bare-`T` position.
//
// MEASURED on the pre-fix compiler (r30-c1, db69d8c9d): the program COMPILED
// CLEAN (rc=0, no diagnostic) and printed `ok` — and the issue's runtime leg
// then died with `Unhandled exception: System.NullReferenceException` (rc 70).
// The NON-VOID twin of the same call is refused with the wording this row
// pins.
BEZEL_TEST(generic_void_method_type_arg_agreement_9319,
           issue_repro_function_value_at_a_bare_t_parameter_rejected_spec_14_5) {
    auto r = runAot(R"BZ(
module Repro;
import System;
import System.Collections;
public class G
  public static method PushIt<T>(st: Stack<T>, x: T)
    st.Push(x);
  end PushIt;
end G;
public class Program
  public static method Main(): int
    using var st: Stack<Object> := new Stack<Object>();
    var f: () -> int := lambda() => 2;
    G.PushIt(st, f);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)BZ");
    // The program is REFUSED, so it never runs: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kInconsistentInference));
    // No sanitizer report: the program never ran, so nothing was executed.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ═════════ Named boundary control (green on BOTH arms) ════════════════════
//
// §14.5's own remedy for a disagreeing inference: "remedied with explicit
// type arguments or an explicit cast". The EXPLICIT type-argument form names
// the type argument, so no inference runs and the call is admitted.
//
// MEASURED on the base and on the fix: this program is ADMITTED (rc=0) and
// prints the loop's count. The 200 iterations give the sanitizer leg a leak
// signal; the program leaks nothing.
//
// WRONG FIX CAUGHT: a fix that refuses the explicit form too — e.g. one that
// checks the agreement at the call site whatever the type arguments are —
// would reject this row.
BEZEL_TEST(generic_void_method_type_arg_agreement_9319,
           explicit_type_argument_form_stays_admitted_spec_14_5) {
    auto r = runAot(R"BZ(
module Repro;
import System;
import System.Collections;
public class G
  public static method PushIt<T>(st: Stack<T>, x: T)
    st.Push(x);
  end PushIt;
end G;
public class Program
  public static method Main(): int
    var n: int := 0;
    for var i in 0..<200 do
      using var st: Stack<Object> := new Stack<Object>();
      do
        var f: () -> int := lambda() => 2;
        G.PushIt<Object>(st, f);
      end;
      n := n + 1;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}
