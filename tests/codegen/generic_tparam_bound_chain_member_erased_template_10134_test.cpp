// Regression test for issue #10134 (§14.2 / §11.8 / §22.6, v0.361).
//
// The follow-on to #10103.  §14.2 admits a bound that names ANOTHER TYPE
// PARAMETER ("another type parameter — of the same declaration, or of the
// enclosing type"), and it is that parameter's own constraints that put its
// members on `T`'s surface.  So `where T: U` with `U: IShapeN` is a bound
// CHAIN, and `v.Area()` through a `T`-typed receiver is a call of
// `IShapeN.Area`.
//
// THE DEFECT.  Every generic declaration is also emitted once UNSPECIALISED
// (the erased template), with its type parameters erased to the `int` (i32)
// placeholder.  #10103 taught that template to lower a member call through a
// DIRECT interface bound to a placeholder value of the member's declared
// result; its predicate read only the receiver parameter's OWN interface
// bounds, so a chain still reached issue #484's non-pointer-receiver guard in
// `emitMethodCall`, the call did not lower, and at a CALL-ARGUMENT position
// the compile STOPPED on
//
//     internal: lowerExpr returned null for call argument in
//     buildOrderedArgs — #1386
//
// — an internal ERROR refusing a legal program (Appendix C).  At an
// interpolation-hole position the same failure degraded to the #5032
// warning; `runAot` cannot see a warning on a successful compile, so that
// half is pinned by the lit rows
// tests/lit/generic_tparam_bound_chain_member_no_degrade_10134.bzl and
// tests/lit/interp_t_member_dead_template_body_warns_5032.bzl.
//
// THE FIX walks the bound chain (any depth, each parameter once) and checks
// every interface bound met along it exactly as #10103 checks a direct one.
// The placeholder stays unobservable: a USER interface admits no primitive,
// so the chain's template has no reachable substitution; the SPECIALISED
// body runs and computes the real value, which every row asserts on stdout.
//
// Every row is RED on r30-c1 (the compile stops on the #1386 error).

#include <string>

#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT harness
#include "support/aot_result_asserts.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro, verbatim: an enclosing-type parameter `U: IShapeN` and a
// method parameter `T: U`, the bound call at a call-argument position.
const char* kIssueRepro =
    "module M;\n"
    "public interface IShapeN\n"
    "  method Area(): int;\n"
    "end IShapeN;\n"
    "public class SqN: IShapeN\n"
    "  public constructor() end constructor;\n"
    "  public method Area(): int return 7; end Area;\n"
    "end SqN;\n"
    "public static class GN<U> where U: IShapeN\n"
    "  public static method Take(n: int): int\n"
    "    return n;\n"
    "  end Take;\n"
    "  public static method Interp<T>(v: T): int where T: U\n"
    "    return Take(v.Area());\n"
    "  end Interp;\n"
    "end GN;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(GN<SqN>.Interp(new SqN()));\n"
    "  end Main;\n"
    "end Program;\n";

// A THREE-LEVEL chain (`T: V`, `V: U`, `U: IShapeN`), the method-level links
// naming each other and the last link the enclosing type's parameter, with
// the member declared by an ANCESTOR of the interface the chain ends in
// (§14.2: the bound's surface includes its ancestors' members), plus the
// interpolation-hole sibling in the same body.
const char* kThreeLevelChain =
    "module M;\n"
    "public interface IArea\n"
    "  method Area(): int;\n"
    "end IArea;\n"
    "public interface IShapeN: IArea\n"
    "  method Sides(): int;\n"
    "end IShapeN;\n"
    "public class SqN: IShapeN\n"
    "  public constructor() end constructor;\n"
    "  public method Area(): int return 7; end Area;\n"
    "  public method Sides(): int return 4; end Sides;\n"
    "end SqN;\n"
    "public static class GN<U> where U: IShapeN\n"
    "  public static method Take(n: int): int\n"
    "    return n * 10;\n"
    "  end Take;\n"
    "  public static method Chain<V, T>(v: T): string where V: U where T: V\n"
    "    return $\"{v.Area()}:{Take(v.Area()) + Take(v.Sides())}\";\n"
    "  end Chain;\n"
    "end GN;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(GN<SqN>.Chain<SqN, SqN>(new SqN()));\n"
    "  end Main;\n"
    "end Program;\n";

std::string out(const JitResult& r) {
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

}  // namespace

BEZEL_TEST(generic_tparam_bound_chain_member_erased_template_10134,
           issue_repro_compiles_and_prints_the_specialised_value) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "7\n");
}

BEZEL_TEST(generic_tparam_bound_chain_member_erased_template_10134,
           three_level_chain_to_an_ancestor_member_is_leak_free) {
    JitResult r = runAotChecked(kThreeLevelChain);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "7:110\n");
}
