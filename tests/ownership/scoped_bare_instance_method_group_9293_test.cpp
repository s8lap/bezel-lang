// fix #9293 (§28.14 "Scoped callback parameters: storage-bounded capture",
// v0.361; §27.6 "Method references", v0.361) — a BARE instance method group
// at a `scoped` ctor parameter.
//
// THE DEFECT. §28.14 admits a capture-bearing argument at a `scoped`
// parameter only when the call's BOUNDING OBJECT resolves to a `using var`
// local or to `this`:
//
//   "A closure argument capturing locals or parameters is admitted iff the
//    bounding object resolves to one of: a `using var`/`await using var`
//    local `L` … or **`this`** (per forms 3/4 …) where every captured source
//    is `this` itself or a value whose borrow provably originates from
//    `this` … A bounding object that is none of the admitted resolutions — a
//    plain expression, a parameter, a returned value that reaches no admitted
//    slot — admits no capture-bearing arguments (capture-free callbacks are
//    always admitted)."
//
// The BARE spelling of an enclosing-type instance method forms the SAME
// function value as the qualified spelling: §27.6 — "instance methods (the
// instance is captured at formation — by reference for class- or
// interface-typed receivers …)" — and §2.7's bare-name lookup finds the
// enclosing type's own member, so the receiver is the implicit `this`. The
// two spellings are therefore ONE function value and must receive ONE
// admission verdict. They did not:
//
//   `return new H(this.Get);`  REJECTED — "a capture-bearing closure is not
//                                admitted here: the call's bounding object
//                                does not resolve to a `using var`/`await
//                                using var` local or to `this` (§28.14 …)"
//   `return new H(Get);`       ACCEPTED — no diagnostic at all.
//
// The `return`ed construction has no bounding object (form 1's constructed
// object "reaches no admitted slot"), so the capture-bearing argument must be
// rejected — the qualified spelling's verdict. The bare spelling slipped
// through because the caller-side admission's capture enumeration saw the
// qualified spelling's receiver (`this`) and had no arm for the bare one.
//
// THE ROOT CAUSE. `MethodOwnership::checkScopedAdmission`
// (src/ownership/Ownership_Checks.cpp) — the argument-form dispatch's
// bare-`IdentifierExpr` arm read a `MethodSymbol` and returned
// unconditionally:
//
//     // Bare method reference. A static method captures nothing; an
//     // instance method captures `this` (which outlives every local).
//     (void)ms;
//     return;
//
// The capture's lifetime is not what admits the argument — the BOUNDING
// OBJECT is — so the arm skipped the whole admission.
//
// THE FIX. The arm now distinguishes the two cases the comment conflated:
// a STATIC method group captures nothing ("capture-free callbacks are always
// admitted", §28.14) and is still admitted wherever it is passed; an
// INSTANCE one captures the implicit `this` and is judged by the same
// bounding-object resolution the qualified spelling reaches — so the two
// spellings agree at every bounding shape:
//
//   `return new H(Get);`        REJECTED  (was ACCEPTED)
//   `return new H(this.Get);`   REJECTED  (unchanged)
//   `using var h := new H(Get);`         ADMITTED (unchanged)
//   `new H(Get);` where `Get` is STATIC  ADMITTED (unchanged)
//
// ORACLE. `runAot` — the shipping AOT path (the whole front-end, the
// ownership pass included). The row asserts the REJECTION and the §28.14
// diagnostic that states it; on the pre-fix tree the program COMPILES and
// RUNS (printing `5`), so the row is red there — the shape the issue
// describes, pinned.
//
// The MUST-STILL-ADMIT shapes (the `using var` bound, the static group) are
// NOT rows here: they are green on the base, so they pin nothing. They are
// left as conformance-corpus candidates under the lane's
// `probes/corpus-candidates/` directory.
//
// THE VALUE-SHAPED RECEIVER (the second row, below). The fix above judged the
// capture of the implicit `this` as capture-bearing for EVERY receiver kind.
// §27.6 (v0.361) captures a value-shaped receiver BY COPY — "the instance is
// captured at formation — by reference for class- or interface-typed
// receivers, by copy for value-shaped receivers — a record, an enum, a
// copyable choice …" — and §9.4 (v0.361, *The receiver value is fixed at the
// call*) reads what that copy contributes: "The capture contributes to the
// closure's source set exactly what a captured local of the receiver's type
// contributes: nothing where the type holds no borrows (§3.6), so such a
// closure is CAPTURE-FREE and goes wherever a capture-free function value
// goes — returned, stored, passed to a set-erasing position". A record
// receiver that holds no borrow therefore forms a capture-free closure, and
// §28.14 admits a capture-free callback everywhere ("capture-free callbacks
// are always admitted") — the `return`ed construction is no obstacle.
// MEASURED: r30-c1 compiles the program below and prints 7; the fix above
// REJECTS it ("a capture-bearing closure is not admitted here: the call's
// bounding object does not resolve to a `using var`/`await using var` local or
// to `this` (§28.14 …)"), a false rejection. The QUALIFIED twin
// `new H(this.Get)` was already wrongly rejected on the base — the same
// predicate, the same `this` capture entry — and the same guard admits it.
//
// The second row is a gtest BOUNDARY CONTROL (lane contract §7): the admit
// verdict is decided by a spec sentence, but the check a corpus case cannot
// express is the LEAK one — `assertNoLeak` over 200 iterations of the
// formation — so the row lives here; the plain admit shape is also left as a
// conformance-corpus candidate under the lane's `probes/corpus-candidates/`
// directory.

// THE GENERIC RECORD RECEIVER (fix-forward 2, the rows from `generic_` on).
// The value-kind guard above read a GENERIC record receiver at its
// DECLARATION, where a bare `T` component reads as borrow-free. §9.4 (v0.361):
// "For a generic value kind both counts are read at each instantiation (§3.6
// rule 2)", and §9.7: "Reference-typed fields in records are always borrows".
// So `record Rec<T>(x: T) where T: class, IGet` holds a borrow at `Rec<C>`,
// and a closure over its receiver — `this.Get`, a lambda over `this`, the bare
// `Get` — captures a copy of that borrow: capture-bearing, so §28.14 rejects
// it at a `return`ed construction. MEASURED on the guard's tree (review
// rev-m25): each such program is ADMITTED and is a heap-use-after-free at
// run time; the same through `extension Rec<T>` and through an extension over
// an imported `RG<T> where T: class`. Every such row is RED on that tree (the
// program compiles) and GREEN with the fix (rejected, with the §28.14
// diagnostic). The `Rec<int>` admit twin is spec-decided and green on the
// base, so it is a conformance-corpus candidate, not a row.

// THE CLASS-KIND COMPONENT (fix-forward 3, the rows from `class_kind_` on).
// Fix-forward 2 read the receiver value's borrows through a classifier that
// counts USER classes and interfaces only. §9.7 (v0.361) counts every
// reference type: a field is borrow-carrying when "Its type is a reference
// type (class or interface, nullable or not, including the `T?` forms)"; "A
// field declared `Object` or an interface type — nullable or not — is
// borrow-carrying under the first bullet"; and its own example is a built-in
// collection — `record Bag(Items: Array<int>)` "borrows the array". Only
// "Reference-typed fields whose declared types are runtime-managed (`string`,
// `Type`, function types) do not make the record borrow-bearing". So a record
// whose component is an `Array<int>`, an `Array<T>`, a `StringBuilder`, a
// `Dictionary`, an `Object`, or a record or choice that holds one (§9.7
// transitivity, §35.4) holds a borrow, a closure over its receiver captures a
// copy of that borrow (§9.4), and §28.14 rejects it at a `return`ed
// construction. MEASURED (review rev-9293-ff2, and this lane's probes): each
// single-module program below is ADMITTED on fix-forward 2's tree and on
// r30-c1 — r30-c1 admits every BARE instance method group — and, the
// `…_instantiation_site` one apart, is a heap-use-after-free at run time
// there; the two importer-site programs are admitted on fix-forward 2's tree,
// and on r30-c1 their LIBRARY is rejected, with a message that names no
// site. Every such row is therefore RED on both trees and GREEN with the fix
// (rejected, with the §28.14 diagnostic). The value twins (`Rec<int>`,
// `Rec<TimeSpan>`, a record of strings, enums and nullable scalars) are
// spec-decided admissions and are conformance-corpus candidates, not rows.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro (#9293): a `scoped` ctor parameter on a holder
// class, and a factory method that hands it the BARE instance method group of
// the enclosing type — the same function value `this.Get` forms.
const char kRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public class P "
    "  public method Get(): int => 5; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public static method Main(): int "
    "    var p := new P(); "
    "    using var h := p.Make(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end P;";

// The VALUE-SHAPED twin of the repro: the same `scoped` ctor parameter and
// the same BARE instance method group, but the enclosing type is a RECORD
// whose component holds no borrow — so the receiver is captured BY COPY
// (§27.6) and the capture contributes nothing to the closure's source set
// (§9.4). The program's own repro loop runs the formation 200 times (a
// per-formation cell leak cannot hide under the sanitizer's noise) and prints
// the answer it got — 7.
const char kValueReceiverRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public record R(v: int) "
    "  public method Get(): int => v; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end R; "
    "public class P "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var j in 0..<200 do "
    "      var r := new R(7); "
    "      using var h := r.Make(); "
    "      total := total + h.Run(); "
    "    end; "
    "    Console.WriteLine(total / 200); "
    "    return 0; "
    "  end Main; "
    "end P;";

// The review's generic-record repro (rev-m25 g06): a record over a class
// type parameter, whose member hands a closure over its receiver to the
// `scoped` ctor parameter of a `return`ed construction. `%VIS%` is the
// record's visibility, `%ARG%` the closure argument.
std::string genericRecordRepro(const std::string& vis, const std::string& arg) {
    return "module M; "
           "public class H "
           "  private scoped cb: () -> int; "
           "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
           "  public method Run(): int => cb(); "
           "end H; "
           "public interface IGet "
           "  method Get(): int; "
           "end IGet; "
           "public class C: IGet "
           "  public v: int; "
           "  public constructor(x: int) v := x; end constructor; "
           "  public method Get(): int => v; "
           "end C; " +
           vis +
           "record Rec<T>(x: T) where T: class, IGet "
           "  public method Get(): int => x.Get(); "
           "  public method Make(): owned H "
           "    return new H(" + arg + "); "
           "  end Make; "
           "end Rec; "
           "public static class Program "
           "  public static method Mk(): owned H "
           "    var c := new C(7); "
           "    var r := new Rec<C>(c); "
           "    return r.Make(); "
           "  end Mk; "
           "  public static method Main(): int "
           "    using var h := Mk(); "
           "    Console.WriteLine(h.Run()); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The review's cross-module repro (rev-m25 x3): the generic record is
// IMPORTED (`RG<T> where T: class`), and the importer's extension over it
// forms the closure.
const char kImportedGenericLib[] =
    "module Lib9293G; "
    "public class Log "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "end Log; "
    "public record RG<T>(x: T) where T: class "
    "  public method Get(): int => 3; "
    "end RG;";
const char kImportedGenericApp[] =
    "module App9293G; "
    "import Lib9293G; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "extension RG<T> where T: class "
    "  public method Make(): owned H "
    "    return new H(lambda(): int => this.Get()); "
    "  end Make; "
    "end; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var l := new Log(7); "
    "    var r := new RG<Log>(l); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// fix-forward 2's CROSS-MODULE leg: a PUBLIC generic record whose own member
// hands `this.Get` to a `scoped` parameter with no bounding object. The
// exporting module names no instantiation; the importer names `Rec<C>`
// (rejected there, from the requirement the library's metadata ships) or
// `Rec<int>` (admitted: capture-free there, §9.4).
const char kPublicGenericRecordLib[] =
    "module Lib9293P; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public record Rec<T>(x: T) "
    "  public method Get(): int => 7; "
    "  public method Make(): owned H "
    "    return new H(this.Get); "
    "  end Make; "
    "end Rec;";
const char kPublicGenericRecordAppAtClass[] =
    "module App9293P; "
    "import Lib9293P; "
    "public class C "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "end C; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var c := new C(7); "
    "    var r := new Rec<C>(c); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kPublicGenericRecordAppAtInt[] =
    "module App9293Q; "
    "import Lib9293P; "
    "public static class Program "
    "  public static method Main(): int "
    "    var r := new Rec<int>(1); "
    "    using var h := r.Make(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A CHAIN: an internal generic record `Outer<U>` names `Rec<U>`, and only
// `Outer<C>`'s site makes `Rec`'s argument a reference type.
const char kChainedInstantiationRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public interface IGet "
    "  method Get(): int; "
    "end IGet; "
    "public class C: IGet "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "  public method Get(): int => v; "
    "end C; "
    "record Rec<T>(x: T) where T: class, IGet "
    "  public method Get(): int => x.Get(); "
    "  public method Make(): owned H "
    "    return new H(this.Get); "
    "  end Make; "
    "end Rec; "
    "record Outer<U>(u: U) where U: class, IGet "
    "  public method Mk(): owned H "
    "    var r := new Rec<U>(u); "
    "    return r.Make(); "
    "  end Mk; "
    "end Outer; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var c := new C(7); "
    "    var o := new Outer<C>(c); "
    "    return o.Mk(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// ---------------------------------------------------------------------------
// fix-forward 3: receivers whose component is a CLASS-KIND type the classifier
// fix-forward 2 read did not count (§9.7, v0.361). `kClassKindPrelude` is the
// `scoped` holder `H` and a disposable user class `C`; each body declares the
// receiver and a `Main` that — where the row is a measured use-after-free —
// frees the borrowed object before the closure runs.
// ---------------------------------------------------------------------------
const char kClassKindPrelude[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public interface IGet "
    "  method Get(): int; "
    "end IGet; "
    "public class C: IGet "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "  public method Get(): int => v; "
    "end C; ";
const char kArrayFieldBody[] =
    "record R(a: Array<int>) "
    "  public method Get(): int => a[0] + a.Count; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end R; "
    "public class Holder "
    "  public owned arr: Array<int>; "
    "  public constructor() arr := new Array<int>(); arr.Add(41); end constructor; "
    "end Holder; "
    "public static class Program "
    "  public static method Main(): int "
    "    var ho := new Holder(); "
    "    var r := new R(ho.arr); "
    "    using var h := r.Make(); "
    "    ho.arr := new Array<int>(); "
    "    ho.arr.Add(1); ho.arr.Add(2); ho.arr.Add(3); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kGenericArrayFieldBody[] =
    "record Rv<T>(x: Array<T>) where T: IGet "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public method Get(): int => x[0].Get(); "
    "end Rv; "
    "public static class Program "
    "  public static method Mk(c: C): owned H "
    "    var a := new Array<C>(); "
    "    a.Add(c); "
    "    var r := new Rv<C>(a); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var c := new C(7); "
    "    using var h := Mk(c); "
    "    var junk := new Array<int>(); junk.Add(1); junk.Add(2); junk.Add(3); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kStringBuilderFieldBody[] =
    "record R(sb: StringBuilder) "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public method Get(): int => sb.Length; "
    "end R; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var sb := new StringBuilder(); "
    "    sb.Append(\"hello\"); "
    "    var r := new R(sb); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    var junk := new StringBuilder(); junk.Append(\"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\"); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kDictionaryFieldBody[] =
    "record R(d: Dictionary<int, int>) "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public method Get(): int => d[1]; "
    "end R; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var d := new Dictionary<int, int>(); "
    "    d[1] := 42; "
    "    var r := new R(d); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kObjectFieldBody[] =
    "record R(o: Object) "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public method Get(): int => o.ToString().Length; "
    "end R; "
    "public class Holder "
    "  public owned c: C; "
    "  public constructor() c := new C(7); end constructor; "
    "end Holder; "
    "public static class Program "
    "  public static method Main(): int "
    "    var holder := new Holder(); "
    "    var r := new R(holder.c); "
    "    using var h := r.Make(); "
    "    holder.c := new C(8); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kChoiceObjectPayloadBody[] =
    "choice Ch "
    "  A(o: Object), "
    "  B; "
    "  public method Get(): int => (case this of A(o) => o.ToString().Length, _ => 0); "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end Ch; "
    "public class Holder "
    "  public owned c: C; "
    "  public constructor() c := new C(7); end constructor; "
    "end Holder; "
    "public static class Program "
    "  public static method Main(): int "
    "    var holder := new Holder(); "
    "    var k := Ch.A(holder.c); "
    "    using var h := k.Make(); "
    "    holder.c := new C(8); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kBuiltinCollectionArgumentBody[] =
    "record Rv<T>(x: T) "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public method Get(): int => 7; "
    "end Rv; "
    "public static class Program "
    "  public static method Mk(c: C): owned H "
    "    var a := new Array<C>(); "
    "    a.Add(c); "
    "    var r := new Rv<Array<C>>(a); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var c := new C(7); "
    "    using var h := Mk(c); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kNestedRecordArrayBody[] =
    "record Inner(a: Array<int>); "
    "record R(i: Inner) "
    "  public method Get(): int => i.a[0]; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end R; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var a := new Array<int>(); a.Add(41); "
    "    var r := new R(new Inner(a)); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kNestedAutoPropertyRecordBody[] =
    "record Box "
    "  public readonly property W: C; "
    "  public constructor(w: C) W := w; end constructor; "
    "end Box; "
    "record R(b: Box) "
    "  public method Get(): int => b.W.Get(); "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end R; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var c := new C(7); "
    "    var r := new R(new Box(c)); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kPublicGenericRecordAppAtArray[] =
    "module App9293R; "
    "import Lib9293P; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var a := new Array<int>(); "
    "    a.Add(41); "
    "    var r := new Rec<Array<int>>(a); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kPublicGenericRecordAppAtObject[] =
    "module App9293S; "
    "import Lib9293P; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var sb := new StringBuilder(); "
    "    var o: Object := sb; "
    "    var r := new Rec<Object>(o); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";
const char kImportedArrayRecordLib[] =
    "module Lib9293T; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public record PS "
    "  private a: Array<int>; "
    "  public constructor(x: Array<int>) a := x; end constructor; "
    "  public method Get(): int => a[0]; "
    "end PS;";
const char kImportedArrayRecordApp[] =
    "module App9293T; "
    "import Lib9293T; "
    "extension PS "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "end; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var a := new Array<int>(); "
    "    a.Add(41); "
    "    var r := new PS(a); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    using var h := Mk(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The VALUE twin fix-forward 3 changes the verdict of: `Rv<TimeSpan>`.
const char kScalarValueBuiltinArgumentBody[] =
    "record Rv<T>(x: T) "
    "  public method Make(): owned H "
    "    return new H(this.Get); "
    "  end Make; "
    "  public method Get(): int => 7; "
    "end Rv; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var r := new Rv<TimeSpan>(TimeSpan.FromSeconds(3.0)); "
    "    return r.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var j in 0..<200 do "
    "      using var h := Mk(); "
    "      total := total + h.Run(); "
    "    end; "
    "    Console.WriteLine(total); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// fix-forward 4 (review rev-9293-ff3 F1, probes f02/f05): a record whose
// FUNCTION-TYPED component holds a bound method reference over a local
// (`new Plain(2, d.Val)`, §27.6 — "the instance is captured at formation — by
// reference for class- or interface-typed receivers"). The local `d` dies at
// `Mk`'s return; the `this.Get` closure's copy of `p` (§9.4) still calls
// `d.Val` through `f`.
const char kFunctionComponentMethodRefBody[] =
    "record Plain(n: int, f: () -> int) "
    "  public method Get(): int => n + f(); "
    "  public method Make(): owned H "
    "    return new H(this.Get); "
    "  end Make; "
    "end Plain; "
    "public class D "
    "  public v: int; "
    "  public constructor(x: int) v := x; end constructor; "
    "  public method Val(): int => v; "
    "end D; "
    "public static class Program "
    "  public static method Mk(): owned H "
    "    var d := new D(40); "
    "    var p := new Plain(2, d.Val); "
    "    return p.Make(); "
    "  end Mk; "
    "  public static method Main(): int "
    "    var t := 0; "
    "    for var i in 0..<200 do "
    "      using var h := Mk(); "
    "      var junk := new D(9); "
    "      t := t + h.Run(); "
    "    end; "
    "    Console.WriteLine(t); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// fix-forward 4: the standard library's value record and choice heads whose
// components are their type arguments or runtime-managed scalars (stdlib
// §2.20 `Result<T, E>`, §4.8 `DictionaryEntry<K, V>`, §3.3
// `ReadOnlyStringSpan`). Each body prints 600 over 200 formations.
std::string stdlibValueHeadBody(const char* component, const char* get,
                                const char* value) {
    return std::string("record R(x: ") + component + ") "
           "  public method Get(): int => " + get + "; "
           "  public method Make(): owned H "
           "    return new H(this.Get); "
           "  end Make; "
           "end R; "
           "public static class Program "
           "  public static method Main(): int "
           "    var t := 0; "
           "    for var i in 0..<200 do "
           "      var r := new R(" + value + "); "
           "      using var h := r.Make(); "
           "      t := t + h.Run(); "
           "    end; "
           "    Console.WriteLine(t); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

std::string classKindProgram(const char* body) {
    return std::string(kClassKindPrelude) + body;
}

bool diagContains(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// §28.14 (v0.361): the bare instance method group is a capture-bearing
// argument (§27.6 — the instance is captured at formation) at a `scoped`
// parameter, and the `return`ed construction resolves no bounding object —
// so it is rejected, exactly as the qualified `this.Get` spelling is.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           bare_instance_method_group_at_scoped_ctor_param_rejected) {
    JitResult r = runAot(kRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "a capture-bearing closure is not admitted here"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.14"));
}

// §9.4 (v0.361, *The receiver value is fixed at the call*) + §27.6 (v0.361)
// + §28.14 (v0.361): the VALUE-SHAPED receiver — a record that holds no
// borrow — is captured BY COPY, so the capture contributes nothing to the
// closure's source set and the closure is CAPTURE-FREE; §28.14 admits a
// capture-free callback wherever it is passed. The program compiles, runs,
// prints 7 and leaks nothing over 200 formations.
//
// A BOUNDARY CONTROL (lane contract §7), one of the suite's two: r30-c1
// admits this program, so the row is green on the base. The check a corpus
// case cannot express is `assertNoLeak` over the program's 200 formations.
// RED under the plausible wrong fix this unit's first commit was on its own —
// rejecting EVERY bare instance method group at an unbounded `scoped`
// parameter, whatever the receiver's kind:
//
// RED without the value-kind guard: the program is REJECTED at compile time
// ("a capture-bearing closure is not admitted here: the call's bounding object
// does not resolve to a `using var`/`await using var` local or to `this`
// (§28.14 …)"), so the row fails — the program never runs.
//
// ORACLE. `runAotChecked` — the shipping AOT path under the ASan/LSan net
// (the checked oracle the neighbouring #9216 rows use; the row asserts a
// LEAK, which a plain `runAot` cannot see).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           value_receiver_bare_instance_method_group_at_scoped_ctor_param_admitted) {
    JitResult r = runAotChecked(kValueReceiverRepro);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// fix-forward 2: the GENERIC record receiver (§9.4 "For a generic value kind
// both counts are read at each instantiation (§3.6 rule 2)", §9.7, §27.6,
// §28.14, v0.361). Each row is the review's measured heap-use-after-free:
// RED on the value-kind guard's tree (the program compiles, and runs reading
// a disposed `C`), GREEN with the fix (rejected at compile time with the
// §28.14 diagnostic). The common needle is the rule's own phrase — the
// closure is a capture-bearing closure §28.14 does not admit here.
// ---------------------------------------------------------------------------
namespace {
void expectGenericReceiverRejected(const JitResult& r) {
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, "capture-bearing closure"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.14"));
}
}  // namespace

// `public record Rec<T>` at `Rec<C>`, through the BARE method group `Get`.
// (The qualified `this.Get` and the lambda-over-`this` spellings are rejected
// on r30-c1 already, so they are conformance-corpus candidates, not rows.)
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           generic_record_receiver_bare_method_group_at_class_arg_rejected) {
    expectGenericReceiverRejected(runAot(genericRecordRepro("public ", "Get")));
}

// An INTERNAL generic record is decided at each instantiation (§3.6 rule 2):
// the `Rec<C>` site names the instantiation whose receiver value holds a
// borrow, and is rejected there.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           internal_generic_record_rejected_at_the_class_instantiation_site) {
    JitResult r = runAot(genericRecordRepro("", "this.Get"));
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rec<C>`"));
}

// The instantiation reached through a CHAIN (`Outer<C>` names `Rec<U>` at
// `U = C`) is rejected at the `Outer<C>`-reached `Rec<U>` site.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           internal_generic_record_rejected_through_a_chained_instantiation) {
    JitResult r = runAot(kChainedInstantiationRepro);
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(
        diagContains(r, "this site names `Outer<C>`, which instantiates `Rec<C>`"));
}

// An extension over an IMPORTED generic record: `RG<Log>` holds a borrow.
//
// A BOUNDARY CONTROL (lane contract §7), one of the suite's two: r30-c1
// rejects this program already, so the row is green on the base. A corpus
// case cannot express it — the corpus is single-module (`skip:multi-module`).
// RED under the plausible wrong fix fix-forward 1 was: reading a generic
// record's receiver at its DECLARATION, where the bare `T` component reads as
// borrow-free (MEASURED red on e49f83fdc: the program is admitted there, and
// is a heap-use-after-free). The suite's other base-green control is
// `value_receiver_bare_instance_method_group_at_scoped_ctor_param_admitted`.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_generic_record_extension_lambda_at_class_arg_rejected) {
    const std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293G", kImportedGenericLib},
        ModuleSource{"App9293G", kImportedGenericApp}};
    expectGenericReceiverRejected(runAotModules(mods, "App9293G"));
}

// §9.4, §3.6 rule 2, §28.14, §2.8.2 clause 2 (v0.361): the importer's
// `Rec<C>` site is rejected from the requirement the library's metadata
// ships (MetaGenericParam::requiresBorrowFreeReceiver). RED on e49f83fdc
// (admitted) and on the parent commit (the LIBRARY is rejected, with the
// closure-site message, so the site needle is absent).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_public_generic_record_rejected_at_the_importers_class_site) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293P", kPublicGenericRecordLib},
        ModuleSource{"App9293P", kPublicGenericRecordAppAtClass}};
    JitResult r = runAotModules(mods, "App9293P");
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rec<C>`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a member of the imported record `Rec`"));
}

// The BOUNDARY CONTROL for the row above (a corpus case cannot express it:
// the corpus is single-module, `skip:multi-module`). §9.4: at `Rec<int>` the
// receiver holds no borrow, so `this.Get` is capture-free, and "capture-free
// callbacks are always admitted" (§28.14). RED on the parent commit (the
// library is rejected) and on r30-c1; RED under the plausible wrong fix that
// rejects every importer site of a flagged record whatever its argument.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_public_generic_record_admitted_at_the_importers_int_site) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293P", kPublicGenericRecordLib},
        ModuleSource{"App9293Q", kPublicGenericRecordAppAtInt}};
    JitResult r = runAotModulesChecked(mods, "App9293Q");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// fix-forward 3: the CLASS-KIND component (§9.7 "Its type is a reference type
// (class or interface, nullable or not …)", §9.4, §28.14, v0.361). Each row
// is RED on fix-forward 2's tree AND on r30-c1 (the program compiles — and,
// except where noted, reads freed memory at run time) and GREEN with the fix.
// ---------------------------------------------------------------------------

// §9.7's own example — `record Bag(Items: Array<int>)` "borrows the array":
// an `Array<int>` component. The holder replaces (and frees) the array
// before the closure runs.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           class_kind_array_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(runAot(classKindProgram(kArrayFieldBody)));
}

// A generic record whose component is `Array<T>`: a reference type at EVERY
// instantiation, so it is rejected at the declaration (review p13).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           class_kind_generic_array_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(
        runAot(classKindProgram(kGenericArrayFieldBody)));
}

// A `StringBuilder` component (review p15).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           class_kind_stringbuilder_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(
        runAot(classKindProgram(kStringBuilderFieldBody)));
}

// A `Dictionary<int, int>` component (review p16).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           class_kind_dictionary_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(
        runAot(classKindProgram(kDictionaryFieldBody)));
}

// §9.7: "A field declared `Object` or an interface type — nullable or not —
// is borrow-carrying under the first bullet" (review p17b).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           class_kind_object_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(runAot(classKindProgram(kObjectFieldBody)));
}

// §35.4: a choice whose case payload is an `Object` is borrow-bearing, and a
// choice receiver is captured by copy exactly as a record's is (review p24).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           choice_object_payload_bare_method_group_rejected) {
    expectGenericReceiverRejected(
        runAot(classKindProgram(kChoiceObjectPayloadBody)));
}

// §9.7 transitivity ("Its type is another borrow-bearing record"): the
// component is a record that holds an `Array<int>`.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           nested_record_array_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(
        runAot(classKindProgram(kNestedRecordArrayBody)));
}

// The same through a record whose storage is an AUTO-PROPERTY of a user class
// — storage the field-only walk fix-forward 2 read does not see.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           nested_auto_property_record_component_bare_method_group_rejected) {
    expectGenericReceiverRejected(
        runAot(classKindProgram(kNestedAutoPropertyRecordBody)));
}

// The PER-INSTANTIATION judgement (§9.4, §3.6 rule 2): an internal
// `Rv<T>(x: T)` is decided at each instantiation, and `Rv<Array<C>>` names a
// built-in collection as the argument (review p14; benign at run time, the
// hole is the same one).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           internal_generic_record_rejected_at_the_builtin_collection_instantiation_site) {
    JitResult r = runAot(classKindProgram(kBuiltinCollectionArgumentBody));
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rv<Array<C>>`"));
}

// The IMPORTER check (§2.8.2 clause 2): the library's flagged `Rec<T>` named
// at `Rec<Array<int>>`. RED on r30-c1 too — the LIBRARY is rejected there,
// with the closure-site message, so the site needles are absent.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_public_generic_record_rejected_at_the_importers_array_site) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293P", kPublicGenericRecordLib},
        ModuleSource{"App9293R", kPublicGenericRecordAppAtArray}};
    JitResult r = runAotModules(mods, "App9293R");
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rec<Array<int>>`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a member of the imported record `Rec`"));
}

// The same at `Rec<Object>` (§9.7: `Object` is borrow-carrying).
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_public_generic_record_rejected_at_the_importers_object_site) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293P", kPublicGenericRecordLib},
        ModuleSource{"App9293S", kPublicGenericRecordAppAtObject}};
    JitResult r = runAotModules(mods, "App9293S");
    expectGenericReceiverRejected(r);
    BEZEL_EXPECT_TRUE(diagContains(r, "this site names `Rec<Object>`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a member of the imported record `Rec`"));
}

// An extension over an IMPORTED, non-generic record whose PRIVATE field is an
// `Array<int>`: the receiver's storage is read from the library's metadata.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           imported_record_private_array_field_extension_bare_method_group_rejected) {
    std::vector<ModuleSource> mods{
        ModuleSource{"Lib9293T", kImportedArrayRecordLib},
        ModuleSource{"App9293T", kImportedArrayRecordApp}};
    expectGenericReceiverRejected(runAotModules(mods, "App9293T"));
}

// The other direction of the same reading: `TimeSpan` is a scalar value
// record (stdlib §2.5), not a reference type, so `Rv<TimeSpan>` holds no
// borrow (§9.7), `this.Get` is capture-free there (§9.4) and "capture-free
// callbacks are always admitted" (§28.14). RED on r30-c1 (every `this.Get` is
// rejected there) and RED on fix-forward 2's tree, which read every built-in
// head as an open type name and rejected the site as one "this compilation
// cannot follow to a concrete instantiation". 200 formations, no leak.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           internal_generic_record_admitted_at_the_scalar_value_builtin_site) {
    JitResult r = runAotChecked(classKindProgram(kScalarValueBuiltinArgumentBody));
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// fix-forward 4: the FUNCTION-TYPED component (review rev-9293-ff3 F1).
// §9.7 / §35.4 (v0.361) read a function type as runtime-managed and so as
// holding no borrow, on the strength of §28.3 *Function-typed holders*, which
// keeps a capture-bearing function value out of a record component. This
// compiler enforces that rule for the lambda spelling only: a bound METHOD
// REFERENCE over a local is still stored there (#10510, pre-existing). So the
// §28.14 receiver-capture reading fails closed on a function-typed component:
// `Plain`'s copy in the `this.Get` closure is borrow-bearing and the
// `return`ed construction, which resolves no bounding object, is rejected.
//
// RED on fix-forward 3's tree: admitted, and the closure calls `d.Val` on a
// freed `D` (heap-use-after-free under ASan, 200 formations). r30-c1 rejects
// it with the same §28.14 diagnostic.
// ---------------------------------------------------------------------------
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           function_component_holding_method_reference_this_method_group_rejected) {
    JitResult r = runAotChecked(classKindProgram(kFunctionComponentMethodRefBody));
    expectGenericReceiverRejected(r);
}

// The other direction (review rev-9293-ff3, b02/b03/b04). Fix-forward 3's
// fail-closed reading counted every built-in head it could not see the
// storage of as holding a borrow, so it rejected these spec-admitted
// programs. §9.7 reads a record's components "after substitution at the
// instantiation (§3.6 rule 2)" and §35.4 a choice's payloads the same way:
// `Result<int, string>` (`Ok(owned value: T)`, `Error(owned error: E)`),
// `DictionaryEntry<int, int>` (`Key: K`, `Value: V`) and `ReadOnlyStringSpan`
// ("not a borrow-bearing record …, its only reference-typed field being a
// runtime-managed `string`", §9.7) hold no borrow. So `this.Get` is
// capture-free (§9.4) and "capture-free callbacks are always admitted"
// (§28.14). RED on r30-c1 (which rejects every `this.Get` at an unbounded
// `scoped` parameter) and on fix-forward 3's tree; 200 formations, no leak.
namespace {
void expectStdlibValueHeadAdmitted(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "600\n");
    assertNoLeak(r);
}
}  // namespace

BEZEL_TEST(scoped_bare_instance_method_group_9293,
           result_int_string_component_this_method_group_admitted) {
    expectStdlibValueHeadAdmitted(runAotChecked(classKindProgram(
        stdlibValueHeadBody("Result<int, string>", "3",
                            "Result<int, string>.Ok(4)")
            .c_str())));
}

BEZEL_TEST(scoped_bare_instance_method_group_9293,
           dictionaryentry_int_int_component_this_method_group_admitted) {
    expectStdlibValueHeadAdmitted(runAotChecked(classKindProgram(
        stdlibValueHeadBody("DictionaryEntry<int, int>", "x.Key + x.Value",
                            "new DictionaryEntry<int, int>(1, 2)")
            .c_str())));
}

BEZEL_TEST(scoped_bare_instance_method_group_9293,
           readonlystringspan_component_this_method_group_admitted) {
    expectStdlibValueHeadAdmitted(runAotChecked(classKindProgram(
        stdlibValueHeadBody("ReadOnlyStringSpan", "x.Length",
                            "new ReadOnlyStringSpan(\"hello\", 1, 3)")
            .c_str())));
}
