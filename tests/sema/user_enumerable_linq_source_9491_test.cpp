// fix #9491 — a USER class that IMPLEMENTS the builtin `IEnumerable<T>` was
// refused by stdlib §5's sequence operators, with two different FALSE claims.
//
// WHAT THE DOCUMENTS REQUIRE. stdlib §4.12 declares
//     public interface IEnumerable<out T>
// and stdlib §5 declares the
//     public extension IEnumerable<T>
// block whose members are
//     public method Concat(other: IEnumerable<T>): IEnumerable<T>;
//     public method Zip<U, R>(other: IEnumerable<U>, combine: (T, U) -> R): IEnumerable<R>;
//     public method Union(other: IEnumerable<T>): IEnumerable<T>;
//     public method Intersect(other: IEnumerable<T>): IEnumerable<T>;
//     public method Except(other: IEnumerable<T>): IEnumerable<T>;
// — a class that declares `: IEnumerable<int>` CONFORMS to that block (spec
// §14.2 *Interface conformance*), so it IS a sequence of `int`: as the §5
// RECEIVER (`s.Concat(other)`, `s.Count()`, `s.Where(..)`) and as the §5
// `other` ARGUMENT (`a.Concat(s)`) alike. The compiler's OWN `for`-in path
// already treated such a class as iterable (codegen's `lowerIEnumerableFor`),
// so the front end and the back end disagreed about what the type IS.
//
// THE DEFECT (measured on the base of this branch, r30-c1 @ db83b5679):
//   * the ARGUMENT half: "the argument to `Concat` has type `Source`, which is
//     not a sequence — stdlib §5 declares `Concat(other: IEnumerable<int>)`,
//     so the argument must be a sequence of `IEnumerable<int>`";
//   * the RECEIVER half: "no member `Concat` on type `Source` (§11.3, §12.1)".
// Both claims are false: `Source` IS a sequence of `int`.
//
// THE ROOT CAUSE (one question, two layers). "What is the element type of a
// type that is enumerable-shaped?" was answered by THREE different sites:
//   * sema's `linqSourceElementType` (the §5 argument-admission predicate
//     `checkLinqEnumerableOtherArg` reads it) answered NULL for any user type;
//   * sema's member lookup answered "no such member" for a §5 operator name
//     on a user type;
//   * codegen's §5 source materialiser knew no user-class source at all.
// The fix makes all three read ONE recognizer — `sema/EnumerableElem.hpp`'s
// `sema::userEnumerableElemType`, the shared header the way the `IGrouping`
// element recognizer (`sema/GroupingElem.hpp`) already is — so the layers
// cannot drift again.
//
// THE ORACLE. The oracle is the RUN: the program must compile (the base
// REFUSES it, so the row is RED there), run to completion, print the exact
// expected value and exit 0 — and leak nothing (the §5 pipeline now
// materializes a user source into an owned array, so the materialization's own
// ownership is part of what the row pins). Every program loops 200 times so a
// one-shot leak cannot hide under the sanitizer's noise.
//
// THE CONTROLS live in the lane's corpus-candidates directory (they are green
// on the base, so they are not gtest rows): a user class that does NOT
// implement `IEnumerable<T>` still gets "no member `Concat` on type `Source`"
// — the fix widens the §5 surface to the types that CONFORM to it, not to
// every user type.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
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
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The issue's own declarations: a one-shot enumerator that yields exactly
// one element (5), and the class that implements `IEnumerable<int>` by
// handing it out. `Source` is a SEQUENCE OF `int` by its declaration
// (stdlib §4.12 / spec §14.2) — the compiler's own `for`-in path already
// enumerated it.
std::string kSourceDecls = R"BZL(
public class OneShot: IEnumerator<int>
  private _started: bool := false;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _started then return false; end;
    _started := true;
    return true;
  end MoveNext;
  public property Current: int => 5;
end OneShot;
public class Source: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end Source;
)BZL";

}  // namespace

// ── THE REGRESSION ROWS ───────────────────────────────────────────────────
//
// The issue's repro, in a 200x loop: the user `IEnumerable<int>` class as
// the §5 RECEIVER (`s.Concat(a).Count()`) and as the §5 `other` ARGUMENT
// (`a.Concat(s).Count()`). Each iteration contributes 2 + 2 = 4, so the
// program prints 800.
//
// RED on the base: the receiver half is refused with "no member `Concat` on
// type `Source` (§11.3, §12.1)" and the argument half with "the argument to
// `Concat` has type `Source`, which is not a sequence" — neither program
// compiles, so `ran == false`.
// GREEN with the fix: prints 800, exits 0, leaks nothing.
BEZEL_TEST(user_enumerable_linq_source_9491,
           user_enumerable_int_is_a_stdlib_5_sequence) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var a := new Array<int>(); a.Add(1);
      using var s := new Source();
      acc := acc + s.Concat(a).Count();
      acc := acc + a.Concat(s).Count();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "800\n");
}

// The `Zip` twin of the row above — stdlib §5 declares
// `Zip<U, R>(other: IEnumerable<U>, combine: (T, U) -> R): IEnumerable<R>`, so
// the user class is a §5 source here too (the receiver's element type T =
// `int`, the `other` argument's U = `int`, and R is the combine lambda's
// return type). The row also exercises the LAZY pipeline over a user source
// (`Select`/`Zip` materialize the source into an owned array and then run the
// ordinary lazy machinery), so a materialization that mis-sizes or mis-owns
// the element array shows up as a wrong value or a leak.
//
// RED on the base: "no member `Zip` on type `Source` (§11.3, §12.1)".
// GREEN with the fix: 6 + 10 = 16 per iteration → 3200, exits 0, leaks nothing.
BEZEL_TEST(user_enumerable_linq_zip_source_9491,
           user_enumerable_int_is_a_stdlib_5_zip_source) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var a := new Array<int>(); a.Add(1);
      using var s := new Source();
      var z := s.Zip(a, lambda(x, y) => x + y).ToArray();
      acc := acc + z[0];
      var w := s.Select(lambda(x) => x * 2).ToArray();
      acc := acc + w[0];
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "3200\n");
}

// ── THE FIX-FORWARD ROWS (review r43-rev-m195-9491, D1–D4) ────────────────
//
// The review of commit 9b749543a REJECTED it with four defects, each of them
// a NEW wrong-code path (every program below was REFUSED on the base):
//
//   D1 — sema admitted EVERY documented stdlib §5 operator name on a user
//        `IEnumerable<T>` class while codegen lowered only the lazy subset,
//        so `s.Count()` / `s.First()` / `s.Sum()` / `s.Any()` / … compiled
//        with "internal: codegen cannot dispatch member 'Count' on receiver
//        of type 'Source'" and printed 0 / False, and `s.ToSet()` printed
//        garbage;
//   D2 — the wrapper that materialises a user source took OWNERSHIP of it
//        unless the receiver was a plain local/parameter/member, so a bare
//        FIELD receiver (`src.Concat(a)`) and a BORROWED call result
//        (`h.Get().Concat(a)`) read freed memory;
//   D3 — a user INTERFACE extending `IEnumerable<int>` degraded silently;
//   D4 — `this` as a §5 argument degraded silently and leaked.
//
// The four rows below are one per defect class. The oracle is the RUN for
// the rows that must work (the exact value, exit 0, nothing leaked, and NO
// `internal:` note) and the REJECTION for the row that must be refused (a
// real diagnostic with a real location, and NO `internal:` note either —
// "no internal-warning compile, ever").
//
// The four NEW rows carry the `enumerable_user_…` suite spelling (the two
// rows of 9b749543a keep their own names, untouched) so the lane's filter
// list names them directly.

// D1 — the EAGER TERMINALS over a user source answer the §5 VALUES.
//
// stdlib §5 declares the terminals on the SAME `extension IEnumerable<T>`
// block the lazy operators live on, and a user class that conforms to
// `IEnumerable<int>` conforms to that block (spec §14.2 *Interface
// conformance*). So `s.Count()` / `s.First()` / `s.Sum()` / `s.Any()` / …
// are §5 calls on it — and they must answer the §5 value, not 0 / False.
//
// MEASURED before this fix-forward (the review's `q02` probe): the program
// compiled with "warning: internal: codegen cannot dispatch member 'Count'
// on receiver of type 'Source'" and printed 0, 0, 0, False; `ToSet()`
// printed -574750560. The same calls over an `IEnumerable<int>`-typed local
// printed 1, 5, 5, True.
BEZEL_TEST(enumerable_user_terminals_9491,
           user_enumerable_terminals_answer_the_section_5_values) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class Program
  public static method Main(): int
    using var s := new Source();
    Console.WriteLine(s.Count());
    Console.WriteLine(s.First());
    Console.WriteLine(s.Last());
    Console.WriteLine(s.Single());
    Console.WriteLine(s.ElementAt(0));
    Console.WriteLine(s.Sum());
    Console.WriteLine(s.Min());
    Console.WriteLine(s.Max());
    Console.WriteLine(s.Any());
    Console.WriteLine(s.All(lambda(x) => x > 0));
    Console.WriteLine(s.Contains(5));
    Console.WriteLine(s.Aggregate(0, lambda(acc, x) => acc + x));
    Console.WriteLine(s.Reverse().ToArray().Count);
    Console.WriteLine(s.ToArray().Count);
    using var st := s.ToSet();
    Console.WriteLine(st.Count);
    return 0;
  end Main;
end Program;
)BZL"),
        0,
        "1\n5\n5\n5\n5\n5\n5\n5\nTrue\nTrue\nTrue\n5\n1\n1\n1\n");
}

// D2 — the SOURCE'S OWNERSHIP is decided by "is this expression a FRESH
// OWNED PRODUCER", not by its syntactic shape.
//
// The materialiser DISPOSES the source when it owns it. The predecessor read
// the question off the shape ("a local, a parameter or a member access is a
// borrow; anything else is a fresh temporary"), so every shape it did not
// name — a bare FIELD read, a BORROWED call result — was treated as an owned
// temporary and FREED: a heap-use-after-free.
//
// MEASURED before this fix-forward (the review's `d01` / `d02` probes): the
// bare-field row and the borrowed-return row each reported
// "ERROR: AddressSanitizer: heap-use-after-free" in the owner's dispose.
//
// The rule is now the shared §28.3 / §28.9 producer classification
// (`common::isFreshOwnedClassProducer`): a `new T(...)` temporary or a call
// declared to return `owned T` is a fresh producer (the materialiser owns
// it); a local, a parameter, a field, `this` and a borrowing call are not
// (their owner disposes them, and the materialiser must not).
//
// Each iteration contributes 2 + 2 = 4, so the program prints 800.
BEZEL_TEST(enumerable_user_source_ownership_9491,
           user_enumerable_source_ownership_is_a_fresh_producer) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class Holder
  public owned src: Source;
  public constructor() src := new Source(); end constructor;
  public method Get(): Source return src; end Get;
  public method Viaself(a: Array<int>): int
    return src.Concat(a).Count();
  end Viaself;
end Holder;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var a := new Array<int>(); a.Add(1);
      using var h := new Holder();
      acc := acc + h.Viaself(a);
      acc := acc + h.Get().Concat(a).Count();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "800\n");
}

// D3 — a user INTERFACE extending `IEnumerable<int>` as the §5 `other`
// ARGUMENT is REFUSED, loudly.
//
// fix #9565 (spec §26.5 step 2, v0.360) FLIPPED THIS ROW'S RECEIVER HALF: the
// original program called `m.Concat(a)` with `m: IMine` as the RECEIVER, and
// the receiver is now a §5 sequence (codegen devirtualizes it to the
// implementing class — see user_enumerable_interface_receiver_9565_test.cpp).
// The row now pins the part that is still refused, the interface in the
// ARGUMENT position (`a.Concat(m)`), with the SAME diagnostic.
//
// spec §14.2's interface conformance is NOMINAL: `IMine` (which merely
// extends `IEnumerable<int>`) IS a sequence of `int`, so the plain "which is
// not a sequence" claim would be false. But the compiler cannot DISPATCH
// `GetEnumerator` through a user interface — the concrete class behind an
// interface-typed reference is not known at the call site, and the
// compiler's own §29.11 wrapper resolves `GetEnumerator` on the receiver's
// OWN TypeSymbol. So the shape is refused with its own diagnostic.
//
// MEASURED before this fix-forward (the review's `e02` / `e03` probes): the
// program compiled with "warning: internal: codegen cannot dispatch member
// 'Concat' on receiver of type 'IMine'", printed 0 and leaked 53600 bytes.
BEZEL_TEST(enumerable_user_interface_receiver_9491,
           user_enumerable_interface_receiver_is_refused_with_a_diagnostic) {
    auto r = runAot(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public interface IMine: IEnumerable<int>
end IMine;
public class Mine: IMine
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end Mine;
public class Program
  public static method Main(): int
    var a := new Array<int>(); a.Add(1);
    var m: IMine := new Mine();
    Console.WriteLine(a.Concat(m).Count());
    return 0;
  end Main;
end Program;
)BZL");
    // The refusal is a REAL diagnostic at a REAL location — not a crash, not
    // a timeout, not an ASan report (the shared discriminator's job).
    BEZEL_EXPECT_TRUE(
        bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot be applied to a value whose static type is the user "
           "interface `IMine`"));
    // "no internal-warning compile, ever": the shape must not fall through
    // to the permissive-acceptance path.
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "internal:"));
}

// D4 — `this` as a §5 `other` ARGUMENT is a §5 sequence.
//
// `a.Concat(this)` inside the implementing class passes the enclosing
// instance as the `other` argument. `this` carries no static type in the
// front end (the identifier is deliberately left unresolved), so the
// element-type comparison had nothing to compare and the call was admitted
// without a type.
//
// MEASURED before this fix-forward (the review's `d04` probe): the program
// compiled with "internal: codegen cannot dispatch member 'Count' on
// receiver of type ''", returned 0 and leaked 53600 bytes.
//
// The fix types the `this` ARGUMENT (and only that position) with the
// enclosing type, so the §5 element-type check can read it and the
// compiler can materialise the reference as a §5 sequence. The value is
// 1 (the array) + 1 (the source) = 2.
BEZEL_TEST(enumerable_user_this_argument_9491,
           user_enumerable_this_argument_is_a_section_5_sequence) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class Source2: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
  public method Me2(a: Array<int>): int
    return a.Concat(this).Count();
  end Me2;
end Source2;
public class Program
  public static method Main(): int
    using var s2 := new Source2();
    var a := new Array<int>(); a.Add(1);
    Console.WriteLine(s2.Me2(a));
    return 0;
  end Main;
end Program;
)BZL"),
        0, "2\n");
}

// ── THE SECOND FIX-FORWARD ROWS (review r43-rev-m195-9491-ff1) ────────────
//
// spec §26.5 rule 1 (v0.360): "If `x`'s declared type declares any instance
// member named `Foo`, of any arity, applicability, or accessibility —
// instance resolution is committed and extension blocks are **never
// consulted** for that name on that receiver." stdlib §5's operators are an
// `extension IEnumerable<T>` block, so a user class that implements
// `IEnumerable<int>` AND declares its own `First()` / `Count()` / `Any()` /
// `Sum()` / `Contains(v)` is answered by ITS OWN members, never by §5's.
//
// MEASURED on 3eb3ea710 (the review's `t16b` probe): the eager-terminal
// path in `tryLowerCollectionInstanceCall` had no user-member guard (the
// lazy arm did), so `First` / `Count` / `Any` / `Sum` / `Contains` ran §5's
// operator over the snapshot and printed 5, 1, True, 5, True — exit 0, no
// diagnostic — where the base (and this fix) print the user's 77, 42, False,
// 1000, False. Every member below returns a value no §5 operator over the
// one-element source can produce, so each line names its own meaning.
BEZEL_TEST(enumerable_user_own_members_win_9491,
           user_enumerable_own_members_win_by_spec_26_5_rule_1) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class My: IEnumerable<int>
  public constructor() end constructor;
  public method Where(n: int): int return n + 100; end Where;
  public method First(): int return 77; end First;
  public method Count(): int return 42; end Count;
  public method Any(): bool return false; end Any;
  public method Sum(): int return 1000; end Sum;
  public method Reverse(): int return -1; end Reverse;
  public method Contains(v: int): bool return false; end Contains;
  public method ToArray(): int return 3; end ToArray;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main(): int
    using var m := new My();
    Console.WriteLine(m.Where(1));
    Console.WriteLine(m.First());
    Console.WriteLine(m.Count());
    Console.WriteLine(m.Any());
    Console.WriteLine(m.Sum());
    Console.WriteLine(m.Reverse());
    Console.WriteLine(m.Contains(5));
    Console.WriteLine(m.ToArray());
    return 0;
  end Main;
end Program;
)BZL"),
        0, "101\n77\n42\nFalse\n1000\n-1\nFalse\n3\n");
}

// The MIXED receiver, 200x: one user `IEnumerable<int>` class that declares
// its own `Count()` (42) and `Contains(v)` (always false) but NOT `Sum` /
// `First` / `Any` / `Where`. §26.5 rule 1 decides per NAME: the declared
// names call the user's members, the undeclared ones are §5 operators over
// the one-element source (`Sum()` = 5, `First()` = 5, `Any()` = True,
// `Where(..).Count()` = 1 — the `Count` there is §5's, on the lazy result,
// not the user's). Per iteration 42 + 5 + 5 + 0 + 1 + 1 = 54, so 10800.
//
// RED on 3eb3ea710: `m.Count()` answered §5's 1 and `m.Contains(5)` §5's
// True, so each iteration summed 1 + 5 + 5 + 1000 + 1 + 1 = 1013 (202600).
// The loop also pins the materialisations of the §5 calls on the same
// receiver as leak-free while the user's members (no materialisation) sit
// between them.
BEZEL_TEST(enumerable_user_own_members_mixed_with_section_5_9491,
           user_enumerable_own_members_and_section_5_operators_on_one_receiver) {
    expectClean(runAotChecked(R"BZL(
module P9491;
import System;
import System.Collections;
)BZL" + kSourceDecls + R"BZL(
public class Mixed: IEnumerable<int>
  public constructor() end constructor;
  public method Count(): int return 42; end Count;
  public method Contains(v: int): bool return false; end Contains;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end Mixed;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var m := new Mixed();
      acc := acc + m.Count();
      acc := acc + m.Sum();
      acc := acc + m.First();
      if m.Contains(5) then acc := acc + 1000; end;
      if m.Any() then acc := acc + 1; end;
      acc := acc + m.Where(lambda(x) => x > 0).Count();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "10800\n");
}

// spec §26.5 rule 1 (v0.360) commits instance resolution to ANY instance
// member named like the call — "of any arity, applicability, or
// accessibility" — and §27.7 makes a FUNCTION-TYPED field or property
// callable, so `m.Count()` with `readonly Count: () -> int` calls the FIELD's
// value and `m.First()` with `property First: () -> int` the property's; §5's
// `extension IEnumerable<T>` block is never consulted for either name.
//
// The third review's d01b probe, verbatim. MEASURED on 251870ba7 (FF2): the
// predicate declined only for a user MethodSymbol callee, so both calls were
// answered by §5's operator over the one-element source and printed 1 and 5
// (exit 0, no diagnostic); the base and this fix print the members' 42 / 77.
BEZEL_TEST(enumerable_user_own_function_typed_members_win_9491,
           user_enumerable_function_typed_field_and_property_win_by_spec_26_5_rule_1) {
    expectClean(runAotChecked(R"BZL(
module Conf;
public class OneShot: IEnumerator<int>
  private _started: bool := false;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _started then return false; end;
    _started := true;
    return true;
  end MoveNext;
  public property Current: int => 5;
end OneShot;
public class My: IEnumerable<int>
  public readonly Count: () -> int;
  public property First: () -> int => lambda() => 77;
  public constructor() Count := lambda() => 42; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Count());
    Console.WriteLine(m.First());
  end Main;
end Program;
)BZL"),
        0, "42\n77\n");
}

// The LAZY arm of the same rule: function-typed FIELDS named `Where` and
// `ToArray` on a user `IEnumerable<int>` class are the receiver's own
// instance members (§26.5 rule 1, §27.7), so `m.Where(1)` is the field's
// `n + 100` (101) and `m.ToArray()` the field's 3.
//
// The third review's d04 probe, verbatim. MEASURED on 251870ba7 (FF2): the
// shared predicate routed `m.Where(1)` to the §5 lazy `Where`, and the
// COMPILER aborted ("Call parameter type does not match function signature!
// ... @bz_lazy_where(ptr %lazy.userenum, i32 1, ...)"); the base prints
// 101 and 3.
BEZEL_TEST(enumerable_user_own_function_typed_fields_win_lazy_arm_9491,
           user_enumerable_function_typed_where_toarray_fields_win_by_spec_26_5_rule_1) {
    expectClean(runAotChecked(R"BZL(
module Conf;
public class OneShot: IEnumerator<int>
  private _started: bool := false;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _started then return false; end;
    _started := true;
    return true;
  end MoveNext;
  public property Current: int => 5;
end OneShot;
public class My: IEnumerable<int>
  public readonly Where: (int) -> int;
  public readonly ToArray: () -> int;
  public constructor() Where := lambda(n) => n + 100; ToArray := lambda() => 3; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Where(1));
    Console.WriteLine(m.ToArray());
  end Main;
end Program;
)BZL"),
        0, "101\n3\n");
}
