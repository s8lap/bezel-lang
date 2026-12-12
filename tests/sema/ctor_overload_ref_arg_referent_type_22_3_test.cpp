// fix #10662 (§22.3 *Exact referent type* / §22.6 *The argument's static
// type*, v0.361): an OVERLOADED local class whose constructor candidates
// differ in their `ref` formal's referent type must select the candidate
// §22.3 admits, and the write through the alias must reach the caller's
// location.
//
// THE SPEC, IN THE TWO SENTENCES THAT DECIDE IT.
//
// §22.6 *The argument's static type* (v0.361):
//   "**The argument's static type** is its type at the call: a read of a
//    binding §7.4 has narrowed non-null is of its non-nullable type, as
//    §7.11 reads it (a `ref` or `out` argument names the binding's declared
//    location instead, §22.3), so a narrowed `d: Dog?` is exact at a `Dog`
//    parameter and converts to an `Animal` or a `Dog?` one ..."
// and §22.3 *Exact referent type* (v0.361):
//   "**Exact referent type.** The argument's static type must be exactly the
//    parameter's referent type. Because the parameter aliases the caller's
//    location, no §5.1 implicit conversion is admitted — not even a widening
//    one that an ordinary by-value argument would take at the §22.6
//    applicability check."
// and §22.3 *A bare variable names its declared location* (v0.361):
//   "A `ref` or `out` argument that is a bare local or parameter (`ref a`,
//    `out a`) names that variable's storage, so its static type at the
//    `ref`/`out` position ... is the variable's declared type. No flow
//    narrowing applies to it, neither §7.4's non-null narrowing nor §12.7's
//    type narrowing. ... over `n: int?` narrowed non-null, `ref n` matches
//    `ref x: int?` and not `ref x: int`."
//
// So a `ref m` argument at a location declared `int?` is an `int?` argument —
// the §7.4 narrowing of `m` does NOT apply to it (§22.3) — and a
// `constructor(ref x: int)` candidate is INAPPLICABLE to it (§22.3's exact
// referent type), while `constructor(ref x: int?)` is EXACT at it (§22.6
// stage 5) and is the winner.
//
// PRE-FIX BEHAVIOUR (MEASURED on r30-c1 tip 5ab619548 with
// `build/bezelc`): `ExprTC::checkNewExprArgs` returned EARLY on any
// call-site modifier, so NOTHING was published for codegen and codegen's
// `ctorForArgs` proxy (#4853) picked the FIRST DECLARED candidate in the
// argument's type class. The proxy runs only its relaxed `Proxy` tier for a
// modifier-carrying call (the `Exact`/`NoNarrow` tiers are skipped there),
// and that tier compares TYPE CLASSES, so a nullable primitive and its
// non-nullable form are the same class: the INAPPLICABLE `(ref x: int)`
// candidate won, and the write through the alias was lost.
//
// The program printed `10|4|10|4`; §22.3/§22.6 require `20|-1|20|-1`.
//
// ROWS. One row: the issue's own repro program, which exercises BOTH
// spellings of the location's type — a flow-narrowed `m` (`m := 4` narrows
// it non-null, §7.4) and an INITIALIZER-narrowed `q` (`var q: int? := 4`,
// §7.4's declaration rule) — and, for each, asserts BOTH the constructor
// that ran AND the write-back that reached the caller's location. A fix that
// selected the right constructor but dropped the alias would still print
// `20` and fail the second line of each pair.
//
// The DECLARATION-ORDER twin (the same class with the two candidates
// declared the other way round) and the METHOD twin (`H(ref x: int)` beside
// `H(ref x: int?)`, which already selects correctly) are base-green controls
// and are left to the conformance corpus as `corpus-candidates/`, not as
// gtest rows: a base-green row pins nothing.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's repro, verbatim in shape: an overloaded LOCAL class whose two
// constructors differ only in their `ref` formal's referent type.
constexpr const char* kProgram =
    "module App; import System; "
    "public class E "
    "  public K: int; "
    "  public constructor(ref x: int) K := 10; x := 77; end constructor; "
    "  public constructor(ref x: int?) K := 20; x := null; end constructor; "
    "end E; "
    "public class Program "
    "  public static method Main(): int "
    "    var m: int? := null; "
    "    if Environment.ProcessorCount > 0 then m := 4; end if; "
    "    Console.WriteLine(new E(ref m).K); "
    "    Console.WriteLine(m ?? -1); "
    "    var q: int? := 4; "
    "    Console.WriteLine(new E(ref q).K); "
    "    Console.WriteLine(q ?? -1); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

} // namespace

// §22.3 *Exact referent type* + §22.6 *The argument's static type*
// (v0.361): the `int?` referent candidate is the only APPLICABLE one for a
// `ref` argument at an `int?` location, so it is the one that runs — and the
// `x := null` it performs is visible in the caller's location afterwards.
//
// Pre-fix output: "10\n4\n10\n4\n" (the inapplicable `(ref x: int)`
// candidate ran, and its write-back was lost).
BEZEL_TEST(sema_ctor_overload_ref_arg_referent_type_22_3,
           ref_nullable_location_selects_nullable_referent_ctor_spec_22_3_22_6) {
    auto r = runAot(kProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "20\n-1\n20\n-1\n");
}
