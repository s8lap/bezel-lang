// Sema — §14.5 / §22.5 / #10061: an un-annotated LAMBDA argument passed by
// NAME to a generic method is typed against the formal it NAMES, wherever
// the lambda (or any other named argument) is written.
//
// THE RULE. §22.5 (v0.361), *Optional parameters and named arguments*:
// "Named arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound
// by at most one supplied argument." §14.5 (v0.361), *Inputs and phases*:
// "Inference runs after arity filtering and named-argument binding (§22.5)
// fix the argument-to-parameter correspondence"; phase 1 unifies every
// non-function-typed argument, and phase 2 then, "for each lambda-literal
// argument in argument order: the bindings established so far are
// substituted into its parameter's function type; if every parameter
// position of the lambda is then closed, the lambda's parameters take those
// types … and the body is typed". The lambda's PARAMETER is the formal §22.5
// binds it to — its written position cannot matter.
//
// THE DEFECT (#10061, MEASURED on the base r30-c1 @ c9cff6b68). The call-
// argument visitor in `ExprTC` (src/sema/ExprTypecheck_Exprs.cpp) chose the
// formal a lambda argument is typed against by the argument's WRITTEN index
// (`formalFnParamType2(pos2)`, `pos2` = the written index), and its §14.5
// phase-2 machinery (`phase2Eligible2`, `deferredLam2`,
// `inferredFnParamType2`) both paired arguments with formals by written
// index and stood down entirely when a named argument sat away from its own
// formal's position. So `MapIn(f := lambda(v) => v + 1, x := 3)` over
// `MapIn<T, R>(x: T, f: (T) -> R): R` typed the lambda against nothing, its
// `v` stayed untyped, and the call was rejected — "cannot infer the type
// argument `R` of `MapIn`'s call" — while `MapIn(x := 3, f := lambda(v) =>
// v + 1)` compiled and printed 4. Other reorderings were rejected at the
// lambda body (`+` "requires both operands to be `string`") or, worse,
// accepted and miscompiled (a three-type-parameter call printed an EMPTY
// line; another failed the IR verifier).
//
// THE FIX. The visitor computes the §22.5 binding once, with sema's own
// `bindArgsToParams`, and reads each argument's formal through it; phase 2
// runs whenever the call binds. Codegen's lambda pre-pass reads the same
// binding since #10059, which is what the former stand-down protected.
//
// ⚠ Every row is RED on the base. The in-order named spelling, the all-
// positional spelling, a typed lambda written first and a NON-generic callee
// with a reordered lambda are green on the base and travel as conformance-
// corpus candidates (lane contract §7), not as rows.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

const char* kCallee =
    "module M; "
    "public class G "
    "  public static method MapIn<T, R>(x: T, f: (T) -> R): R "
    "    return f(x); "
    "  end MapIn; "
    "  public static method Tri<A, B, C>(a: A, b: B, c: C, "
    "                                    f: (A, B, C) -> string): string "
    "    return f(a, b, c); "
    "  end Tri; "
    "  public static method Pair2<T, U>(u: U, t: T, "
    "                                   f: (T, U) -> string): string "
    "    return f(t, u); "
    "  end Pair2; "
    "  public static method Dflt<T, R>(x: T, f: (T) -> R, "
    "                                  n: int := 3): R "
    "    return f(x); "
    "  end Dflt; "
    "  public method Inst<T, R>(x: T, f: (T) -> R): R "
    "    return f(x); "
    "  end Inst; "
    "end G; "
    "public class Program ";

std::string program(const std::string& mainBody) {
    return std::string(kCallee) +
           "  public static method Main(): int " + mainBody +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

} // namespace

// ROW 1 — the issue's own repro, plus a `string` T whose lambda returns an
// `int` R. Base: rejected, "cannot infer the type argument `R` of `MapIn`'s
// call". Fixed: "4" and "2".
BEZEL_TEST(sema_named_arg_reordered_lambda_inference_10061,
           issue_repro_lambda_written_before_the_t_argument) {
    auto r = runAot(program(
        "    var a: int := G.MapIn(f := lambda(v) => v + 1, x := 3); "
        "    Console.WriteLine(a.ToString()); "
        "    Console.WriteLine(G.MapIn(f := lambda(v) => v.Length, "
        "                              x := \"hi\").ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n2\n");
}

// ROW 2 — THREE type parameters, the lambda's body reading all three. First
// the lambda written FIRST, then the lambda in its own (last) position with
// the other three arguments reversed. Base: the first was ACCEPTED and
// printed an empty line; the second failed the IR verifier ("Integer
// arithmetic operators only work with integral types!" — `+` lowered over
// an untyped `r`). Fixed: "72.5s" twice.
BEZEL_TEST(sema_named_arg_reordered_lambda_inference_10061,
           three_type_params_lambda_first_and_others_reversed) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Tri(f := lambda(p, q, r) => "
        "        p.ToString() + q.ToString() + r, "
        "        c := \"s\", b := 2.5, a := 7L)); "
        "    Console.WriteLine(G.Tri(c := \"s\", b := 2.5, a := 7L, "
        "        f := lambda(p, q, r) => p.ToString() + q.ToString() + r)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "72.5s\n72.5s\n");
}

// ROW 3 — the T-typed formal declared AFTER the U-typed one, the lambda
// taking `(T, U)` and written first, `u` and `t` reversed. The body's
// `b + 1` reads U as `int`. Base: rejected (`+` "requires both operands to
// be `string`" — `b` untyped). Fixed: "2.5,8".
BEZEL_TEST(sema_named_arg_reordered_lambda_inference_10061,
           two_type_params_declared_out_of_order) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Pair2(f := lambda(a, b) => "
        "        a.ToString() + \",\" + (b + 1).ToString(), "
        "        u := 7, t := 2.5)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5,8\n");
}

// ROW 4 — a DEFAULTED formal no argument binds (§14.5: "omitted optional
// parameters contribute nothing"), and an INSTANCE generic method, each with
// the lambda written first. Base: both rejected, "cannot infer the type
// argument `R`". Fixed: "4" twice.
BEZEL_TEST(sema_named_arg_reordered_lambda_inference_10061,
           defaulted_formal_and_instance_method) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Dflt(f := lambda(v) => v + 1, "
        "                             x := 3).ToString()); "
        "    var g := new G(); "
        "    Console.WriteLine(g.Inst(f := lambda(v) => v + 1, "
        "                             x := 3).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n4\n");
}
