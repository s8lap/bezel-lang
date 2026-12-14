// Spec-derived regression test for issue #10700 — a BARE property store of a
// class-typed borrow (`Prop := d`, `d` an owned scope-bound local) was
// ADMITTED while the QUALIFIED form of the very same store (`this.Prop := d`)
// was REJECTED.
//
// §28.3 *Property stores of a borrow-carrying value* (v0.361) states the rule:
//
//   "An assignment to an instance property of a class or interface
//    (`obj.P := e`, or a bare `P := e` naming the property) whose setter is
//    not declared `set(owned)`, of a value whose type can carry a borrow (a
//    class or interface type that is not runtime-managed (§28.9), or a
//    borrow-bearing record, choice or inline array (§3.6)), is judged at the
//    site as a store of that value into a non-`owned` field of the receiver,
//    whatever form the property is declared in — by the field-store bullet
//    above, §9.7's instance-field bullet and §28.6's fresh-store rule — and
//    is admitted exactly where that store would be: a borrow of a scope-bound
//    local or of an `owned` parameter, and a freshly-produced owned value, are
//    rejected at the assignment; a class- or interface-typed borrow that the
//    field-store bullet admits (one sourced at a plain parameter or at the
//    receiver, among others) is admitted under that bullet's residual; and a
//    borrow-bearing record, choice or inline-array value is admitted only in
//    the null-source form."
//
// The bullet names BOTH spellings. `MethodOwnership::checkBorrowStoreEscape`
// classified the destination into
// `enum class Dest { None, Field, OutParam, OuterLocal }` and had no arm for
// a bare `sema::PropertySymbol`, so the bare form classified as `Dest::None`
// and the rule returned without judging it.
//
// THE CONSEQUENCE. The property outlives the method's scope, and the borrowed
// scope-bound local is disposed at the method's scope end, so a later read of
// the property reads freed memory — the same use-after-dispose the qualified
// form was already rejected for.
//
// MEASURED on r30-c1 @ 99b29908a (the issue's own repro, the program of the
// first row): the bare form compiled CLEAN (rc=0, no diagnostic) while the
// byte-identical qualified form was rejected with §28.3's borrowed-field
// store message.
//
// THE FIX classifies a bare `PropertySymbol` target as a field store (the
// #1082 precedent for a bare `FieldSymbol`), so the bare spelling reaches
// the very rules the qualified spelling already reached — §28.3's
// borrowed-field-store rule and §9.7's instance-field bullet.
//
// THE BULLET'S OWN EXCLUSIONS, which the fix must not swallow:
//
//   * `set(owned)` — "whose setter is not declared `set(owned)`". A
//     `set(owned)` property is an owned-consuming position (K3.1, §23.3): the
//     store CONSUMES a named owned binding on the right-hand side, so
//     §28.3's field-store judgment (which reads the right-hand side as a
//     borrow that outlives its source) does not reach it. The v0.316 ruling
//     on #5387 says the same: "Indexers and `set(owned)` are untouched."
//   * an INDEXER — "An indexer assignment of such a value is not reached by
//     this bullet: it is a call of the indexer's setter, or a §28.11 slot
//     store."
//   * a STATIC property — §28.3's *Static stores* bullet is a separate rule
//     with its own residual, tracked separately (#5702).
//   * a FUNCTION-typed value — §28.3.8's *Function-typed holders* rule is the
//     one that judges a function value stored at a property (#10681), and the
//     two rules must not BOTH report the same site.
//
// THE MIRRORS (each measured, base and tip):
//
//   the bare property form        base: ADMITTED (the defect)  tip: rejected
//   the qualified property form   base: rejected (§28.3)      tip: UNCHANGED
//   the block-form property       base: ADMITTED (the defect)  tip: rejected
//   the §9.7 borrow-bearing rec.  base: ADMITTED (the defect)  tip: rejected
//   the bare FIELD twin           base: rejected (§28.3)      tip: UNCHANGED
//   a receiver-sourced borrow     base: ADMITTED              tip: ADMITTED
//   a parameter-sourced borrow    base: ADMITTED              tip: ADMITTED
//   a `move`-marked owned value   base: ADMITTED              tip: ADMITTED
//   a freshly-produced owned value base: ADMITTED              tip: ADMITTED
//   a `set(owned)` property       base: ADMITTED              tip: ADMITTED
//   an indexer slot               base: ADMITTED              tip: ADMITTED
//   a capture-bearing closure     base: rejected (§28.3.8)    tip: UNCHANGED
//     at a bare property
//
// The two base-green rows are the suite's boundary controls, and each is red
// under a plausible wrong fix (named in the commit body):
//   `capture_bearing_closure_at_bare_property_keeps_28_3_8_holder_diagnostic`
//     is red under a fix that classifies the bare property WITHOUT the
//     §28.3.8 exclusion (the store is then reported TWICE);
//   `set_owned_property_store_of_owned_local_is_not_a_field_store_28_3` is red
//     under a fix that classifies the bare property WITHOUT the `set(owned)`
//     exclusion.
//
// The corpus-candidates for the admitting twins travel with the lane, under the
// lane's probe directory's `corpus-candidates/`.
//
// per §28.3, §9.7, §28.3.8, §23.3 (v0.361)

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

// §28.3's borrowed-field store rule, as it reads at a property destination.
static const char* kFieldStore =
    "stored into a field would outlive its source";

// The spec's own words for the rule, which the diagnostic cites.
static const char* kFieldStoreRule = "§28.3's borrowed-field store rule";

// §28.3.8's *Function-typed holders* rule — the one that judges a function
// value stored at a property (#10681).
static const char* kFnHolderStore =
    "a capture-bearing function value may not be stored in";

// ===========================================================================
// REJECT — the issue's own repro: the BARE property form, `Prop := d` inside
// the declaring type (§28.3's "a bare `P := e` naming the property").
//
// MEASURED before the fix: compiled clean (rc=0, no diagnostic); the
// byte-identical qualified form `this.Prop := d` was rejected with §28.3's
// borrowed-field store message.
// ===========================================================================
BEZEL_TEST(property_bare_borrow_store_10700,
           bare_property_store_of_scope_bound_local_borrow_rejected_28_3) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  public property Prop: D?; "
        "  public method M(): int "
        "    var d := new D(5); "
        "    Prop := d; "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The diagnostic's TEXT, not merely "it was rejected": the row is green on
    // the base without it.
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "borrow of `d` stored into a field would outlive its source"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`d` is an owned scope-bound local disposed at scope end, and a "
           "field of the target object outlives it"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFieldStoreRule));
}

// ===========================================================================
// REJECT — the OWNED-PARAMETER source of the same store.
//
// §28.3's property bullet names it beside the scope-bound local: "a borrow of
// a scope-bound local or of an `owned` parameter … are rejected at the
// assignment" — an `owned` parameter is scope-bound (the method disposes its
// undischarged value at its own end, §28.3 *Auto-drop (affine)*), so the
// field-store bullet rejects it.
//
// MEASURED before the fix: compiled clean at the bare form; the qualified
// form was rejected with §28.3's owned-parameter wording.
// ===========================================================================
BEZEL_TEST(property_bare_borrow_store_10700,
           bare_property_store_of_owned_parameter_borrow_rejected_28_3) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  public property Prop: D?; "
        "  public method M(p: owned D): int "
        "    Prop := p; "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(new D(5)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "borrow of `p` stored into a field would outlive its source"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`p` is an `owned` parameter, whose value THIS method disposes at "
           "its end"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFieldStoreRule));
}

// ===========================================================================
// REJECT — the BLOCK-FORM property (§23.3), which the bullet reaches
// "whatever form the property is declared in".
//
// §28.3's property bullet judges the store "whatever form the property is
// declared in", and the v0.316 ruling on #5387 says so too ("whatever the
// accessor form … Declined: reading by the resolved accessor form"). A
// block-form setter's `value` parameter is a plain parameter of the setter's
// body, but the VERDICT is read at the assignment, not at the accessor.
//
// MEASURED before the fix: compiled clean at the bare form; the qualified
// form was rejected with §28.3's borrowed-field store message.
// ===========================================================================
BEZEL_TEST(property_bare_borrow_store_10700,
           bare_block_form_property_store_of_scope_bound_local_borrow_rejected_28_3) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  public property Prop: D? "
        "    get => _v; "
        "    set => do "
        "      _v := value; "
        "    end; "
        "  end Prop; "
        "  private _v: D?; "
        "  public method M(): int "
        "    var d := new D(5); "
        "    Prop := d; "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "borrow of `d` stored into a field would outlive its source"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFieldStoreRule));
}

// ===========================================================================
// REJECT — a BORROW-BEARING RECORD at a bare property: §9.7's instance-field
// bullet, which §28.3's property bullet names as one of the three rules that
// judge a property store ("by the field-store bullet above, §9.7's
// instance-field bullet and §28.6's fresh-store rule").
//
// §9.7: "a borrow-bearing record value may not be stored in an INSTANCE FIELD
// of a class at all — unconditionally" (a record-carried borrow is consumed
// through access paths with no per-access disposed-flag check).
//
// MEASURED before the fix: compiled clean at the bare form; the qualified
// form was rejected with §9.7's message.
// ===========================================================================
BEZEL_TEST(property_bare_borrow_store_10700,
           bare_property_store_of_borrow_bearing_record_rejected_9_7) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public record BR(d: D); "
        "public class H "
        "  public property Prop: BR?; "
        "  public method M(): int "
        "    var d := new D(5); "
        "    Prop := new BR(d); "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "a borrow-bearing record may not be stored in an instance field of a class"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§9.7"));
}

// ===========================================================================
// BOUNDARY CONTROL 1 — a CAPTURE-BEARING CLOSURE stored in a bare property
// keeps §28.3.8's holder diagnostic, and §28.3's field-store rule does NOT
// take the site over.
//
// §28.3.8's *Function-typed holders* rule is the one that judges a function
// value stored at a property ("a property or indexer slot assigned a function
// value, whatever its declared type"), and the two rules must not BOTH report
// the same site. The row asserts both halves: the holder diagnostic is there
// (once), and §28.3's field-store diagnostic is absent.
//
// It is red under a fix that classifies the bare property WITHOUT the
// §28.3.8 exclusion — the store is then reported TWICE (the holder rule's
// message and §28.3's field-store message).
//
// MEASURED before the fix: rejected with §28.3.8's message, once (the shape
// is unchanged by the fix).
// ===========================================================================
BEZEL_TEST(property_bare_borrow_store_10700,
           capture_bearing_closure_at_bare_property_keeps_28_3_8_holder_diagnostic) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  public property Prop: (() -> int)?; "
        "  public method M(): int "
        "    var d := new D(5); "
        "    Prop := lambda() => d.Val(); "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // §28.3.8's own diagnostic, naming the property and the capture.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFnHolderStore));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "may not be stored in the property `Prop`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "§28.3.8 *Function-typed holders*"));
    // Exactly ONE report for this store, and it is §28.3.8's.
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(r, kFnHolderStore) == 1);
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(r, kFieldStore) == 0);
}

// ===========================================================================
// BOUNDARY CONTROL 2 — a store into a `set(owned)` PROPERTY is an
// owned-consuming position (K3.1, §23.3), NOT a non-`owned` field store, so
// §28.3's borrowed-field store rule does not reach it.
//
// §28.3's property bullet applies to a property "whose setter is not declared
// `set(owned)`"; the v0.316 ruling on #5387 says the same ("Indexers and
// `set(owned)` are untouched"). The store CONSUMES the named owned binding on
// the right-hand side — §23.3: "Assignment through a `set(owned)` property or
// indexer is a marker-free owned-consuming position — the declared slot
// announces the consume: a named owned binding on the right-hand side is
// consumed with no call-site transfer marker".
//
// The row asserts the ACCEPTANCE ON THE OUTPUT (the program compiles, runs
// and prints), so it is not vacuous on a program that failed to compile.
//
// It is red under a fix that classifies the bare property WITHOUT the
// `set(owned)` exclusion — the store is then rejected by §28.3's
// borrowed-field store rule.
//
// MEASURED before the fix: admitted (the shape is unchanged by the fix).
// ===========================================================================
BEZEL_TEST(property_bare_borrow_store_10700,
           set_owned_property_store_of_owned_local_is_not_a_field_store_28_3) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  public property Prop: D? "
        "    get; "
        "    set(owned); "
        "  end; "
        "  public method M(): int "
        "    var d := new D(5); "
        "    Prop := d; "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    Console.WriteLine(1); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.exitCode == 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("1") != std::string::npos);
    // §28.3's borrowed-field store rule must not have judged the store.
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(r, kFieldStore) == 0);
}
