// Codegen — §22.5 / §14.5 / #10059: a REORDERED named argument at a call
// that also passes a LAMBDA must not lower the lambda at the wrong T.
//
// THE RULE. §22.5 (v0.361), *Optional parameters and named arguments*:
// "Named arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound
// by at most one supplied argument" — a NAMED argument binds the parameter it
// NAMES, whatever its written position. §14.5 (v0.361), *Type-argument
// inference for generic methods*, *Inputs and phases*: "Inference runs after
// arity filtering and named-argument binding (§22.5) fix the argument-to-
// parameter correspondence; omitted optional parameters contribute nothing."
//
// THE DEFECT (#10059, MEASURED on the base r30-c1 @ c9cff6b68). #9328 taught
// `Emitter::applyMethodGenericSubst` (the callee's monomorphization input) to
// read the §22.5 binding, but `Emitter::lowerCall`'s LAMBDA PRE-PASS
// (src/codegen/LlvmBackend_Calls2.cpp, the `hasLambdaArg` block) still paired
// `md->params[pi]` with `call.args[pi]`. The pre-pass fixes the substitution
// the lambda argument is lowered under, so for `Mix(n := 7, x := 2.5, f :=
// lambda(v) => v.ToString())` over `Mix<T>(x: T, n: int, f: (T) -> string)`
// the lambda's `v` was lowered at T = int (from `n := 7`) while the callee
// was specialized at T = double and handed it a double. MEASURED on the base:
// `243/7` (a double's bits read as an int), `3923584/7` for a string `x`
// (a pointer's bits), an ASan SEGV for a defaulted formal and for a `Range`
// argument, and malformed IR ("Function return type does not match operand
// type of return inst!") for a lambda returning its `string` parameter.
//
// THE FIX. Both pre-pass loops (the bare-`T` formal loop and the #8393
// `IEnumerable<T>`-at-a-`Range` loop) run against `bindCallArgsToParams` —
// the same lookup `applyMethodGenericSubst` and `buildOrderedArgs` perform.
//
// ⚠ ORACLE DISCIPLINE. Every row asserts STDOUT: the defect prints a
// plausible number where a double belongs, so an exit-status oracle cannot
// see it. Every row is RED on the base. The in-order positional call and the
// in-order named call are green on the base and travel as conformance-corpus
// candidates (lane contract §7), not as rows.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

const char* kCallee =
    "module M; "
    "public class G "
    "  public static method Mix<T>(x: T, n: int, f: (T) -> string): string "
    "    return f(x) + \"/\" + n.ToString(); "
    "  end Mix; "
    "  public static method Tri<A, B, C>(a: A, b: B, c: C, "
    "                                    f: (A, B, C) -> string): string "
    "    return f(a, b, c); "
    "  end Tri; "
    "  public static method Dflt<T>(x: T, f: (T) -> string, "
    "                               n: int := 3): string "
    "    return f(x) + \"/\" + n.ToString(); "
    "  end Dflt; "
    "  public static method Each<T>(n: int, xs: IEnumerable<T>, "
    "                               f: (T) -> string): string "
    "    var s := \"\"; "
    "    for var e in xs do "
    "      s := s + f(e); "
    "    end for; "
    "    return s + \"/\" + n.ToString(); "
    "  end Each; "
    "  public method Inst<T>(x: T, n: int, f: (T) -> string): string "
    "    return f(x) + \"/\" + n.ToString(); "
    "  end Inst; "
    "end G; "
    "extension string "
    "  public method Tag<T>(x: T, n: int, f: (T) -> string): string "
    "    return this + \":\" + f(x) + \"/\" + n.ToString(); "
    "  end Tag; "
    "end extension; "
    "public class Program ";

std::string program(const std::string& mainBody) {
    return std::string(kCallee) +
           "  public static method Main(): int " + mainBody +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

} // namespace

// ROW 1 — the issue's own repro: the T-typed argument written AFTER `n`, a
// double and then a string T (the lambda written second and last).
// Base: "243/7" / "3923584/7" (values vary). Fixed: "2.5/7" / "hi/7".
BEZEL_TEST(codegen_named_arg_lambda_prepass_10059,
           issue_repro_reordered_named_args_type_the_lambda_at_the_named_t) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Mix(n := 7, x := 2.5, "
        "                            f := lambda(v) => v.ToString())); "
        "    Console.WriteLine(G.Mix(n := 7, f := lambda(v) => v.ToString(), "
        "                            x := \"hi\")); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5/7\nhi/7\n");
}

// ROW 2 — THREE type parameters, every argument reordered; the lambda reads
// the A-typed parameter. Base: ASan SEGV (`p` lowered at the type of the
// argument written first, a string). Fixed: "7".
BEZEL_TEST(codegen_named_arg_lambda_prepass_10059,
           three_type_params_all_reordered) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Tri(c := \"s\", b := 2.5, a := 7L, "
        "                            f := lambda(p, q, r) => p.ToString())); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

// ROW 3 — a DEFAULTED formal no argument binds, the lambda written FIRST.
// §14.5: "omitted optional parameters contribute nothing". Base: ASan SEGV.
// Fixed: "2.5/3".
BEZEL_TEST(codegen_named_arg_lambda_prepass_10059,
           defaulted_formal_omitted_lambda_written_first) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Dflt(f := lambda(v) => v.ToString(), "
        "                             x := 2.5)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5/3\n");
}

// ROW 4 — the pre-pass's SECOND loop (#8393: an `IEnumerable<T>` formal at
// a `Range<X>` argument binds T to X), with the range argument written away
// from its formal's position, in two orders. Base: ASan SEGV for both.
// Fixed: "12/5" twice.
BEZEL_TEST(codegen_named_arg_lambda_prepass_10059,
           range_argument_reordered_binds_t_through_ienumerable) {
    auto r = runAot(program(
        "    Console.WriteLine(G.Each(xs := 1L..<3L, n := 5, "
        "                             f := lambda(v) => v.ToString())); "
        "    Console.WriteLine(G.Each(f := lambda(v) => v.ToString(), n := 5, "
        "                             xs := 1L..<3L)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12/5\n12/5\n");
}

// ROW 5 — an INSTANCE generic method and an EXTENSION generic method, each
// reordered. Base: "243/7" and "k:-1240481784/7" (values vary). Fixed:
// "2.5/7" and "k:2.5/7".
BEZEL_TEST(codegen_named_arg_lambda_prepass_10059,
           instance_and_extension_methods_reordered) {
    auto r = runAot(program(
        "    var g := new G(); "
        "    Console.WriteLine(g.Inst(n := 7, x := 2.5, "
        "                             f := lambda(v) => v.ToString())); "
        "    Console.WriteLine(\"k\".Tag(n := 7, x := 2.5, "
        "                               f := lambda(v) => v.ToString())); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5/7\nk:2.5/7\n");
}

// ROW 6 — a STRING T whose lambda RETURNS its parameter, under the ASan/LSan
// leg, loop-amplified 200×. Base: rejected by the IR verifier ("Function
// return type does not match operand type of return inst!": the lambda was
// lowered `(i32) -> string` and returned the `i32`). Fixed: the lambda takes
// and returns the string; the caller's reference is discharged once per
// iteration, so nothing leaks and nothing is freed twice.
BEZEL_TEST(codegen_named_arg_lambda_prepass_10059,
           string_t_lambda_returns_its_parameter_asan_leg_no_leak) {
    auto r = runAotChecked(program(
        "    var s: string := \"hi\"; "
        "    var i: int := 0; "
        "    var acc: int := 0; "
        "    while i < 200 do "
        "      var line: string := G.Mix(n := 7, f := lambda(v) => v, "
        "                                x := s); "
        "      acc := acc + line.Length; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc.ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations of the 4-character text "hi/7".
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
}
