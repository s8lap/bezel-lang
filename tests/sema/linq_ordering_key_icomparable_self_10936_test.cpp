// Regression test for issue #10936 — stdlib §5's ORDERING operators and its
// selector `Min` / `Max` accepted a key that does NOT satisfy the bound they
// declare, and the comparison then read the key's own fields through the
// WRONG type argument.
//
// SPEC §5 "System.Collections.Linq" (v0.376), the four ordering operators,
// verbatim:
//
//   public method OrderBy<TKey>(key: (T) -> TKey):
//       IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//   public method OrderByDescending<TKey>(key: (T) -> TKey):
//       IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//
// and the `IOrderedEnumerable<T>` block's
//
//   public method ThenBy<TKey>(key: (T) -> TKey):
//       IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//   public method ThenByDescending<TKey>(key: (T) -> TKey):
//       IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//
// and the selector forms
//
//   public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//   public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//
// SPEC §14.2 "Interface conformance" (v0.376) rules 1-3, verbatim (the
// SELF-recurrence the bound asks for):
//
//   1. T is a class that lists I (or any interface extending I) in its
//      inheritance clause, that inherits from a class which conforms to I, or
//      that conforms implicitly — every class conforms to `IDisposable`
//      without listing it.
//
// and SPEC §14.1 "Instantiation and its site" (v0.376), verbatim:
//
//   A generic type is instantiated by being NAMED, not only by being
//   constructed: a constructed type in a field, local, parameter, or return
//   type annotation, in a base clause or interface list, in a `where` bound,
//   in a choice payload or inline-array element type, in a type alias
//   (§27.8), or as a type argument of another constructed type is an
//   instantiation site, as are a `new` expression, …
//
// So `TKey: IComparable<TKey>` asks the type to reach `IComparable` AT ITS OWN
// TYPE ARGUMENTS: a class that implements `IComparable<ANOTHER TYPE>` does
// not satisfy it. stdlib §2.8's invariance is the other half — an
// `IComparable<B<string>>` is not an `IComparable<D>`.
//
// THE DEFECT (measured on the base, the issue's own repros):
//
//   * `OrderBy` over a key class that inherits `IComparable<B<string>>`
//     COMPILED and SEGFAULTED — under `--sanitize=address`,
//     `heap-buffer-overflow` in `B$CompareTo$spec`, which reads the `int`
//     field as a `string`;
//   * `OrderBy` over a key class that implements `IComparable<int>` with a
//     `virtual CompareTo(other: int)` COMPILED and printed `213` — the
//     comparison got an object's ADDRESS as the `int` — and the printed
//     order changes between builds of the same program;
//   * `Min(selector)` over a class that implements no `IComparable` at all
//     COMPILED; the statement printed nothing, with internal warnings #2547
//     and #3079.
//
// The same array's `Sort()` / `Sorted()` were refused ("D does not implement
// IComparable<D>") — the §4.4 gate already read the bound correctly, and the
// §5 gates did not read it at all. The fix makes the three gates read ONE
// predicate (`ExprTC::typeSatisfiesSelfComparable`), so they cannot disagree.
//
// THE ROWS. Rows 1-4 are RED on the base: the program compiled there (two of
// them to a memory error, one to a silently wrong result) and is REFUSED now.
//
// Rows 5-6 are the round-2 REPAIRS: a VALID program that the first version of
// this fix refused, and that is admitted again (they are RED on that first
// version, green here and on the base).
//
// The admitting twins — a key that DOES implement `IComparable<Self>`, and
// the primitive keys — are NOT here: a row that is green on the base pins
// nothing, so they went to the conformance corpus as corpus-candidates
// (named in the lane's handback).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Compile under the checked (ASan) oracle and expect a refusal naming
// `needle`. The refusal must be a COMPILE-TIME one at a real source
// location — never a runtime crash, a timeout or a sanitizer report.
void expectRefused(const std::string& prog, const char* needle) {
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's own repro, verbatim in shape.
//
// `B<T>` implements `IComparable<B<string>>` and `D: B<int>` inherits it, so
// `D` reaches `IComparable` at ANOTHER type argument and does NOT satisfy
// `D: IComparable<D>`. The comparator the compiler built called
// `CompareTo(other: B<string>)` with the `int` field read as a `string`.
//
// MEASURED on the base: COMPILES, and the program SEGFAULTS (exit 139); under
// `--sanitize=address`: `heap-buffer-overflow` in `B$CompareTo$spec`.
// NOW: refused at the call, with §5's bound.
//
// The same array's `Sorted()` was already refused on the base with "D does
// not implement IComparable<D>" — the §4.4 gate read the bound and the §5
// gate did not.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_linq_ordering_key_icomparable_self_10936,
           issue_repro_generic_base_orderby_is_refused_spec_5_14_2) {
    expectRefused(
        "module M; "
        "import System; "
        "class B<T>: IComparable<B<string>> "
        "  public V: T; "
        "  public constructor(v: T) V := v; end constructor; "
        "  public method CompareTo(other: B<string>): int => other.V.Length; "
        "end B; "
        "class D: B<int> "
        "  public constructor(v: int) base(v); end constructor; "
        "end D; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new D(3); "
        "    using var b := new D(1); "
        "    var arr: Array<D> := [a, b]; "
        "    for var x in arr.OrderBy(lambda(d: D) => d) do "
        "      Console.Write($\"{x.V} \"); "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "`.OrderBy` (stdlib §5) requires its key type to implement "
        "`IComparable<TKey>`");
}

// ---------------------------------------------------------------------------
// ROW 2 — the issue's comment's repro: a `virtual` `CompareTo` takes an
// `int`, and the class implements `IComparable<int>`.
//
// MEASURED on the base: COMPILES, and the program prints `213` — the
// comparison received an object's ADDRESS as the `int` — so the order is
// wrong, and it changes between builds of the same program.
// NOW: refused at the call, with §5's bound.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_linq_ordering_key_icomparable_self_10936,
           issue_repro_virtual_compareto_orderby_is_refused_spec_5_14_2) {
    expectRefused(
        "module P; "
        "public class K: IComparable<int> "
        "  public V: int; "
        "  public constructor(v: int) this.V := v; end constructor; "
        "  public virtual method CompareTo(other: int): int => this.V - other; "
        "end K; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new K(3); using var b := new K(1); using var c := new K(2); "
        "    var l := new Array<K>(); l.Add(a); l.Add(b); l.Add(c); "
        "    for var e in l.OrderBy(lambda(q) => q) do Console.Write($\"{e.V} \"); end for; "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "`.OrderBy` (stdlib §5) requires its key type to implement "
        "`IComparable<TKey>`");
}

// ---------------------------------------------------------------------------
// ROW 3 — the SELECTOR half of §5: `Min<U>(selector: (T) -> U): U where U:
// IComparable<U>`.
//
// The selector's result type is `U`, and the bound asks `U` to reach
// `IComparable<U>` at its OWN type arguments — the same self-recurrence the
// ordering key's `TKey` bound asks. The class below implements no
// `IComparable` at all.
//
// MEASURED on the base: COMPILES; the statement printed nothing, with
// internal warnings #2547 and #3079 (the member `V` could not be read on a
// receiver of type `K`).
// NOW: refused at the call, with §5's bound.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_linq_ordering_key_icomparable_self_10936,
           min_selector_over_a_non_comparable_class_is_refused_spec_5_14_2) {
    expectRefused(
        "module M; "
        "import System; "
        "public class K "
        "  public V: int; "
        "  public constructor(v: int) this.V := v; end constructor; "
        "end K; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new K(3); using var b := new K(1); "
        "    var l := new Array<K>(); l.Add(a); l.Add(b); "
        "    var r := l.Min(lambda(q: K) => q); "
        "    Console.Write($\"{r.V} \"); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "Min(selector) requires the selector's result type to satisfy "
        "`U: IComparable<U>`");
}

// ---------------------------------------------------------------------------
// ROW 4 — the `IOrderedEnumerable<T>` receiver's own operator: `ThenBy`.
//
// `ThenBy` is typed through the same operator block as `OrderBy` but over a
// different receiver family (the ordered enumerable), so it is a separate
// spelling of the same bound.
//
// MEASURED on the base: COMPILES (the key's `CompareTo` is dispatched by
// NAME, with no check on the interface or its type argument).
// NOW: refused at the call, with §5's bound.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_linq_ordering_key_icomparable_self_10936,
           thenby_over_a_non_comparable_key_is_refused_spec_5_14_2) {
    expectRefused(
        "module M; "
        "import System; "
        "public class K: IComparable<int> "
        "  public V: int; "
        "  public constructor(v: int) this.V := v; end constructor; "
        "  public method CompareTo(other: int): int => this.V - other; "
        "end K; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new K(3); using var b := new K(1); "
        "    var l := new Array<K>(); l.Add(a); l.Add(b); "
        "    var q := l.OrderBy(lambda(q: K) => q.V); "
        "    for var e in q.ThenBy(lambda(q: K) => q) do Console.Write($\"{e.V} \"); end for; "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "`.ThenBy` (stdlib §5) requires its key type to implement "
        "`IComparable<TKey>`");
}

// ---------------------------------------------------------------------------
// ROW 5 — the ENUM family (spec §14.2 *Interface conformance* rule 4).
//
// `enum E: IRank<E>` lists an interface that EXTENDS `IComparable<T>`, and
// declares the matching member. Rule 4 admits it: "T is an enum that lists I
// (or any interface extending I) in its inheritance clause and declares the
// matching public members".
//
// The first version of this fix read the §4.4 `Sort()` chain, whose ENUM arm
// sees only the DIRECT base list — so it refused this key (the §4.4 chain has
// no enum-through-an-extending-interface arm) while the base admitted it and
// ordered it correctly.
//
// MEASURED: the base runs it and prints "3 2 1 0 " (the enum's own
// `CompareTo` — `int(other) - int(this)` — decides the order); the first
// version of this fix REFUSED it at every ordering operator.
// NOW: admitted, and the order is the enum's own.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_linq_ordering_key_icomparable_self_10936,
           enum_key_through_an_extending_interface_is_admitted_spec_14_2_rule_4) {
    auto r = runAot(R"(
module M;
import System;
public interface IRank<T>: IComparable<T>
end IRank;
public enum E: IRank<E>
  Z := 0, L := 1, M := 2, H := 3;
  public method CompareTo(other: E): int => int(other) - int(this);
end E;
public class Program
  public static method Main(): int
    var xs: Array<E> := [E.H, E.Z, E.M, E.L];
    for var x in xs.OrderBy(lambda(e: E) => e) do Console.Write($"{int(x)} "); end for;
    Console.WriteLine("");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3 2 1 0 \n");
}

// ---------------------------------------------------------------------------
// ROW 6 — the key at a TYPE PARAMETER, in an OVERRIDE that OMITS the
// inherited `where` clause (spec §14.2 *Constraints on overrides*).
//
// "Omitting the where clauses is the recommended spelling and means exactly
// the inherited set" — so `Y.Lo<T>` inherits `where T: IComparable<T>` from
// `Z.Lo<T>`, and the body may order by that `T`.
//
// The first version of this fix read only the WRITTEN `where` clauses, so it
// saw an unconstrained `T` and refused the call.
//
// MEASURED: the base runs it and prints "1" (the ordered array's first
// element); the first version of this fix REFUSED it.
// NOW: admitted, and the order is right.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_linq_ordering_key_icomparable_self_10936,
           override_omitting_the_inherited_where_clause_is_admitted_spec_14_2) {
    auto r = runAot(R"(
module M;
import System;
public abstract class Z
  public abstract method Lo<T>(xs: Array<T>): T where T: IComparable<T>;
end Z;
public class Y: Z
  public override method Lo<T>(xs: Array<T>): T => xs.OrderBy(lambda(v: T) => v).First();
end Y;
public class Program
  public static method Main(): int
    using var y: Z := new Y();
    var a: Array<int> := [3, 1, 2];
    Console.WriteLine(y.Lo<int>(a));
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}
