// Sema — §14.5 / §26.5 / #10074: an un-annotated LAMBDA argument to a generic
// EXTENSION method is typed by §14.5 phase 2.
//
// THE RULE. §14.5 (v0.361), *Scope*: "Extension-block-level parameters are
// inferred from the receiver first (§26.5 step 2); the resulting substitution
// is in force while the method-level parameters are inferred". Phase 1 binds
// the method's own parameters from the self-determined arguments; phase 2
// then types each lambda literal at the substituted function type and binds
// the still-free parameters from its return.
//
// THE DEFECT (#10074, MEASURED on the base r30-c1). The call-argument visitor
// in `ExprTC` (src/sema/ExprTypecheck_Exprs.cpp) stood phase 2 down for every
// extension-method callee, so `"k".Ext(3, lambda(v) => v + 1)` over
// `Ext<T, R>(x: T, f: (T) -> R): R` left `v` untyped and was rejected,
// "cannot infer the type argument `R`", while the static-method twin
// compiled. The extension block's own parameters (from the receiver) were
// never substituted into the function type either.
//
// The annotated lambda, the explicit list and the static twin are green on
// the base and travel as conformance-corpus candidates.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

std::string program(const std::string& ext, const std::string& mainBody) {
    return "module M; import System; import System.Collections.Generic; " +
           ext + " public class Program "
           "  public static method Main(): int " + mainBody +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

const char* kStringExt =
    "extension string "
    "  public method Ext<T, R>(x: T, f: (T) -> R): R "
    "    return f(x); "
    "  end Ext; "
    "  public method Tri<A, B, C>(a: A, b: B, c: C, "
    "                             f: (A, B, C) -> string): string "
    "    return f(a, b, c); "
    "  end Tri; "
    "end extension; ";

}  // namespace

// ROW 1 — the issue's repro: the receiver is not an argument, T binds from
// `3`, the lambda is typed at `(int)`, R binds from its return. Base:
// rejected, "cannot infer the type argument `R`". Fixed: "4" and "2".
BEZEL_TEST(sema_extension_method_untyped_lambda_inference_10074,
           issue_repro_string_receiver) {
    auto r = runAot(program(kStringExt,
        "    Console.WriteLine(\"k\".Ext(3, lambda(v) => v + 1).ToString()); "
        "    Console.WriteLine(\"k\".Ext(\"hi\", lambda(v) => v.Length)"
        "                      .ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n2\n");
}

// ROW 2 — named and reordered arguments (§22.5): the lambda written first,
// and a three-parameter method with the arguments reversed. Base: rejected.
// Fixed: "4" and "72.5s".
BEZEL_TEST(sema_extension_method_untyped_lambda_inference_10074,
           named_and_reordered_arguments) {
    auto r = runAot(program(kStringExt,
        "    Console.WriteLine(\"k\".Ext(f := lambda(v) => v + 1, x := 3)"
        "                      .ToString()); "
        "    Console.WriteLine(\"k\".Tri(f := lambda(p, q, r) => "
        "        p.ToString() + q.ToString() + r, "
        "        c := \"s\", b := 2.5, a := 7L)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n72.5s\n");
}

// ROW 3 — an extension on a GENERIC extended type: the block parameter `E`
// comes from the receiver (`Array<int>` -> E = int) and the lambda's parameter
// depends on it. Base: rejected ("cannot infer R"). Fixed: "6" and "6" and "3".
BEZEL_TEST(sema_extension_method_untyped_lambda_inference_10074,
           generic_extended_type_block_parameter_from_receiver) {
    auto r = runAot(program(
        "extension Array<E> "
        "  public method Fold<R>(seed: R, f: (R, E) -> R): R "
        "    var acc := seed; "
        "    for var e in this do acc := f(acc, e); end; "
        "    return acc; "
        "  end Fold; "
        "  public method Two<U, R>(u: U, f: (E, U) -> R): R "
        "    return f(this[0], u); "
        "  end Two; "
        "end extension; ",
        "    var xs: Array<int> := [1, 2, 3]; "
        "    Console.WriteLine(xs.Fold(0, lambda(a, e) => a + e).ToString()); "
        "    Console.WriteLine(xs.Two(10, lambda(e, u) => e + u).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n11\n");
}
