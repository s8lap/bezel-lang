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
