// Regression tests for issue #9996 — the §20 common-type join of two
// SIBLING GENERIC classes.
//
// WHAT THE DOCUMENTS REQUIRE. Spec §20 *The `if` Expression* (v0.361):
// "Both branches must have a common type. **The common type:** the common type
// of branch types A and B is whichever of the two the other implicitly
// converts into — identical types trivially; [§5.1](#sec-implicit-conversions)
// widening (including constant narrowing); non-nullable `T` into `T?`; a
// subtype into its base class or implemented interface (a
// [§5.1](#sec-reference-conversions) reference conversion). If neither
// converts into the other, the expression is a compile error directing to an
// explicit conversion or upcast — there is no sibling-class least-upper-bound
// search". Spec §19.1 (v0.361) applies the same rule to a `case`
// expression: "the construct's type is the left-fold of its arm-body types
// under the [§20](#sec-the-if-expression) common-type rule".
//
// The generic-ness of the pair is NO PART of the rule: what decides it is
// whether one of the two converts into the other. Two sibling classes with no
// reciprocal conversion have no common type — the conformance corpus case
// `s20_0007` ("sibling classes with no reciprocal conversion have no common
// type — no LUB search") pins exactly that for the NON-generic spelling, and
// the NON-generic twin of the issue's own repro is already rejected with the
// §20 diagnostic.
//
// THE DEFECT. `ExprTC::commonTypeOf`'s `convertsInto` helper carried a
// blanket: "Defer generics to the variance slice (conservative skip)" —
// `if (!from->genericArgs.empty() || !to->genericArgs.empty()) return true;`.
// It returned TRUE for ANY two `Named` types carrying a generic argument, so
// §20's rule never fired for a GENERIC pair: an `if`-expression joining two
// sibling generic classes took the FIRST branch's class as its type.
//
// MEASURED on the base (r30-c1 @ c7d0cfaf6), with the real `bezelc`:
//   * the issue's literal repro `p03i_int.bzl` COMPILED, and the
//     `IEnumerable<int>` local it initializes printed `5,5,` where the issue
//     expects `5,66,5,` — the join's type was the first branch's class
//     (`Gen<int>`), so the §29.2 wrapper was built for `Gen` and called
//     `Gen.GetEnumerator` whatever the branch taken;
//   * the NON-generic twin of the same shape was REJECTED with the §20
//     "no common type" diagnostic — the two spellings of one shape disagreed.
//
// THE FIX. The blanket is gone: a generic pair goes through the SAME rule as
// every other pair — identical types, a §5.1 widening, a nullability lift,
// or a subtype into its base class or implemented interface. Two sibling
// generic classes have none of those, so §20's rule fires: the expression is
// a compile error directing to an explicit conversion or upcast.
//
// The pair is read on the INSTANTIATIONS, not on the declarations: §20's rule
// IS the §5.1 implicit-conversion rule, and §5.1's conversion into a GENERIC
// target is §12.9's instantiation-aware one — a class's type arguments are
// invariant (§12.9: "Classes, records, and concrete generic types are always
// invariant"), and what a class implements is an INSTANTIATION (§12.9), so
// `Gen<int>` reaches `Base<int>`, not `Base<string>`. MEASURED matrix (base
// → tip):
//   * sibling generic classes (`Gen<int>` / `Hen2<int>`) — ACCEPTED, printed
//     `5,5,` → REJECTED with the §20 diagnostic;
//   * the same class at DIFFERENT arguments (`Gen<int>` / `Gen<string>`) —
//     ACCEPTED, printed `0,0,` → REJECTED with the §20 diagnostic;
//   * a generic class and its generic subclass (`Sub<int>` / `Gen<int>`) —
//     ACCEPTED, printed `5,5,` → ACCEPTED, printed `5,5,` (unchanged);
//   * the same class at the SAME arguments (`Gen<int>` / `Gen<int>`) —
//     ACCEPTED, printed `5,5,` → ACCEPTED, printed `5,5,` (unchanged);
//   * a generic class and a base class at MISMATCHED arguments
//     (`Gen<int>` / `Base<string>`) — REJECTED → REJECTED (unchanged; the
//     instantiation-aware read keeps it rejected);
//   * a generic class and an interface it implements (`Gen<int>` /
//     `IEnumerable<int>`) — ACCEPTED, printed `5,66,5,` → ACCEPTED, printed
//     `5,66,5,` (unchanged).
//
// The rows below are RED on the base: the base ACCEPTED each program (and
// mis-typed the join), so each row's "rejected at compile time" assertion
// failed.
//
// The THIRD row pins the INSTANTIATION-AWARE half of the fix, and it is
// issue #6112's own repro (same campaign): two arms of ONE generic class at
// DIFFERENT arguments (`Bx<B>` / `Bx<A>`) must be rejected too — §5.1 has no
// conversion between them and a class's type arguments are invariant (§12.9).
// On the base that program compiled and read the `Bx<A>` value through the
// `Bx<B>` type (issue #6112's ASan heap-buffer-overflow); this commit's
// change rejects it, so the row is RED on the base for the same reason the
// two sibling rows are.
//
// The issue's own expectation (`5,66,5,` — a dispatch fix) is NOT what this
// spec permits: §20 says there is no sibling-class least-upper-bound search,
// so the program must be rejected rather than run with a widened type. The
// conflict with the issue's expectation is filed as a separate issue.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §20 diagnostic for a join whose two branches have no common type. It
// names the remedy the spec gives: "an explicit conversion or upcast".
bool reportsNoCommonType(const JitResult& r) {
    return bezel::test::diagnosticMessageContains(r, "no common type") &&
           bezel::test::diagnosticMessageContains(r, "20");
}

}  // namespace

// THE ISSUE'S LITERAL REPRO, VERBATIM (`p03i_int.bzl`), reduced to the join
// itself: the `if`-expression whose branches construct two DIFFERENT user
// classes, `Gen<int>` and `Hen2<int>` — sibling generic classes with no
// reciprocal conversion.
//
// On the base this program was ACCEPTED and the joined value was driven as
// the FIRST branch's class (the `IEnumerable<int>` local printed `5,5,`
// where the issue expects `5,66,5,`). On this tip it is a §20 compile error.
BEZEL_TEST(sema_if_join_generic_classes_9996,
           if_branches_of_sibling_generic_classes_rejected_spec_20) {
    auto r = runAot(R"bzl(module P;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 2 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;
public class HEn<T>: IEnumerator<T>
  private _n: int := 0;
  private _a: T;
  private _b: T;
  public constructor(a: T, b: T) _a := a; _b := b; end constructor;
  public method MoveNext(): bool
    _n := _n + 1;
    return _n <= 3;
  end MoveNext;
  public property Current: T => (if _n = 2 then _b else _a);
end HEn;
public class Hen2<T>: IEnumerable<T>
  private _a: T;
  private _b: T;
  public constructor(a: T, b: T) _a := a; _b := b; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new HEn<T>(_a, _b);
  end GetEnumerator;
end Hen2;
public class Program
  public static method Main(): int
    var k := 1;
    var v: IEnumerable<int> := (if k = 0 then new Gen<int>(44) else new Hen2<int>(5, 66));
    var b := "";
    for var x in v do b := b + x.ToString() + ","; end;
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsNoCommonType(r));
}

// The `case` spelling of the same join: §19.1 folds the arm-body types
// under the §20 common-type rule, so the same pair has the same verdict.
//
// On the base this program was ACCEPTED and the join took the first arm's
// class.
BEZEL_TEST(sema_if_join_generic_classes_9996,
           case_arms_of_sibling_generic_classes_rejected_spec_20) {
    auto r = runAot(R"bzl(module P;
public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;
public class Hen2<T>: IEnumerable<T>
  private _a: T;
  private _b: T;
  public constructor(a: T, b: T) _a := a; _b := b; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new HEn<T>(_a, _b);
  end GetEnumerator;
end Hen2;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class HEn<T>: IEnumerator<T>
  private _n: int := 0;
  private _a: T;
  private _b: T;
  public constructor(a: T, b: T) _a := a; _b := b; end constructor;
  public method MoveNext(): bool
    _n := _n + 1;
    return _n <= 3;
  end MoveNext;
  public property Current: T => (if _n = 2 then _b else _a);
end HEn;
public class Program
  public static method Main(): int
    var k := 1;
    var v := (case k of 0 => new Gen<int>(44), _ => new Hen2<int>(5, 66));
    var b := "";
    for var x in v do b := b + x.ToString() + ","; end;
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsNoCommonType(r));
}

// ISSUE #6112's LITERAL REPRO (same campaign, `campaign:generic-boundaries`):
// two arms of ONE generic class at DIFFERENT arguments — `Bx<B>` and `Bx<A>`.
//
// §5.1 has no conversion between the two: a class's type arguments are
// invariant (§12.9: "Classes, records, and concrete generic types are always
// invariant"), so neither `Bx<B>` converts into `Bx<A>` nor the other way,
// and §20's rule finds no common type. On the base the program COMPILED: the
// join took the first arm's type (`Bx<B>`) and the second arm's `Bx<A>` value
// was read through it — issue #6112's ASan heap-buffer-overflow, a read of
// size 4 past the `A` object. This tip rejects it.
//
// This row pins the INSTANTIATION-AWARE half of the fix: a fix that only
// rejected SIBLING classes (leaving the declaration-only `isSubtype` in place
// for a same-declaration pair) would keep the two rows above green and still
// leave this program accepted.
BEZEL_TEST(sema_if_join_generic_classes_9996,
           arms_of_one_generic_class_at_different_arguments_rejected_spec_20) {
    auto r = runAot(R"bzl(module M;
public class A
  public constructor() end constructor;
  public x: int := 1;
end A;
public class B: A
  public constructor() end constructor;
  public y: int := 9;
end B;
public class Bx<T>
  public constructor(v: T) V := v; end constructor;
  public V: T;
end Bx;
public class P
  public static method T(k: int): int
    var a := new A(); var b := new B();
    var bx := new Bx<B>(b); var ba := new Bx<A>(a);
    var r := (case k of 0 => bx, _ => ba);
    return r.V.y;
  end T;
  public static method Main(): int
    Console.WriteLine($"{T(0)} {T(1)}");
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsNoCommonType(r));
}

// A SUBTYPED pair of generic classes still joins — the rule's own admitting
// side. `Sub<int>` derives from `Gen<int>`, so `Sub<int>` converts into
// `Gen<int>` (a §5.1 reference conversion: "a subtype into its base class")
// and the common type is `Gen<int>`.
//
// This shape is GREEN on the base too (the base's blanket also admitted it),
// so it is NOT a gtest row: it is filed as a corpus candidate
// (`probes/corpus-candidates/p9996_generic_subclass_join.bzl`, expected
// stdout `5,5,`) — the admitting twin of the sibling-generic join above, and
// the positive control a wrong fix that rejected every generic join would
// fail.
