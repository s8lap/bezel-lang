// fix #9981 (§14.2, v0.366): a type parameter whose `where T: U` bound reaches a
// parameter constrained by `value` satisfies `where T: value` at a call.
//
// §14.2 *Type-parameter bounds*: "a substitution S for `T` satisfies `where T:
// U` exactly when S is non-nullable and is a subtype of the substitution for
// `U` — identical to it, a class derived from a class substitution (§12), or a
// type conforming to an interface substitution ... and by these three relations
// only". A value type is neither a class nor an interface, so under
// `where U: value` only identity is left, and `T` is a value type too.
//
// Both rows are red on the base: "type argument T does not satisfy the
// constraint where T: value (§14.2)". The refusals (a plain bound, the reverse
// direction, a nullable argument, an extension block that swaps the names) are
// green there and are conformance-corpus candidates.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

void expectPrintsA(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        std::cout << d.message << '\n';
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "a\n");
}

}  // namespace

// The issue's literal repro.
BEZEL_TEST(type_param_value_chain_9981,
           a_bound_that_is_a_value_parameter_guarantees_value_spec_14_2) {
    expectPrintsA(
        runAot("module M;\n"
               "public record P(Name: string, Age: int);\n"
               "public class G\n"
               "  public static method Id<T>(x: T): T where T: value => x;\n"
               "  public static method Fwd<U, T>(x: T): T where T: U where U: "
               "value => G.Id<T>(x);\n"
               "end G;\n"
               "public class Program\n"
               "  public static method Main()\n"
               "    var p := G.Fwd<P, P>(new P(\"a\", 1));\n"
               "    Console.WriteLine(p.Name);\n"
               "  end Main;\n"
               "end Program;\n"));
}

// Two links, the first of them to a parameter of the enclosing type.
BEZEL_TEST(type_param_value_chain_9981,
           a_chain_through_the_enclosing_type_guarantees_value_spec_14_2) {
    expectPrintsA(
        runAot("module M;\n"
               "public record P(Name: string, Age: int);\n"
               "public class G\n"
               "  public static method Id<T>(x: T): T where T: value => x;\n"
               "end G;\n"
               "public class H<V> where V: value\n"
               "  public method Fwd<U, T>(x: T): T where T: U where U: V => "
               "G.Id<T>(x);\n"
               "end H;\n"
               "public class Program\n"
               "  public static method Main()\n"
               "    using var h := new H<P>();\n"
               "    var p := h.Fwd<P, P>(new P(\"a\", 1));\n"
               "    Console.WriteLine(p.Name);\n"
               "  end Main;\n"
               "end Program;\n"));
}
