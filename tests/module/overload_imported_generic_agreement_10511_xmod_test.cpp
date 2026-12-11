// Module — #10511 / §14.5 *Agreement*, §22.6 stage 3 (v0.361): an IMPORTED
// generic overload candidate whose type parameter the arguments bind to two
// DIFFERENT types is inapplicable, and when no other candidate applies the
// call is an ERROR — across a module boundary exactly as in one module.
//
// THE RULE. §14.5 (v0.361), *Agreement*: "All bindings a type parameter
// receives — across arguments, lambda returns, and the target — must be the
// same type. Two different bindings are an inference failure". §14.5,
// *Interaction with overloading*: "a candidate whose inference fails is
// inapplicable and drops out (the call then resolves among the remaining
// candidates as usual)". §22.6 stage 3: "when none of the candidates applies,
// the call is an error".
//
// THE SHAPE. The library declares two candidates
//
//     public static method F<T>(xs: Array<T>, p: Array<T>): int
//     public static method F(xs: Array<string>, p: int): int
//
// and the importer calls `Q.F(xs, s)` with `xs: Array<Animal>`. `T` is bound
// to `Animal` by `xs` and to the element type of `s` by `s`; when the two
// differ the generic candidate's inference fails, the non-generic one does not
// apply (§12.9: `Array` is invariant in its element), and the call is an
// error. In ONE module the call is rejected with the §14.1 / #896
// inference-failure report (MEASURED on `r30-c1`).
//
// THE DEFECT (MEASURED on the base `r30-c1`, and on the #10511 fix-forward
// 054a707bd in the review rev-m55-ff1). An argument whose own type is a
// generic instantiation leaves the overload grid UNDECIDABLE, so nothing
// judged the generic candidate's bindings before it was selected. `typeCall`
// binds an IMPORTED generic through `unifyReturnAgainstTarget`, which abandons
// a disagreeing substitution SILENTLY — so with the generic candidate declared
// FIRST the base compiled the call and printed `2`. 054a707bd made the
// applicability ladder DECLINE a row that still names a free `T`, which left
// the generic candidate standing in the OTHER declaration order too.
//
// THE FIX. `resolveMethodOverload`'s undecidable arm judges §14.5 agreement
// for every generic candidate, on its declared formals read through the
// both-sources accessors, and reports the #896 inference failure for an
// imported candidate (a local one is reported by `typeCall`).
//
// Rows 1 and 2 are RED on the base (both compiled and printed `2`). Row 3 is
// RED on the base too, but only on its CAUSE: the base rejected it for another
// reason (§5.1, argument 1 against the non-generic candidate), not as the
// §14.5 inference failure it is. It is also RED under the plausible wrong fix
// 054a707bd (the free-name decline without the agreement check), on which it
// compiled and printed `2`. A corpus case cannot express it, because the
// corpus runner compiles one module.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAotModules;

namespace {

const char* kGeneric =
    "  public static method F<T>(xs: Array<T>, p: Array<T>): int "
    "    return 2; "
    "  end F; ";
const char* kNonGeneric =
    "  public static method F(xs: Array<string>, p: int): int "
    "    return 1; "
    "  end F; ";

// The library, with the generic candidate declared first or second.
std::string libSource(bool genericFirst) {
    return std::string("module L10511; "
                       "public class Animal "
                       "  public Name: string := \"a\"; "
                       "end Animal; "
                       "public class Dog: Animal "
                       "end Dog; "
                       "public static class Q ") +
           (genericFirst ? kGeneric : kNonGeneric) +
           (genericFirst ? kNonGeneric : kGeneric) + "end Q; ";
}

JitResult runMain(bool genericFirst, const std::string& mainBody) {
    const std::string mainSrc =
        "module M10511; "
        "import System; "
        "import L10511; "
        "public class Program "
        "  public static method Main(): int "
        "    var xs: Array<Animal> := [new Animal()]; " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"L10511", libSource(genericFirst)},
                          ModuleSource{"M10511", mainSrc}},
                         "M10511");
}

void rejectedByDisagreeingInference(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "inconsistent type-argument inference: type parameter `T`"));
}

}  // namespace

// ROW 1 — `T` bound to `Animal` and to `string`, the generic candidate
// declared FIRST. Base: compiled, printed `2`.
BEZEL_TEST(module_overload_imported_generic_agreement_10511,
           array_formals_bound_to_two_element_types_spec_14_5) {
    JitResult r = runMain(
        true,
        "    var s: Array<string> := [\"a\", \"b\", \"c\"]; "
        "    Console.WriteLine(Q.F(xs, s)); ");
    rejectedByDisagreeingInference(r);
}

// ROW 2 — `T` bound to `Animal` and to its subclass `Dog`: §14.5 "The compiler
// computes no common supertype and no widened join — ... `Pick(dog, animal)`
// is an error, not ... `Animal`". Base: compiled, printed `2`.
BEZEL_TEST(module_overload_imported_generic_agreement_10511,
           no_join_to_a_common_supertype_spec_14_5) {
    JitResult r = runMain(
        true,
        "    var ds: Array<Dog> := [new Dog()]; "
        "    Console.WriteLine(Q.F(xs, ds)); ");
    rejectedByDisagreeingInference(r);
}

// ROW 3 — row 1 with the generic candidate declared SECOND (the review
// rev-m55-ff1's own program). Base: rejected, but as §5.1 on argument 1, not
// as the §14.5 inference failure.
// RED under 054a707bd (compiled, printed `2`); a fix that judged agreement for
// a LOCAL candidate only, or only in one declaration order, fails it.
BEZEL_TEST(module_overload_imported_generic_agreement_10511,
           control_generic_declared_second_spec_14_5) {
    JitResult r = runMain(
        false,
        "    var s: Array<string> := [\"a\", \"b\", \"c\"]; "
        "    Console.WriteLine(Q.F(xs, s)); ");
    rejectedByDisagreeingInference(r);
}
