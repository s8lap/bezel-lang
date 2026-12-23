// Spec §28.3 *Calls mint for the mint-announcing families*, clauses 5-6, the
// announcement table's rows 2 and 4, and §28.3's K2.4 example (v0.360);
// issue 9783: a method returning its BORROWED `IEnumerable<T>` parameter was
// admitted, and the caller disposed the frame twice (heap-use-after-free).
//
// Clause 5: "An unmarked mint-announcing return type is itself
// ownership-transferring for the container, as an `owned` return is: every
// return path of a non-`async`, non-iterator method or lambda with such a
// return type must supply a fresh or owned frame". Clause 6: "Returning a
// **borrow** — a bare field or property read, a plain parameter, a captured
// binding — is a compile error (the §29.1 self-returning enumerator's
// `return this;` is the one admitted receiver return, axiom A15)". The caller
// claims every call of such a return as an owned frame, so the borrow-
// returning callee is the defect, and the fix rejects it at the return.
//
// `IOrderedEnumerable<T>` (the rev-c218 twin on #9783) is a derived query
// interface that clause 2 keeps "outside the head set at every declared-type-
// keyed boundary", so its return is the announcement table's row 4. Row 4
// admits only a receiver-sourced borrow from an instance method, and K2.4's
// example names the parameter case outright: "`public method Pick(w:
// Widget): Widget => w;   // error (K2.4): a plain return announces the
// receiver, not `w``".
//
// Every rejection row below COMPILED on the base (r30-c1) and, where it ran,
// faulted under ASan; every row is RED on the base. The two controls (a fresh
// query returned through the same heads, disposed exactly once) are ASan +
// LSan clean on both arms: the fix must not reject them, and a regression
// there would be a leak or a double free.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

constexpr const char* kIterNeedle =
    "a borrow may not be returned through the mint-announcing return "
    "`IEnumerable<";
constexpr const char* kOrderedNeedle =
    "a borrow may not be returned through the `IOrderedEnumerable<";

void expectRejected(const JitResult& r, const char* needle) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
}

void expectCleanRun(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "ERROR: AddressSanitizer"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "ERROR: LeakSanitizer"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}

}  // namespace

// The issue's repro, verbatim. Base: prints "30 10 20" and then a
// heap-use-after-free when `s2` and `s` both dispose the one frame.
BEZEL_TEST(ienumerable_borrow_return_9783, issue_repro_parameter_passthrough_rejected) {
    expectRejected(runAot(R"BZL(
module M;
public static class Program
  public static method MakeOrdered(xs: Array<int>): IEnumerable<int> => xs.Where(lambda(x) => true);
  public static method PassThrough(seq: IEnumerable<int>): IEnumerable<int> => seq;
  public static method Main(): int
    var xs: Array<int> := [30, 10, 20];
    var s: IEnumerable<int> := MakeOrdered(xs);
    var s2 := PassThrough(s);
    for var v in s2 do Console.Write($"{v} "); end;
    Console.WriteLine();
    return 0;
  end Main;
end Program;
)BZL"), kIterNeedle);
}

// The rev-c218 temporary-receiver shape (statement-bodied, 200x): the call
// result is the receiver of a LINQ chain, disposed at the statement's end,
// and `e` disposes the same frame again. Base: heap-use-after-free.
BEZEL_TEST(ienumerable_borrow_return_9783, temp_receiver_parameter_return_rejected) {
    expectRejected(runAot(R"BZL(
module M;
public class Program
  static method PassE(o: IEnumerable<int>): IEnumerable<int>
    return o;
  end PassE;
  public static method Main()
    var bad := 0;
    for var i in 0..<200 do
      using var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      var e: IEnumerable<int> := a.Where(lambda(x) => x > 15);
      if PassE(e).Where(lambda(x) => x > 20).First() <> 25 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
  end Main;
end Program;
)BZL"), kIterNeedle);
}

// A borrowed local alias of the parameter is the same borrow (§28.3 *Consuming
// positions*: "a plain alias binding is a borrow of `x`"). Base:
// heap-use-after-free.
BEZEL_TEST(ienumerable_borrow_return_9783, borrowed_local_alias_return_rejected) {
    expectRejected(runAot(R"BZL(
module M;
public static class Program
  public static method P(seq: IEnumerable<int>): IEnumerable<int>
    var t := seq;
    return t;
  end P;
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      var xs: Array<int> := [30, 10, 20];
      var s := xs.Where(lambda(x) => x > 15);
      var n := 0;
      for var v in P(s) do n += v; end;
      if n <> 50 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
)BZL"), kIterNeedle);
}

// The rev-c218 `IOrderedEnumerable<T>` twin (static, row 4: no borrow source
// at all). Base: heap-use-after-free since #9781.
BEZEL_TEST(ienumerable_borrow_return_9783, ordered_static_parameter_return_rejected) {
    expectRejected(runAot(R"BZL(
module M;
public class Program
  static method Pass(o: IOrderedEnumerable<int>): IOrderedEnumerable<int>
    return o;
  end Pass;
  public static method Main()
    var bad := 0;
    for var i in 0..<200 do
      using var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
      if Pass(o).ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
  end Main;
end Program;
)BZL"), kOrderedNeedle);
}

// The same twin on an INSTANCE method: row 4 admits a receiver-sourced
// borrow only, and K2.4 rejects `Pick(w: Widget): Widget => w`. Base:
// heap-use-after-free.
BEZEL_TEST(ienumerable_borrow_return_9783, ordered_instance_parameter_return_rejected) {
    expectRejected(runAot(R"BZL(
module M;
public class H
  public method Pass(o: IOrderedEnumerable<int>): IOrderedEnumerable<int> => o;
end H;
public static class Program
  public static method Main(): int
    var bad := 0;
    using var h := new H();
    for var i in 0..<200 do
      using var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
      if h.Pass(o).ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
)BZL"), kOrderedNeedle);
}

// Clause 6 names "a bare field or property read": a stored frame is
// re-exposed through a property, never an unmarked mint-announcing method
// return. The base admitted this field (its type is not a borrowable owned-
// sink type, so the #3295 stored-view branch never saw it). Base: prints 6,
// then a heap-use-after-free.
BEZEL_TEST(ienumerable_borrow_return_9783, iterable_field_return_rejected) {
    expectRejected(runAot(R"BZL(
module M;
public class Basket
  private _items: IEnumerable<int>;
  public constructor(source: IEnumerable<int>)
    _items := source;
  end constructor;
  public method Items(): IEnumerable<int>
    return _items;
  end Items;
end Basket;
public static class Program
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3];
    using var b := new Basket(xs);
    var n := 0;
    for var v in b.Items() do n += v; end;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL"), kIterNeedle);
}

// CONTROL (base-green): the fresh call result the issue names,
// `MakeOrdered(xs)`, bound by `var`, by `using var` and used as a temporary
// receiver, 200x. Each frame is disposed exactly once: ASan + LSan clean.
BEZEL_TEST(ienumerable_borrow_return_9783, control_fresh_call_result_disposed_once) {
    expectCleanRun(runAotChecked(R"BZL(
module M;
public static class Program
  public static method MakeOrdered(xs: Array<int>): IEnumerable<int> => xs.Where(lambda(x) => x > 15);
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      var xs: Array<int> := [30, 10, 20];
      var s: IEnumerable<int> := MakeOrdered(xs);
      var t := 0;
      for var v in s do t += v; end;
      if t <> 50 then bad += 1; end if;
      using var u := MakeOrdered(xs);
      if u.First() <> 30 then bad += 1; end if;
      if MakeOrdered(xs).Count() <> 2 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
)BZL"), "0\n");
}

// CONTROL (base-green): fresh frames that the rule must keep admitting — a
// local holding a fresh query, a local bound from a fresh call, a forwarded
// mint-announcing call, an `owned` parameter, an iterator body, and a fresh
// `IOrderedEnumerable<T>` query from a static method (#4178's shape).
BEZEL_TEST(ienumerable_borrow_return_9783, control_fresh_and_owned_frames_admitted) {
    expectCleanRun(runAotChecked(R"BZL(
module M;
public static class Program
  public static method G(xs: Array<int>): IEnumerable<int> => xs.Where(lambda(x) => x > 15);
  public static method F1(xs: Array<int>): IEnumerable<int>
    var q := xs.Where(lambda(x) => x > 15);
    return q;
  end F1;
  public static method F2(xs: Array<int>): IEnumerable<int>
    var q: IEnumerable<int> := G(xs);
    return q;
  end F2;
  public static method F3(xs: Array<int>): IEnumerable<int> => F1(xs);
  public static method F4(owned xs: IEnumerable<int>): IEnumerable<int> => xs;
  public static method F5(n: int): IEnumerable<int>
    for var k in 0..<n do yield return k; end;
  end F5;
  public static method Mk(a: Array<int>): owned IOrderedEnumerable<int> => a.OrderByDescending(lambda(x) => x / 10);
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      var xs: Array<int> := [30, 10, 20];
      if F1(xs).Count() <> 2 then bad += 1; end if;
      if F2(xs).Count() <> 2 then bad += 1; end if;
      if F3(xs).Count() <> 2 then bad += 1; end if;
      if F4(G(xs)).Count() <> 2 then bad += 1; end if;
      var t := 0;
      for var v in F5(3) do t += v; end;
      if t <> 3 then bad += 1; end if;
      using var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      if Mk(a).ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
)BZL"), "0\n");
}
