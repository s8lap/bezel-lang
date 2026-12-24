// fix #11383 (§12.9, v0.377, ruling at #11383): the BASE LIST participates in
// the position check with no deferral, and a constraint of a METHOD's own type
// parameter is an INPUT position.
//
// §12.9's rule is one rule for every position: "`out` requires T to appear
// only in output positions (return types, read-only property types, `out`
// parameters) … Position is composed across nested type constructors."
//
// The ruling at #11383 settles the two places where the compiler did not
// apply it:
//
//   1. "An argument in the list of extended interfaces is an output position,
//      and the variance of the base's parameter composes with it", with the
//      table
//
//        | The interface's own `T` | may be passed where the base's parameter is |
//        |------------------------|--------------------------------------------|
//        | `out`                   | `out`                                     |
//        | `in`                    | `in`                                      |
//        | unmarked                | anything                                  |
//
//      so `interface IOut<out T>: IHold<T>` over an invariant `IHold` is a
//      compile error. The soundness reason is the ruling's: an `IOut<Animal>`
//      IS an `IHold<Animal>`, because it extends it, so whoever holds the
//      first can use the second exactly as if a member had returned it.
//
//   2. "A constraint of a method's own type parameter is an input position, so
//      a `T` marked `out` may not appear there. The list of output positions
//      in §12.9 never had it."
//
//      The hole: over `class K: ITake<Dog>` with
//      `interface ITake<out T> method Take<U>(x: U): int where U: T;`, an
//      `ITake<Animal>` lets the caller pick `U` as `Animal`, and `K.Take`
//      receives an `Animal` where its body has a `Dog`.
//
// The three rows below are RED on the base: the base compiled all of them.
//
// The base-list half of the ruling is pinned by the rows that FLIPPED in
// `variance_position_composed_6348_test.cpp` and
// `variance_imported_head_6351_test.cpp`; this file adds the shapes those do
// not spell — the constraint form, the three-level chain, and the two sound
// compositions that a fix which rejected every base list would break.
//
// Two shapes are NOT rows here, because a row that is green on the base pins
// nothing: the table's third row (an unmarked parameter may be passed
// anywhere) and the `where`-clause twin for an `in T` are in the corpus
// candidates under
// `/var/tmp/bezel-scratch/r49-m81-11383/probes/corpus-candidates/`
// (`probe_11383_v_base_unmarked_any.bzl`,
// `probe_11383_v_where_constraint_in.bzl`). The `in T` twin IS a row here —
// it is CONTROL 2 below — because the constraint form is what the ruling
// names, and a twin of a named shape earns its place.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains, failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A trivial entry point so `runAot` reaches type checking; the programs under
// test are rejected at the interface declaration, long before codegen.
constexpr const char* kMain =
    "class Program "
    "  public static method Main() Console.WriteLine(\"x\"); end Main; "
    "end Program; ";

std::string program(const std::string& decls) {
    return "module M; import System; " + decls + kMain;
}

// REJECT: the declared marker cannot be honoured at the composed position.
void expectRejected(const std::string& decls, const char* snippet) {
    auto r = runAot(program(decls));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, snippet));
}

// ACCEPT: the composition is sound, so the declaration must compile clean.
void expectAccepted(const std::string& decls) {
    auto r = runAot(program(decls));
    BEZEL_EXPECT_TRUE(r.ran);
}

}  // namespace

// --- the second form of the hole: a METHOD's own type-parameter constraint --

BEZEL_TEST(variance_base_list_position_11383,
           where_constraint_of_method_type_param_rejected) {
    // The ruling's own example. `where U: T` binds the METHOD's type
    // parameter `U` by the interface's `T`, and the caller picks `U` — so `T`
    // is read as an INPUT there, which `out T` cannot honour.
    expectRejected(
        "public interface ITake<out T> "
        "  method Take<U>(x: U): int where U: T; "
        "end ITake; ",
        "appears in an input (constraint) position");
}

BEZEL_TEST(variance_base_list_position_11383,
           where_constraint_under_nested_head_rejected) {
    // The same shape through a nested type constructor: the constraint's
    // right-hand side is `IHolder<T>`, and `IHolder` is invariant, so no
    // marker survives it.
    expectRejected(
        "public interface IHolder<X> method Put(x: X): int; end IHolder; "
        "public interface ITake<out T> "
        "  method Take<U>(x: U): int where U: IHolder<T>; "
        "end ITake; ",
        "appears in an input (constraint) position");
}

// --- the base list, three levels deep --------------------------------------

BEZEL_TEST(variance_base_list_position_11383,
           base_invariant_head_through_three_levels_rejected) {
    // `Mid<T>` is unmarked, so the position is read at the `D` level: the
    // base's parameter (`Mid`'s own, unmarked) cannot honour `out`.
    expectRejected(
        "public interface IInv<T> method Put(x: T): int; end IInv; "
        "public interface Mid<T>: IInv<T> end Mid; "
        "public interface D<out T>: Mid<T> end D; ",
        "whose own parameter variance cannot honour that position");
}

// --- the two sound compositions a blanket rejection would break ------------
//
// CONTROL 1 of 2. `in` may be passed where the base's parameter is `in`, and
// nothing else — so this shape is the table's own row and must keep
// compiling. A fix that rejected every base list would fail this row; a fix
// that rejected only the mismatched MARKERS would pass it.
BEZEL_TEST(variance_base_list_position_11383,
           base_contravariant_head_under_in_base_accepted) {
    expectAccepted(
        "public interface ICon<in T> method Put(x: T): int; end ICon; "
        "public interface D<in T>: ICon<T> end D; ");
}

// CONTROL 2 of 2. A constraint of a METHOD's own type parameter is an INPUT
// position, so an `in T` may appear there — the twin of the rejected row
// above. A fix that read every constraint as an output position would fail
// this row.
BEZEL_TEST(variance_base_list_position_11383,
           where_constraint_of_method_type_param_in_t_accepted) {
    expectAccepted(
        "public interface ITake<in T> "
        "  method Take<U>(x: U): int where U: T; "
        "end ITake; ");
}
