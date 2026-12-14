// Spec-derived regression test for issue #10681 — a closure that captures an
// OWNED scope-bound local, stored into a PROPERTY (or an INDEXER), escaped
// that local's scope unrejected.
//
// §28.3.8 (v0.361) states the rule for the holder:
//
//   "A **function-typed holder** is a field (a `scoped` field excepted), a
//    record component, … **a property or indexer slot assigned a function
//    value, whatever its declared type (the store keys on the assigned value's
//    static type, nullability stripped)**; and any collection slot. At every
//    function-typed holder the closure bullet's sink rule holds: a store of a
//    function value admits a capture-free value and rejects one whose source
//    set is non-empty (a capture-bearing closure, a plain function-typed
//    parameter, a local carrying either), judged at the site, whatever form the
//    member is declared in. The stores are the assignment or initializer; **a
//    property or indexer assignment (`obj.P := f`, a bare `P := f` inside the
//    declaring type, `r[i] := f`)**, read as the assignment and not the
//    accessor form …".
//
// §28.3.8's *Provenance* clause 1 gives the capture its source ("a captured
// owned local its enclosing scope"), clause 6 gives a local that carries one
// ("the union of the sets of the forms the flow analysis traces it to"), and
// clause 2 gives a method reference its receiver's source.
//
// THE HOLE. The property/indexer arm of the holder rule did not exist, and
// §28.3's *Property stores of a borrow-carrying value* bullet does not reach
// a closure either: that bullet judges a property store "of a value whose type
// can carry a borrow (a class or interface type that is not runtime-managed, or
// a borrow-bearing record, choice or inline array)", and a function type is
// runtime-managed and holds no borrow (§28.9). So the store was judged by
// neither rule.
//
// MEASURED on r30-c1 @ 130253921 (the issue's own repro, the program of the
// first row): it compiled CLEAN (no error) and its AOT+ASan run died with
// "ERROR: AddressSanitizer: SEGV on unknown address 0x00000000000c … READ …
// #0 in bz$P.D$Val / #1 in lam$0 / #2 in bz$P.H$Run" — the captured owned local
// `d` was disposed at the method's scope end and the closure, still held by
// the property, read it afterwards. That SEGV is the fail-without arm of the
// ASan leg: on the base the program SEGFAULTS; with the fix it is rejected at
// the store.
//
// THE FIX rejects the store itself (§28.3.8's holder rule), and it stops
// §28.3's borrowed-field-store rule from judging the same site: the qualified
// property form `this.Prop := f` was rejected before the fix, but by §28.3's
// rule and with §28.3's message ("borrow of `d` stored into a field would
// outlive its source …"), which names a FIELD for a property store. The
// verdict is unchanged — REJECTED — and the diagnostic class changes to the
// holder rule's, which names the property.
//
// THE MIRRORS (each measured, base and tip):
//
//   the bare property form      base: ADMITTED (the defect)  tip: rejected
//   the method-reference form   base: ADMITTED              tip: rejected
//   the qualified form          base: rejected (§28.3)      tip: rejected
//                               (§28.3.8 — the same verdict, the holder rule's
//                               diagnostic)
//   the indexer slot            base: ADMITTED              tip: rejected
//   the FIELD twin              base: rejected (§28.3)      tip: UNCHANGED
//   the §27.5 plain-parameter   base: rejected (§27.5)      tip: UNCHANGED
//     leg at a property
//   the §28.14 call-bounded    base: rejected (§28.14)     tip: UNCHANGED
//     parameter
//   the §9.4 receiver capture   base: rejected (§28.3)      tip: UNCHANGED
//   the record component        base: rejected (§9.7)        tip: UNCHANGED
//   the ref/out parameter       base: rejected (§28.3)      tip: UNCHANGED
//   a CAPTURE-FREE closure      base: ADMITTED              tip: ADMITTED
//     at a property
//   a static method reference   base: ADMITTED              tip: ADMITTED
//   a method reference over a   base: ADMITTED              tip: ADMITTED
//     value-shaped receiver
//
// The two base-green rows are the suite's boundary controls, and each is red
// under a plausible wrong fix (named in the commit body):
//   `capture_free_closure_property_store_still_admitted_28_3_8` is red under a
//     fix that refuses EVERY function value stored at a property;
//   `plain_parameter_capture_property_store_keeps_27_5_diagnostic_28_3_8` is
//     red under a fix that REPLACES the §27.5 plain-parameter leg with the
//     §28.3.8 holder rule instead of adding it.
//
// The corpus-candidates for the two (and for the other admitting twins) travel
// with the lane, under the lane's probe directory's `corpus-candidates/`.
//
// per §28.3.8, §28.3, §27.5 (v0.361)

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

// The §28.3.8 *Function-typed holders* diagnostic for a capture-bearing
// function value stored in a property or an indexer slot.
static const char* kFnHolderStore =
    "a capture-bearing function value may not be stored in";

// The spec's own words for the rule, which the diagnostic cites.
static const char* kRuleCite = "§28.3.8 *Function-typed holders*";

// ===========================================================================
// REJECT — the issue's own repro: the BARE property form, `Prop := f` inside
// the declaring type (§28.3.8's "a bare `P := f` inside the declaring type").
//
// MEASURED before the fix: compiled clean, and the AOT+ASan run SEGVed in
// `lam$0` (reading the disposed `Cell`) — the escaped closure read the
// captured owned local after the method's scope end disposed it.
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           property_store_of_capture_bearing_closure_rejected_28_3_8) {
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
        "  public method Run(): int "
        "    var f := Prop; "
        "    if f <> null then return f(); end if; "
        "    return 0; "
        "  end Run; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    Console.WriteLine(h.Run()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFnHolderStore));
    // The diagnostic names the PROPERTY (the holder the rule names) and the
    // captured local (the source whose lifetime ends with the scope).
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "may not be stored in the property `Prop`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "it captures `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRuleCite));
    // Exactly ONE report for this store: §28.3's borrowed-field-store rule
    // must not judge the same site (the two rules are not both to fire).
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(r, kFnHolderStore) == 1);
}

// ===========================================================================
// REJECT — the METHOD-REFERENCE spelling of the same hole.
//
// §28.3.8 *Provenance* clause 2: "A **method reference** contributes its
// bound receiver's source, as a capture" — so `Prop := d.Val;` is the same
// function value as `Prop := lambda() => d.Val();`, with the same source set,
// and the holder rule rejects it the same way.
//
// MEASURED before the fix: compiled clean (the field twin of this store is
// rejected — §28.3's borrowed-field-store rule reads the receiver).
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           property_store_of_capture_bearing_method_reference_rejected_28_3_8) {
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
        "    Prop := d.Val; "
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFnHolderStore));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "may not be stored in the property `Prop`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRuleCite));
}

// ===========================================================================
// REJECT — the QUALIFIED property form, `this.Prop := f`.
//
// The verdict is unchanged (this form was rejected before the fix, by §28.3's
// borrowed-field-store rule), and the diagnostic CLASS changes: the holder
// rule names the property, where §28.3's message said "stored into a field"
// for a property store. This row pins that class.
//
// MEASURED before the fix: rejected with §28.3's message ("borrow of `d`
// stored into a field would outlive its source …").
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           qualified_property_store_of_capture_bearing_closure_rejected_28_3_8) {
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
        "    this.Prop := lambda() => d.Val(); "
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFnHolderStore));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "may not be stored in the property `Prop`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRuleCite));
    // §28.3's borrowed-field-store rule must NOT judge this site any more:
    // a function type is runtime-managed and holds no borrow (§28.9), so §28.3's
    // *Property stores of a borrow-carrying value* bullet does not reach it.
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(
                          r, "stored into a field would outlive its source") == 0);
}

// ===========================================================================
// REJECT — the INDEXER slot, `this[0] := f`.
//
// §28.3.8 names the indexer in the same breath as the property ("a property
// or indexer slot assigned a function value"), and §28.3's *Property stores of
// a borrow-carrying value* bullet does not reach an indexer assignment either
// ("An indexer assignment of such a value is not reached by this bullet: it is
// a call of the indexer's setter, or a §28.11 borrowing-collections slot
// store").
//
// MEASURED before the fix: compiled clean.
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           indexer_store_of_capture_bearing_closure_rejected_28_3_8) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  private _slot: (() -> int)? := null; "
        "  public property [i: int]: (() -> int)? "
        "    get => _slot; "
        "    set => _slot := value; "
        "  end; "
        "  public method M(): int "
        "    var d := new D(5); "
        "    this[0] := lambda() => d.Val(); "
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFnHolderStore));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "may not be stored in the indexer"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "it captures `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRuleCite));
}

// ===========================================================================
// REJECT — a LOCAL that CARRIES a capture-bearing closure (provenance clause
// 6: "a local contributes, at each read, the union of the sets of the forms
// the flow analysis traces it to").
//
// The holder rule names this shape too ("a capture-bearing closure, a plain
// function-typed parameter, a local carrying either"), and the FIELD twin of
// it is rejected (§28.3's borrowed-field-store rule). MEASURED before the fix:
// compiled clean at a property.
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           property_store_of_local_carrying_capture_rejected_28_3_8) {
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
        "    var g := lambda() => d.Val(); "
        "    Prop := g; "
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFnHolderStore));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "may not be stored in the property `Prop`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRuleCite));
}

// ===========================================================================
// BOUNDARY CONTROL 1 — a CAPTURE-FREE closure stored in a property is
// ADMITTED: "a store of a function value admits a capture-free value".
//
// The row asserts the ACCEPTANCE ON THE OUTPUT (the program compiles, runs and
// prints the closure's value), so it is not vacuous on a program that failed
// to compile. It is red under a fix that refuses EVERY function value stored
// at a property.
//
// MEASURED before the fix: admitted (the shape is unchanged by the fix).
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           capture_free_closure_property_store_still_admitted_28_3_8) {
    std::string src =
        "module P; "
        "public class H "
        "  public property Prop: (() -> int)?; "
        "  public method M(): int "
        "    Prop := lambda() => 7; "
        "    return 1; "
        "  end M; "
        "  public method Run(): int "
        "    var f := Prop; "
        "    if f <> null then return f(); end if; "
        "    return 0; "
        "  end Run; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    h.M(); "
        "    Console.WriteLine(h.Run()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.exitCode == 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("7") != std::string::npos);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kFnHolderStore));
}

// ===========================================================================
// BOUNDARY CONTROL 2 — the §27.5 PLAIN-PARAMETER leg at a property keeps its
// OWN diagnostic class.
//
// §27.5's closure-capture rule already rejects a closure over a plain
// (borrowing) parameter stored in a property, and it must STILL be the rule
// that rejects it: the §28.3.8 holder rule is ADDED, not substituted. The row
// asserts both halves — the §27.5 diagnostic is there, and the §28.3.8
// diagnostic is NOT (a fix that replaced the §27.5 leg with the holder rule
// would report the holder rule's message instead, and would lose the §27.5
// wording).
//
// MEASURED before the fix: rejected with §27.5's message ("closure stored in
// a field (`Prop`) captures `p`, a plain (borrowing) parameter …").
// ===========================================================================
BEZEL_TEST(property_fn_holder_capture_uaf_10681,
           plain_parameter_capture_property_store_keeps_27_5_diagnostic_28_3_8) {
    std::string src =
        "module P; "
        "public class D "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end D; "
        "public class H "
        "  public property Prop: (() -> int)?; "
        "  public method M(p: D): int "
        "    Prop := lambda() => p.Val(); "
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
    // §27.5's own diagnostic, unchanged.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a field (`Prop`) captures `p`, a plain "
           "(borrowing) parameter"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "§27.5 closure-capture rule"));
    // The holder rule did not take this shape over.
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(r, kFnHolderStore) == 0);
}
