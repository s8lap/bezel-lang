// fix #6348 (§12.9, v0.338): the variance POSITION check composes through
// nested type constructors — it used to read only a bare `T`.
//
// `Resolver::checkVariancePositions` tested each member type through
// `isDirectParamRef`, which fires only for a single-part QualifiedName with no
// generic args. Its own comment recorded the gap: "(Nested positions inside
// function types or generic args are skipped.)" §12.9 makes composition
// normative — "Position is composed across nested type constructors. A type
// parameter inside another generic type inherits position from that wrapper's
// variance … Function types are themselves variant (covariant in return,
// contravariant in parameter) … The compiler enforces position constraints" —
// so every nested occurrence below was silently accepted.
//
// THE FIX (src/sema/TypeResolution_Checks.cpp): `composedParamPosition` walks
// `ast::Type` and composes the position outward — a generic argument through
// the head's OWN variance (its `GenericParamSymbol::variance` for a declared
// type, the nine covariant stdlib built-ins otherwise, Invariant for every
// other built-in head since §12.9 makes classes "always invariant"), a
// function type through its return (covariant) and parameter (contravariant)
// slots, and an inline-array element through an invariant slot. A head the
// pass cannot resolve yields `Unknown` and is skipped rather than guessed, so
// the check stays free of false positives. The base list is composed the same
// way ("The extending interface instantiates the base's variant parameter with
// its own type parameter, holding the deriving interface's variance").
//
// The sound compositions are pinned too: the spec's own `IEvent<out T>` worked
// example (contra-of-contra = co) must KEEP compiling, and so must a covariant
// head reached through a covariant slot.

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

// ACCEPT: the composition is sound (or the parameter is never used), so the
// declaration must compile clean.
void expectAccepted(const std::string& decls) {
    auto r = runAot(program(decls));
    BEZEL_EXPECT_TRUE(r.ran);
}

}  // namespace

// --- the invariant-wrapper family (§12.9: classes are "always invariant") ---

BEZEL_TEST(variance_position_composed_6348, out_t_under_array_in_parameter_rejected) {
    expectRejected("interface I<out T> method Put(xs: Array<T>); end I; ",
                  "composed through a nested type constructor");
}

BEZEL_TEST(variance_position_composed_6348, out_t_under_array_in_return_rejected) {
    expectRejected("interface I<out T> method Get(): Array<T>; end I; ",
                  "composed through a nested type constructor");
}

BEZEL_TEST(variance_position_composed_6348, in_t_under_array_in_return_rejected) {
    expectRejected("interface I<in T> method Make(): Array<T>; end I; ",
                  "composed through a nested type constructor");
}

BEZEL_TEST(variance_position_composed_6348, out_t_under_dictionary_in_parameter_rejected) {
    expectRejected(
        "interface I<out T> method Put(d: Dictionary<T, int>); end I; ",
        "composed through a nested type constructor");
}

// --- function types (§12.9: covariant return, contravariant parameter) -------

BEZEL_TEST(variance_position_composed_6348, out_t_in_function_return_parameter_rejected) {
    // `() -> T` is covariant in T; sitting in a method parameter (an input
    // slot) that composes to CONTRAVARIANT, which `out T` cannot honour.
    expectRejected("interface I<out T> method Register(f: () -> T); end I; ",
                  "composed through a nested type constructor");
}

BEZEL_TEST(variance_position_composed_6348, in_t_in_function_return_parameter_accepted) {
    // The mirror of the row above: contravariant-of-contravariant reads as
    // covariant here, so `in T` is exactly right.
    expectAccepted("interface I<in T> method Register(f: () -> T); end I; ");
}

BEZEL_TEST(variance_position_composed_6348, event_out_t_nested_function_accepted) {
    // §12.9's own worked example, unchanged from the pre-#6348 lit row
    // `sema_variance_position__spec_12_9_event_out_T_nested_function_accepted`:
    // T inside the parameter of `(T) -> ()`, itself a method parameter, is
    // contravariant-of-contravariant = COVARIANT, so `out T` is sound.
    expectAccepted("interface IEvent<out T> method Subscribe(h: (T) -> ()); end IEvent; ");
}

// --- a locally declared head's own marker is read --------------------------

BEZEL_TEST(variance_position_composed_6348, out_t_under_local_covariant_head_accepted) {
    expectAccepted(
        "interface ICo<out T> method Get(): T; end ICo; "
        "interface I<out T> method Get(): ICo<T>; end I; ");
}

BEZEL_TEST(variance_position_composed_6348, out_t_under_local_contravariant_head_rejected) {
    expectRejected(
        "interface ICon<in T> method Put(x: T); end ICon; "
        "interface I<out T> method Get(): ICon<T>; end I; ",
        "composed through a nested type constructor");
}

// --- base lists ("holding the deriving interface's variance") ---------------

BEZEL_TEST(variance_position_composed_6348, in_t_in_covariant_base_list_rejected) {
    expectRejected("interface Bad<in T>: IEnumerable<T> end Bad; ",
                  "whose own parameter variance cannot honour that position");
}

BEZEL_TEST(variance_position_composed_6348, out_t_in_covariant_base_list_accepted) {
    // The stdlib's own shape: IReadOnlyCollection<out T>: IEnumerable<T>.
    expectAccepted(
        "interface IROut<out T>: IEnumerable<T> "
        "  readonly property Count: int; "
        "end IROut; ");
}

// An INVARIANT base is the case #6355 left disputed and #11383 has ruled on.
//
// The old reading deferred it: §12.9 opened the case with "A generic
// interface may extend a generic base whose variance is different from its
// own" and worked it as `IList<T>` — invariant — extending
// `IReadOnlyList<out T>`, and closed with "The inheritance relation only
// fixes the type argument substituted into the base — it does not alter what
// positions T may legally appear in within the derived interface". The
// deferral was a separate position, `Deferred`, the fold's neutral element,
// so that it withheld its own verdict and left every sibling argument's
// intact.
//
// The ruling at #11383 settles it AGAINST the deferral: "An argument in the
// list of extended interfaces is an output position, and the variance of the
// base's parameter composes with it", with the table
//
//   | The interface's own `T` | may be passed where the base's parameter is |
//   |------------------------|--------------------------------------------|
//   | `out`                   | `out`                                     |
//   | `in`                    | `in`                                      |
//   | unmarked                | anything                                  |
//
// So `IOut<out T>: IHold<T>` over an invariant `IHold` is a compile error —
// the soundness reason being that an `IOut<Animal>` IS an `IHold<Animal>`,
// because it extends it, so whoever holds the first can use the second
// exactly as if a member had returned it.
//
// These two rows pin that verdict. They were ACCEPTED before the ruling.
BEZEL_TEST(variance_position_composed_6348, base_invariant_head_rejected_spec_12_9) {
    expectRejected(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface D<out T>: IInv<T> end D; ",
        "whose own parameter variance cannot honour that position");
}

BEZEL_TEST(variance_position_composed_6348,
           base_invariant_head_contravariant_rejected_spec_12_9) {
    expectRejected(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface D<in T>: IInv<T> end D; ",
        "whose own parameter variance cannot honour that position");
}

// The deferral's BLAST RADIUS (fix #6355). The two rows above pin the deferral
// itself; these pin that it defers ONE argument and not the whole base-list
// head.
//
// `invariantOrDefer` returned `Unknown` for an invariant base-list head, and
// `Unknown` is a POISON in `mergeVariancePos`: one such argument turned every
// SIBLING argument of the same head into an unchecked `Unknown`, and
// `composedVarianceViolation` reads `Unknown` as "no violation". So a genuine
// §12.9 violation on one argument was accepted whenever an unrelated invariant
// argument sat beside it — the verdict stopped depending on the positions at
// all. It is now `Deferred`, the fold's NEUTRAL element: it withholds its own
// verdict and leaves every sibling's intact.
//
// Each row below is a genuine violation on `K<T>` ALONE — contravariant-in
// under an `out` marker — which the pre-fix compiler accepted only because of
// the invariant sibling named in it. `P4` declares BOTH parameters `out`, so
// `K<T>` in either slot is contravariant-in and `IInv<T>`/`Array<T>` in either
// slot is the deferred one; the two are deliberately interchangeable in the
// argument order, because the pre-fix fold was order-dependent.
BEZEL_TEST(variance_position_composed_6348,
           base_deferred_arg_does_not_mask_invariant_sibling_spec_12_9) {
    expectRejected(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface K<in T> method Put2(x: T); end K; "
        "interface P4<out A, out B> method GetB(): B; end P4; "
        "interface D<out T>: P4<IInv<T>, K<T>> end D; ",
        "whose own parameter variance cannot honour that position");
}

// The same shape with the arguments SWAPPED, so a fix that only handled one
// position — or that made the fold order-dependent — cannot pass.
BEZEL_TEST(variance_position_composed_6348,
           base_deferred_arg_does_not_mask_invariant_sibling_swapped_spec_12_9) {
    expectRejected(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface K<in T> method Put2(x: T); end K; "
        "interface P4<out A, out B> method GetB(): B; end P4; "
        "interface D<out T>: P4<K<T>, IInv<T>> end D; ",
        "whose own parameter variance cannot honour that position");
}

// The invariant sibling need not be a declared interface: `Array` is a class,
// and §12.9 makes every class "always invariant", so it reached the deferral
// by the same arm. `P4<Array<T>, K<T>>` was accepted for the same reason.
BEZEL_TEST(variance_position_composed_6348,
           base_deferred_arg_does_not_mask_invariant_class_sibling_spec_12_9) {
    expectRejected(
        "interface K<in T> method Put2(x: T); end K; "
        "interface P4<out A, out B> method GetB(): B; end P4; "
        "interface D<out T>: P4<Array<T>, K<T>> end D; ",
        "whose own parameter variance cannot honour that position");
}

// The MEMBER twin of the first row, and the control for the whole diagnosis: it
// was already rejected before the fix, because `invariantOrDefer` returns
// `Invariant` at a member site. Same base list, same heads, same positions —
// only the SITE differs. A base list whose verdict differed from its member
// twin's was the whole tell.
//
// Its diagnostic is the member-slot one ("appears in an input (parameter)
// position ... in method `Get`"), not the base-list wording the rows above
// pin, so the needle differs too. Pinned on the phrase that says the position
// was read and found wrong, which is what makes it a control rather than a
// bare "it was rejected".
BEZEL_TEST(variance_position_composed_6348,
           base_deferred_arg_member_twin_rejected_spec_12_9) {
    expectRejected(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface K<in T> method Put2(x: T); end K; "
        "interface P4<out A, out B> method GetB(): B; end P4; "
        "interface D<out T> method Get(): P4<IInv<T>, K<T>>; end D; ",
        "appears in an input (parameter) position");
}

// The deferral is GONE (fix #11383, ruling at #11383), so the disputed
// argument now contributes its OWN verdict — and `IInv<T>` is invariant, so it
// contributes an INVARIANT one. The fold is no longer a fold of one
// undisputed argument: `IInv<T>` alone rejects the declaration, and the sound
// sibling `C<T>` beside it does not rescue it.
//
// The row was ACCEPTED before the ruling (the deferral withheld `IInv<T>`'s
// verdict and `C<T>` governed alone). The verdict it pins now is the same one
// the row below it — `P4<IInv<T>, K<T>>` — already pinned, for the same
// reason: an invariant base cannot honour the position.
BEZEL_TEST(variance_position_composed_6348,
           base_deferred_arg_does_not_mask_sound_sibling_spec_12_9) {
    expectRejected(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface C<out T> method Get(): T; end C; "
        "interface P4<out A, out B> method GetB(): B; end P4; "
        "interface D<out T>: P4<IInv<T>, C<T>> end D; ",
        "whose own parameter variance cannot honour that position");
}

// Two sound siblings: the deferral withholds one and `C2<T>` governs, exactly
// as above. Verdict unchanged from before the fix, pinned so a future edit that
// made `Deferred` poison the other way would show up here too.
BEZEL_TEST(variance_position_composed_6348,
           base_deferred_arg_two_sound_siblings_accepted_spec_12_9) {
    expectAccepted(
        "interface IInv<T> method Put(x: T); end IInv; "
        "interface C<out T> method Get(): T; end C; "
        "interface C2<out T> method Get2(): T; end C2; "
        "interface P4<out A, out B> method GetB(): B; end P4; "
        "interface D<out T>: P4<C<T>, C2<T>> end D; ");
}

// --- the direct, non-composed positions are unchanged (no false positives) --

BEZEL_TEST(variance_position_composed_6348, direct_out_return_still_accepted) {
    expectAccepted("interface I<out T> method Get(): T; end I; ");
}

BEZEL_TEST(variance_position_composed_6348, direct_in_parameter_still_accepted) {
    expectAccepted("interface I<in T> method Put(x: T); end I; ");
}