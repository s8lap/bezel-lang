// fix #10551 (§14.5 phase 1 / phase 2, §22.4, §5.1, v0.361) — a call whose
// lambda argument's parameter type is bound by a callee type parameter, where
// the binding argument comes AFTER an inline `out` declaration, must see that
// binding: the phase-1 bindings are COMPLETE over ALL the arguments before
// phase 2 types the lambda (§14.5's phase order).
//
// THE DEFECT (#10551).  The inline `out` declaration splits the call's
// arguments into SEGMENTS (the arguments between two inline `out`
// declarations), and the scope rule (#8394: an inline `out` declaration puts
// a name in scope, and a lambda that PRECEDES it textually must not see that
// name) forced the segments to be visited in order.  A lambda in an EARLIER
// segment was therefore visited BEFORE the later segment's arguments, so the
// phase-1 binding its parameter type needs (`T := string`, from the
// `"hello"` argument) was not yet established at the lambda's turn:
//
//   line  4:  ... Two<T>(f: (T) -> string, out n: int, x: T): string
//   line 10:  G.Two(lambda(v) => v.Length, out var n, "hello")
//
// The lambda's parameter type stayed OPEN (the callee's own `T`), the check
// of the lambda's BODY against the formal was SKIPPED, and the codegen then
// lowered the lambda with the placeholder type and the module failed IR
// verification — MALFORMED IR:
//
//   Function return type does not match operand type of return inst!
//     ret i32 %str.len.i32
//   ptrbezelc: codegen error: IR verification failed (malformed IR emitted)
//
// THE FIX (src/sema/ExprTypecheck_Exprs.cpp).  The phase-2 lambdas are
// visited AFTER the call's other arguments for EVERY call — §14.5's phase
// order: "phase 1 (Argument-driven unification) completes over ALL the
// arguments BEFORE phase 2 (Function-typed arguments, left to right) starts"
// — so the binding argument is known at the lambda's turn, and the #8394
// scope rule is kept by HIDING the inline `out` declaration's name while a
// lambda that precedes it textually has its body typed.
//
// THE VERDICT.  The issue's literal repro is a plain TYPE ERROR, not a
// compiler crash: the lambda's body returns an `int` (`v.Length`) against a
// `(T) -> string` formal, so §5.1 rejects it — "the lambda body's returned
// value has a type that is not implicitly convertible to the target type".
//
// THE ROWS.  The row below is RED on the base (with the src file reverted
// and `--no-results-cache`): the program does not compile at all there — the
// codegen fails IR verification — so the row finds no diagnostic.
//
// The ADMITTING TWINS of this shape — the same call with `lambda(v) => v`
// (which prints the bound string), the same call with an `int`-returning
// formal and `lambda(v) => v.Length` (which prints the bound length `5`),
// the same call with the inline `out` declaration LAST, the same call with
// NO inline `out` declaration, the same call whose LATER argument reads the
// declaration's name, and the scope-rule shape (a lambda that precedes the
// declaration does not see its name) — are green on the base AND on the fix,
// so they pin nothing as a regression test (lane contract §7 and §19a: "The
// twin belongs in the matrix and in corpus-candidates/, not as a gtest row").
// They are filed as corpus candidates instead:
//   /var/tmp/bezel-scratch/r45-m91-inline-out-lambda/probes/corpus-candidates/
//     lambda_phase2_late_binding_outvar_twin.bzl
//     lambda_phase2_late_binding_outvar_length_twin.bzl
//     lambda_phase2_late_binding_outvar_outdecl_last.bzl
//     lambda_phase2_late_binding_outvar_no_outdecl.bzl
//     lambda_phase2_late_binding_outvar_read_by_later_arg.bzl
//     lambda_phase2_late_binding_outvar_scope.bzl

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// ---------------------------------------------------------------------------
// The issue's literal repro.  `Two`'s FIRST parameter is the one whose type
// parameter `T` only the THIRD argument binds, and the call carries an
// inline `out var` declaration BETWEEN them:
//
//   line  4:  ... Two<T>(f: (T) -> string, out n: int, x: T): string
//   line 10:  G.Two(lambda(v) => v.Length, out var n, "hello")
//
// With `T := string` established (phase 1, from the `"hello"`), the lambda's
// parameter is a `string` and its body returns an `int` — §5.1 rejects it.
// ---------------------------------------------------------------------------
const char* kRepro =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Two<T>(f: (T) -> string, out n: int, x: T): string\n"
    "    n := 1;\n"
    "    return f(x);\n"
    "  end Two;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"[\" + G.Two(lambda(v) => v.Length, out var n, \"hello\") + \"]\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

} // namespace

// ---------------------------------------------------------------------------
// (1) The issue's literal repro.  §5.1 / §27.3: the lambda's inferred
// return type must equal the target's return slot or implicitly convert to
// it — an `int` does not convert to a `string`.  The compiler reports that
// as a diagnostic at the lambda's body, and it emits NO malformed IR.
//
// RED on the base: the module does not compile at all — the codegen lowers
// the lambda at the placeholder and the module fails IR verification
// (MALFORMED IR), so no diagnostic is found and the program never runs.
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_phase2_late_binding_outvar_10551,
           the_late_binding_argument_types_the_lambda_14_5) {
    auto r = runAot(kRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the lambda body's returned value has a type that is not "
           "implicitly convertible to the target type"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
}
