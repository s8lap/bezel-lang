// Codegen -- stdlib section 5 *Ordering* (`IOrderedEnumerable<T>`, `ThenBy`,
// `ThenByDescending`) and section 4.4 *Sorting contract* (1), v0.360; issue
// 9781: `ThenBy` / `ThenByDescending` on a receiver whose static type is the
// NAMED `IOrderedEnumerable<T>` lost the primary ordering, and a parameter of
// that type crashed.
//
// stdlib section 5 declares `ThenBy` on `IOrderedEnumerable<T>` as a SECONDARY
// key: it orders only the elements the query's own keys tie, and section 4.4
// (1) makes the whole chain stable. The ordering is a property of the VALUE,
// so it survives a binding: a local, a parameter, a field, a function's
// return, and a ThenBy whose result is itself named.
//
// What broke:
//   * a named local / field / return holds the query DRAINED into an owning
//     array snapshot, and the drain kept only the sorted elements, so a later
//     ThenBy over the snapshot sorted by its own key alone (repro 1 printed 3
//     where 5 is the answer);
//   * an ordered query passed at an `IOrderedEnumerable<T>` formal crossed the
//     call as the raw lazy node, and the callee dispatched through a vtable
//     slot the node does not have (SIGSEGV at pc 0x2);
//   * a named `IOrderedEnumerable<T>` local had no scope-end disposal (the
//     #2992 guard's `internal:` warning), so the snapshot leaked.
//
// Every expected line is computed by hand from stdlib section 5 / 4.4, never
// read from the compiler. Every row goes through runAotChecked (ASan + LSan;
// `internal:` warnings are fatal), and every row is RED on the base.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectNoLeak(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

}  // namespace

// The issue's repro 1, verbatim: `[5, 3, 5]` ordered descending is
// `[5, 5, 3]`; ThenBy(identity) breaks no tie that changes it, so First is 5.
// The inferred-local twin (`u`) was already correct and stays so.
BEZEL_TEST(thenby_named_ordered_receiver_9781,
           issue_repro_1_named_local_keeps_primary_order_stdlib_5) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3); a.Add(5);
    var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x);
    Console.WriteLine(o.ThenBy(lambda(x) => x).First());
    var u := a.OrderByDescending(lambda(x) => x);
    Console.WriteLine(u.ThenBy(lambda(x) => x).First());
  end Main;
end Program;
)BZL"),
                 "5\n5\n");
}

// The issue's repro 2: a parameter typed `IOrderedEnumerable<int>`. `[5, 3, 5]`
// ordered ascending then by identity is `[3, 5, 5]`; First is 3 (the base
// SEGVs). Both a call-site query and an inferred lazy local are passed.
BEZEL_TEST(thenby_named_ordered_receiver_9781,
           issue_repro_2_parameter_does_not_crash_stdlib_5) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Program
  static method F(o: IOrderedEnumerable<int>): int
    return o.ThenBy(lambda(x) => x).First();
  end F;
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3); a.Add(5);
    Console.WriteLine(F(a.OrderBy(lambda(x) => x)));
    var u := a.OrderByDescending(lambda(x) => x);
    Console.WriteLine(F(u));
  end Main;
end Program;
)BZL"),
                 "3\n5\n");
}

// A named local whose primary key TIES: `[12, 25, 21, 18]` by `x / 10`
// descending is groups {25, 21} then {12, 18} (each in source order, 4.4 (1));
// ThenBy(x) orders inside each group: 21 25 12 18. The base printed the plain
// ascending sort 12 18 21 25. ThenByDescending over the SAME snapshot gives
// 25 21 18 12 (the snapshot is re-iterable).
BEZEL_TEST(thenby_named_ordered_receiver_9781,
           named_local_thenby_and_thenbydescending_stdlib_5_4_4) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
    using var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
    for var v in o.ThenBy(lambda(x) => x) do Console.Write($"{v} "); end;
    Console.WriteLine();
    for var v in o.ThenByDescending(lambda(x) => x) do Console.Write($"{v} "); end;
    Console.WriteLine();
  end Main;
end Program;
)BZL"),
                 "21 25 12 18 \n25 21 18 12 \n");
}

// A function RETURN typed `IOrderedEnumerable<int>`, used directly as the
// receiver: ThenBy(x) over groups {25, 21}, {12, 18} is 21 25 12 18, so First
// is 21 and Last is 18 (the base gave 12 and 25).
BEZEL_TEST(thenby_named_ordered_receiver_9781,
           function_return_receiver_stdlib_5) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Program
  static method Mk(a: Array<int>): owned IOrderedEnumerable<int>
    return a.OrderByDescending(lambda(x) => x / 10);
  end Mk;
  public static method Main()
    var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
    Console.WriteLine(Mk(a).ThenBy(lambda(x) => x).First());
    Console.WriteLine(Mk(a).ThenBy(lambda(x) => x).Last());
  end Main;
end Program;
)BZL"),
                 "21\n18\n");
}

// An `owned` FIELD typed `IOrderedEnumerable<int>`: same groups, First of
// ThenBy(x) is 21 (the base gave 12).
BEZEL_TEST(thenby_named_ordered_receiver_9781, owned_field_receiver_stdlib_5) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Holder
  public owned o: IOrderedEnumerable<int>;
  public constructor(a: Array<int>)
    this.o := a.OrderByDescending(lambda(x) => x / 10);
  end constructor;
end Holder;
public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
    using var h := new Holder(a);
    Console.WriteLine(h.o.ThenBy(lambda(x) => x).First());
  end Main;
end Program;
)BZL"),
                 "21\n");
}

// A ThenBy CHAIN of two over a named receiver, and the same chain with the
// middle ThenBy itself NAMED. `[12, 25, 21, 18, 15, 14]` by `x / 10` is
// {12, 18, 15, 14}, {25, 21}; then by `x mod 2`: {12, 18, 14}, {15}, {25, 21};
// then by x descending: 18 14 12 15 25 21. (The base gave 18 14 12 25 21 15
// and 25 21 18 15 14 12.)
BEZEL_TEST(thenby_named_ordered_receiver_9781,
           thenby_chain_of_two_and_named_thenby_stdlib_5_4_4) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18); a.Add(15); a.Add(14);
    using var o: IOrderedEnumerable<int> := a.OrderBy(lambda(x) => x / 10);
    for var v in o.ThenBy(lambda(x) => x mod 2).ThenByDescending(lambda(x) => x) do
      Console.Write($"{v} ");
    end;
    Console.WriteLine();
    using var o2: IOrderedEnumerable<int> := o.ThenBy(lambda(x) => x mod 2);
    for var v in o2.ThenByDescending(lambda(x) => x) do Console.Write($"{v} "); end;
    Console.WriteLine();
  end Main;
end Program;
)BZL"),
                 "18 14 12 15 25 21 \n18 14 12 15 25 21 \n");
}

// The ownership net: every spelling above, 200 times, under ASan + LSan. The
// snapshot's recorded order, its array and its wrapper are each freed exactly
// once (no leak, no double free on the parameter's caller-owned temporary).
BEZEL_TEST(thenby_named_ordered_receiver_9781,
           every_spelling_200x_asan_clean_stdlib_5_28_3) {
    expectNoLeak(runAotChecked(R"BZL(
module Conf;
public class Holder
  public owned o: IOrderedEnumerable<int>;
  public constructor(a: Array<int>)
    this.o := a.OrderByDescending(lambda(x) => x / 10);
  end constructor;
end Holder;
public class Program
  static method F(o: IOrderedEnumerable<int>): int
    return o.ThenBy(lambda(x) => x).First();
  end F;
  static method Mk(a: Array<int>): owned IOrderedEnumerable<int>
    return a.OrderByDescending(lambda(x) => x / 10);
  end Mk;
  public static method Main()
    var bad := 0;
    for var i in 0..<200 do
      using var a := new Array<int>(); a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      using var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
      if o.ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
      if o.ThenByDescending(lambda(x) => x).Last() <> 12 then bad += 1; end if;
      if F(a.OrderByDescending(lambda(x) => x / 10)) <> 21 then bad += 1; end if;
      var u := a.OrderByDescending(lambda(x) => x / 10);
      if F(u) <> 21 then bad += 1; end if;
      if Mk(a).ThenBy(lambda(x) => x).Last() <> 18 then bad += 1; end if;
      if Mk(a).ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
      using var h := new Holder(a);
      if h.o.ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
      using var o2: IOrderedEnumerable<int> := o.ThenBy(lambda(x) => x mod 2);
      if o2.ThenByDescending(lambda(x) => x).First() <> 25 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
  end Main;
end Program;
)BZL"),
                 "0\n");
}
