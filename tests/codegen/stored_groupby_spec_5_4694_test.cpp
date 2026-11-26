// Milestone step 1 (spec-derived tests first) for ergonomics feature F5, #4694:
// a `GroupBy` result STORED in a variable (`var` / `using var` / annotated) and
// then iterated, re-iterated, passed or queried. EXPECTED RED on r30-c1, where
// every stored shape is refused by the #4694 gate ("a GroupBy(...) result
// cannot be stored in a variable yet ...").
//
// Spec (all at v0.360):
//   stdlib §5 "`GroupBy` semantics (single-consumption scoping)"  — lazy until
//     the first enumeration then materializes fully; first-occurrence key
//     order; source order inside a group; single-consumption binds to the OUTER
//     sequence only; each `IGrouping<TKey, T>` is a materialized, re-enumerable
//     collection that stays valid after the outer sequence advances; at a class
//     element type its buffer holds BORROWS of the source's own elements;
//   stdlib §5 `GroupBy<TKey>(key: (T) -> TKey): IEnumerable<IGrouping<TKey, T>>`
//     and `IGrouping<TKey, T>: IEnumerable<T>` with `readonly property Key`;
//   stdlib §5 "Callback retention" — the key selector is retained by the
//     returned query value until enumeration;
//   language spec §29.11 (multiple enumeration): a lazy query is
//     single-consumption; the three consumption points (enumeration or
//     terminal, a further deferred operator, passing as an `IEnumerable<T>`
//     argument); the static error where visible, the run-time
//     `InvalidOperationException` in a plain `IEnumerable<T>` parameter;
//   language spec §27.5 (captured variables are a shared mutable cell);
//   language spec §28.11 (element-slot policy: a borrowing collection's slots
//     are borrows) and §28.10 (`using var`).
//
// Rows derive their expected value from the spec sentence, never from the
// compiler. Reject rows assert the §29.11 diagnostic names the consumed
// binding and the `.ToArray()` remedy, and (so the gate's own message cannot
// satisfy them) that the diagnostic is NOT the #4694 "cannot be stored" gate.
//
// See the commit body for the sentence-to-row table, the per-row RED mode on
// r30-c1, the corpus candidates and the open spec questions.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string stripTrailingNewline(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

void reportMismatch(const JitResult& r, const std::string& expected,
                    const std::string& got) {
    bezel::test::currentTestFailed() = true;
    std::cout << "    stdout mismatch\n    expected:\n" << expected
              << "\n    actual:\n" << got << "\n";
    for (const auto& d : r.diagnostics.diagnostics())
        std::cout << "    diagnostic: " << d.message << "\n";
}

// Compile + run through the real AOT driver; exit 0 and exactly `expected`.
void expectStdout(const std::string& program, const std::string& expected) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    const std::string got = stripTrailingNewline(r.stdoutText);
    if (got != expected) reportMismatch(r, expected, got);
}

// Same, through the AOT + ASan/LSan oracle (ownership rows).
void expectStdoutChecked(const std::string& program,
                         const std::string& expected) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    const std::string got = stripTrailingNewline(r.stdoutText);
    if (got != expected) reportMismatch(r, expected, got);
}

// The program must be REJECTED by the front end, and the diagnostics must (a)
// contain every `needles` entry and (b) NOT contain the #4694 gate's text.
void expectRejectedNaming(const std::string& program,
                          const std::vector<std::string>& needles) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "cannot be stored in a variable"));
    for (const auto& n : needles) {
        if (!bezel::test::diagnosticMessageContains(r, n.c_str())) {
            bezel::test::currentTestFailed() = true;
            std::cout << "    missing diagnostic needle: " << n << "\n";
            for (const auto& d : r.diagnostics.diagnostics())
                std::cout << "    diagnostic: " << d.message << "\n";
        }
    }
}

}  // namespace

// ===========================================================================
// stdlib §5 `GroupBy` semantics: order of groups and of elements, per binding
// form (`var`, `using var`, annotated with the declared return type).
// ===========================================================================

// stdlib §5: "Groups appear in first-occurrence-of-key order; elements within a
// group in source order." Source [3,1,4,1,5,9,2,6] keyed `x mod 2`: key 1 is
// met first (3), so its group comes first: 3 1 1 5 9; then key 0: 4 2 6.
BEZEL_TEST(codegen_f5_stored_groupby, var_binding_group_and_element_order_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [3, 1, 4, 1, 5, 9, 2, 6];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    for var g in groups do
      var line := $"{g.Key}:";
      for var el in g do
        line := $"{line} {el}";
      end;
      Console.WriteLine(line);
    end;
  end Main;
end Program;
)BZL",
                 "1: 3 1 1 5 9\n0: 4 2 6");
}

// §28.10 `using var` binding of the same call: same order. String keys
// (hashable, stdlib §5 `where TKey: hashable`) and string elements: "short"
// (apple) is met first, then "long" (avocado banana blueberry cherry).
BEZEL_TEST(codegen_f5_stored_groupby, using_var_binding_string_keys_order_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var words: Array<string> := ["apple", "avocado", "banana", "blueberry", "cherry"];
    using var groups := words.GroupBy(lambda(w) => (if w.Length > 5 then "long" else "short"));
    for var g in groups do
      var line := $"{g.Key}:";
      for var el in g do
        line := $"{line} {el}";
      end;
      Console.WriteLine(line);
    end;
  end Main;
end Program;
)BZL",
                 "short: apple\nlong: avocado banana blueberry cherry");
}

// The declared return type is the binding's annotation:
// `IEnumerable<IGrouping<TKey, T>>` (stdlib §5 signature). Keys in
// first-occurrence order for [2,4,1,6,3]: 0 (from 2) then 1.
BEZEL_TEST(codegen_f5_stored_groupby, annotated_binding_declared_return_type_spec_5_signature) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [2, 4, 1, 6, 3];
    using var groups: IEnumerable<IGrouping<int, int>> := xs.GroupBy(lambda(x) => x mod 2);
    for var g in groups do
      Console.WriteLine($"key {g.Key} has {g.Count()}");
    end;
  end Main;
end Program;
)BZL",
                 "key 0 has 3\nkey 1 has 2");
}

// ===========================================================================
// Laziness and materialization: stdlib §5 "lazy until its first enumeration,
// then materializes fully"; "Callback retention"; spec §27.5 shared cells.
// ===========================================================================

// stdlib §5: lazy until the first enumeration (0 key-selector calls while
// stored), then it "materializes fully -- no complete group can exist before
// the source is exhausted": by the time the FIRST group is handed to the loop
// body every one of the 4 elements has been keyed.
BEZEL_TEST(codegen_f5_stored_groupby, lazy_until_first_enumeration_then_fully_materialized_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4];
    var calls := 0;
    using var groups := xs.GroupBy(lambda(x: int): int => do
      calls := calls + 1;
      return x mod 2;
    end);
    Console.WriteLine($"stored: {calls}");
    var atFirstGroup := -1;
    for var g in groups do
      if atFirstGroup < 0 then
        atFirstGroup := calls;
      end;
    end;
    Console.WriteLine($"at first group: {atFirstGroup}");
    Console.WriteLine($"after loop: {calls}");
  end Main;
end Program;
)BZL",
                 "stored: 0\nat first group: 4\nafter loop: 4");
}

// stdlib §5 "lazy until its first enumeration": a stored query that is never
// enumerated never runs its key selector (and still disposes cleanly).
BEZEL_TEST(codegen_f5_stored_groupby, never_enumerated_runs_no_key_selector_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4];
    var calls := 0;
    using var groups := xs.GroupBy(lambda(x: int): int => do
      calls := calls + 1;
      return x mod 2;
    end);
    Console.WriteLine($"calls: {calls}");
  end Main;
end Program;
)BZL",
                 "calls: 0");
}

// stdlib §5 "Callback retention": the key selector is retained by the query
// value until enumeration, and spec §27.5: a captured variable is a shared
// mutable cell. The selector therefore reads `m` as it is at the first
// enumeration (3), not as it was at the store (2): keys 1,2,0 => 3 groups.
BEZEL_TEST(codegen_f5_stored_groupby, key_selector_reads_captured_cell_at_enumeration_spec_5_callback_retention) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5, 6];
    var m := 2;
    using var groups := xs.GroupBy(lambda(x: int): int => x mod m);
    m := 3;
    Console.WriteLine($"groups: {groups.Count()}");
  end Main;
end Program;
)BZL",
                 "groups: 3");
}

// ===========================================================================
// Each group: a materialized, re-enumerable collection.
// ===========================================================================

// stdlib §5: "`g.Count()` followed by `g.Average(...)` is defined and reads the
// buffer twice"; and the group is re-enumerable (two `for` loops). Groups of
// [2,4,6,3] by `x mod 2`: key 0 = {2,4,6} (count 3, average 4), key 1 = {3}.
BEZEL_TEST(codegen_f5_stored_groupby, group_is_reenumerable_count_then_average_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [2, 4, 6, 3];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    for var g in groups do
      var n := g.Count();
      var avg := int(g.Average(lambda(x) => x));
      var first := 0;
      for var el in g do
        first := first + el;
      end;
      var second := 0;
      for var el in g do
        second := second + el;
      end;
      Console.WriteLine($"key {g.Key}: count={n} avg={avg} sum1={first} sum2={second}");
    end;
  end Main;
end Program;
)BZL",
                 "key 0: count=3 avg=4 sum1=12 sum2=12\nkey 1: count=1 avg=3 sum1=3 sum2=3");
}

// stdlib §5: each grouping "remains valid after the outer sequence advances
// past it". `ToArray()` of the stored outer sequence advances it past EVERY
// group; reading each group afterwards is defined.
BEZEL_TEST(codegen_f5_stored_groupby, groups_valid_after_outer_sequence_fully_advanced_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    using var all := groups.ToArray();
    Console.WriteLine($"groups: {all.Count}");
    for var g in all do
      var line := $"{g.Key}:";
      for var el in g do
        line := $"{line} {el}";
      end;
      Console.WriteLine(line);
    end;
  end Main;
end Program;
)BZL",
                 "groups: 2\n1: 1 3 5\n0: 2 4");
}

// A stored group-level query: `g` is an `IEnumerable<T>` (stdlib §5
// `IGrouping<TKey, T>: IEnumerable<T>`), so `g.Where(...)` is a lazy query of
// its own and may itself be stored (spec §29.11). Group {1,3,5} keyed 1 then
// {2,4} keyed 0; keep elements > 2.
BEZEL_TEST(codegen_f5_stored_groupby, stored_group_level_query_inside_stored_loop_spec_5_igrouping) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    for var g in groups do
      using var big := g.Where(lambda(x) => x > 2);
      Console.WriteLine($"key {g.Key}: {big.Count()} above 2");
    end;
  end Main;
end Program;
)BZL",
                 "key 1: 2 above 2\nkey 0: 1 above 2");
}

// ===========================================================================
// Operators applied to the stored result (stdlib §5 over `IEnumerable<T>` with
// T = IGrouping<TKey, U>): each terminal is a spec §29.11 consumption point 1.
// ===========================================================================

BEZEL_TEST(codegen_f5_stored_groupby, stored_count_terminal_spec_5_and_29_11) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5];
    var groups := xs.GroupBy(lambda(x) => x mod 3);
    Console.WriteLine($"count={groups.Count()}");
  end Main;
end Program;
)BZL",
                 "count=3");
}

BEZEL_TEST(codegen_f5_stored_groupby, stored_any_terminal_spec_5_and_29_11) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    Console.WriteLine($"any={groups.Any()}");
  end Main;
end Program;
)BZL",
                 "any=true");
}

// `First()` yields the first group in first-occurrence order (stdlib §5);
// [5,2,7] keyed `x mod 2`: key 1 first, with elements 5 and 7.
BEZEL_TEST(codegen_f5_stored_groupby, stored_first_terminal_returns_first_group_spec_5_groupby_semantics) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [5, 2, 7];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    var f := groups.First();
    Console.WriteLine($"first key={f.Key} count={f.Count()}");
  end Main;
end Program;
)BZL",
                 "first key=1 count=2");
}

// `ToArray()` materializes the outer sequence: `owned Array<IGrouping<TKey,T>>`.
BEZEL_TEST(codegen_f5_stored_groupby, stored_toarray_terminal_spec_5_materialization) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5, 6];
    var groups := xs.GroupBy(lambda(x) => x mod 3);
    using var all := groups.ToArray();
    Console.WriteLine($"arrays={all.Count}");
  end Main;
end Program;
)BZL",
                 "arrays=3");
}

// Lazy operators on the stored result (callback-taking operators, stdlib §5).
// `Select` projects the group key; first-occurrence order of [3,1,4,1,5,9] by
// `x mod 3` is keys 0 (3), 1 (1), 2 (5): 0 1 2.
BEZEL_TEST(codegen_f5_stored_groupby, stored_select_over_groups_spec_5_projection) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [3, 1, 4, 1, 5, 9];
    var groups := xs.GroupBy(lambda(x) => x mod 3);
    using var keys := groups.Select(lambda(g) => g.Key);
    var line := "keys:";
    for var k in keys do
      line := $"{line} {k}";
    end;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
                 "keys: 0 1 2");
}

// The chain the #4694 marker names: a binding of `xs.GroupBy(...).Where(...)`.
// Groups of [1,2,3,4,5] by `x mod 2`: key 1 {1,3,5}, key 0 {2,4}; keep groups
// with more than two elements: only key 1.
BEZEL_TEST(codegen_f5_stored_groupby, stored_where_chain_over_groups_spec_5_filtering) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5];
    var big := xs.GroupBy(lambda(x) => x mod 2).Where(lambda(g) => g.Count() > 2);
    for var g in big do
      Console.WriteLine($"key {g.Key} count {g.Count()}");
    end;
  end Main;
end Program;
)BZL",
                 "key 1 count 3");
}

// `OrderBy` over the stored groups (stdlib §5 Ordering; `Key: int` is
// IComparable): ascending key puts key 0 before key 1, the reverse of the
// first-occurrence order of [3,1,4].
BEZEL_TEST(codegen_f5_stored_groupby, stored_orderby_over_groups_spec_5_ordering) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [3, 1, 4];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    using var sorted := groups.OrderBy(lambda(g) => g.Key);
    for var g in sorted do
      Console.WriteLine($"key {g.Key} count {g.Count()}");
    end;
  end Main;
end Program;
)BZL",
                 "key 0 count 1\nkey 1 count 2");
}

// ===========================================================================
// Passing the stored result (spec §29.11 consumption point 3; stdlib §5's
// declared return type as the parameter type).
// ===========================================================================

// §29.11 point 3: passing the query as an `IEnumerable<T>` argument transfers
// the single-enumeration right to the callee. The parameter's type is the
// declared return type `IEnumerable<IGrouping<int, int>>`.
BEZEL_TEST(codegen_f5_stored_groupby, pass_stored_result_as_declared_return_type_spec_29_11_point_3) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Describe(gs: IEnumerable<IGrouping<int, int>>): int
    var total := 0;
    for var g in gs do
      Console.WriteLine($"key {g.Key}: {g.Count()}");
      total := total + g.Count();
    end;
    return total;
  end Describe;

  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    Console.WriteLine($"total={Describe(groups)}");
  end Main;
end Program;
)BZL",
                 "key 1: 3\nkey 0: 2\ntotal=5");
}

// The same parameter, fed the `GroupBy` call itself rather than a binding:
// §29.11 point 3 (passing the query as an `IEnumerable<T>` argument) over
// stdlib §5's declared return type. The #4694 marker lists only the `for` and
// terminal-operator forms as "consumed where it is written"; the argument form
// is the third consumption point and has no stored binding at all.
BEZEL_TEST(codegen_f5_stored_groupby, pass_groupby_call_as_declared_return_type_argument_spec_29_11_point_3) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Describe(gs: IEnumerable<IGrouping<int, int>>): int
    var total := 0;
    for var g in gs do
      Console.WriteLine($"key {g.Key}: {g.Count()}");
      total := total + g.Count();
    end;
    return total;
  end Describe;

  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4, 5];
    Console.WriteLine($"total={Describe(xs.GroupBy(lambda(x) => x mod 2))}");
  end Main;
end Program;
)BZL",
                 "key 1: 3\nkey 0: 2\ntotal=5");
}

// §29.11 (the `Twice` example): inside a callee a plain `IEnumerable<T>`
// parameter is statically untracked, so a second enumeration is the run-time
// `InvalidOperationException`. The first pass completes (prints `pass 2`), the
// second raises at its enumeration.
BEZEL_TEST(codegen_f5_stored_groupby, untracked_callee_second_enumeration_raises_spec_29_11_twice_example) {
    expectStdout(R"BZL(
module Rows;

public class Program
  public static method Total(gs: IEnumerable<IGrouping<int, int>>): int
    var n := 0;
    for var g in gs do
      n := n + 1;
    end;
    Console.WriteLine($"pass {n}");
    return n;
  end Total;

  public static method Twice(gs: IEnumerable<IGrouping<int, int>>): int => Total(gs) + Total(gs);

  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4];
    var groups := xs.GroupBy(lambda(x) => x mod 2);
    try
      Console.WriteLine($"twice={Twice(groups)}");
    catch
      var e: InvalidOperationException => Console.WriteLine("InvalidOperationException")
    end try;
  end Main;
end Program;
)BZL",
                 "pass 2\nInvalidOperationException");
}

// ===========================================================================
// Single consumption of the OUTER sequence (spec §29.11): the static errors.
// Each names the consumed binding and the `.ToArray()` remedy.
// ===========================================================================

// §29.11 point 1: a second `for` over the stored result is "a compile error
// where the flow analysis can see it statically (the diagnostic points to
// `.ToArray()`)".
BEZEL_TEST(codegen_f5_stored_groupby, reject_second_for_over_stored_result_spec_29_11) {
    expectRejectedNaming(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var grp_once := xs.GroupBy(lambda(x) => x mod 2);
    for var g in grp_once do
      Console.WriteLine(g.Key);
    end;
    for var g in grp_once do
      Console.WriteLine(g.Key);
    end;
  end Main;
end Program;
)BZL",
                         {"grp_once", ".ToArray()"});
}

// §29.11 point 1: a terminal operator (`Count`) spends the right; a later `for`
// is the static error.
BEZEL_TEST(codegen_f5_stored_groupby, reject_for_after_terminal_over_stored_result_spec_29_11) {
    expectRejectedNaming(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var grp_term := xs.GroupBy(lambda(x) => x mod 2);
    Console.WriteLine(grp_term.Count());
    for var g in grp_term do
      Console.WriteLine(g.Key);
    end;
  end Main;
end Program;
)BZL",
                         {"grp_term", ".ToArray()"});
}

// §29.11 point 2: `var q2 := q.Select(f)` spends `q`; using `q` afterwards as a
// query is the static error.
BEZEL_TEST(codegen_f5_stored_groupby, reject_use_after_further_deferred_operator_spec_29_11_point_2) {
    expectRejectedNaming(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var grp_spent := xs.GroupBy(lambda(x) => x mod 2);
    var keys := grp_spent.Select(lambda(g) => g.Key);
    for var k in keys do
      Console.WriteLine(k);
    end;
    for var g in grp_spent do
      Console.WriteLine(g.Key);
    end;
  end Main;
end Program;
)BZL",
                         {"grp_spent", ".ToArray()"});
}

// §29.11 point 3: passing the query as an `IEnumerable<T>` argument transfers
// the right to the callee; the caller's later `for` is the static error.
BEZEL_TEST(codegen_f5_stored_groupby, reject_use_after_passing_as_argument_spec_29_11_point_3) {
    expectRejectedNaming(R"BZL(
module Rows;

public class Program
  public static method Take(gs: IEnumerable<IGrouping<int, int>>): int => gs.Count();

  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var grp_passed := xs.GroupBy(lambda(x) => x mod 2);
    Console.WriteLine(Take(grp_passed));
    for var g in grp_passed do
      Console.WriteLine(g.Key);
    end;
  end Main;
end Program;
)BZL",
                         {"grp_passed", ".ToArray()"});
}

// stdlib §5: GroupBy's "§29.11 consumption of the source" and §29.11 point 2:
// applying a deferred operator (`GroupBy`) to a bound lazy query spends that
// query's binding; enumerating the source binding afterwards is the static
// error. (The grouped result itself is stored and well-formed.)
BEZEL_TEST(codegen_f5_stored_groupby, reject_source_query_use_after_groupby_applied_spec_29_11_point_2) {
    expectRejectedNaming(R"BZL(
module Rows;

public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3, 4];
    var src_spent := xs.Where(lambda(x) => x > 1);
    using var groups := src_spent.GroupBy(lambda(x) => x mod 2);
    for var g in groups do
      Console.WriteLine(g.Key);
    end;
    for var x in src_spent do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
)BZL",
                         {"src_spent", ".ToArray()"});
}

// ===========================================================================
// Ownership of a stored grouping (stdlib §5: the buffer holds BORROWS of the
// source's elements at a class element type, §28.11; the grouping survives the
// outer sequence; its elements only as long as their own owner).
// Checked rows (AOT + ASan/LSan): a double free, a leak or a use after free
// would flip `ran`.
// ===========================================================================

// The group buffer holds borrows, not copies: a write through a group element
// is visible in the source's own element. Owned source (`OwningArray<Item>`);
// the grouping is stored, iterated, and dropped before the source's owner.
BEZEL_TEST(codegen_f5_stored_groupby, group_elements_are_the_sources_own_elements_owned_source_spec_5_and_28_11) {
    expectStdoutChecked(R"BZL(
module Rows;

public class Item
  public property Kind: int;
  public property Hits: int;

  public constructor(kind: int)
    Kind := kind;
    Hits := 0;
  end constructor;
end Item;

public class Program
  public static method Main()
    using var items := new OwningArray<Item>();
    items.Add(new Item(1));
    items.Add(new Item(2));
    items.Add(new Item(1));
    var groups := items.GroupBy(lambda(i) => i.Kind);
    for var g in groups do
      for var el in g do
        el.Hits := el.Hits + 10;
      end;
    end;
    var line := "hits:";
    for var item in items do
      line := $"{line} {item.Hits}";
    end;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
                      "hits: 10 10 10");
}

// Same with a BORROWED source: an `Array<Item>` whose slots borrow items that
// two `using var` locals own. The write through the group lands on those
// locals (the borrow's referent), and every owner disposes its item once.
BEZEL_TEST(codegen_f5_stored_groupby, group_elements_are_the_sources_own_elements_borrowed_source_spec_5_and_28_11) {
    expectStdoutChecked(R"BZL(
module Rows;

public class Item
  public property Kind: int;
  public property Hits: int;

  public constructor(kind: int)
    Kind := kind;
    Hits := 0;
  end constructor;
end Item;

public class Program
  public static method Main()
    using var a := new Item(1);
    using var b := new Item(2);
    using var c := new Item(1);
    using var view := new Array<Item>();
    view.Add(a);
    view.Add(b);
    view.Add(c);
    using var groups := view.GroupBy(lambda(i) => i.Kind);
    for var g in groups do
      for var el in g do
        el.Hits := el.Hits + g.Count();
      end;
    end;
    Console.WriteLine($"a={a.Hits} b={b.Hits} c={c.Hits}");
  end Main;
end Program;
)BZL",
                      "a=2 b=1 c=2");
}

// Disposal of the stored grouping over an owning source, looped so a leak or a
// double dispose of the grouping buffer or of the source's elements cannot hide
// in sanitizer noise. Each pass builds, stores, enumerates and drops; the
// observable total pins that every pass enumerated both groups.
BEZEL_TEST(codegen_f5_stored_groupby, stored_grouping_over_owning_source_disposes_once_looped_spec_5_and_28_10) {
    expectStdoutChecked(R"BZL(
module Rows;

public class Item
  public property Kind: int;

  public constructor(kind: int)
    Kind := kind;
  end constructor;
end Item;

public class Program
  private static method Pass(): int
    using var items := new OwningArray<Item>();
    items.Add(new Item(1));
    items.Add(new Item(2));
    items.Add(new Item(1));
    using var groups := items.GroupBy(lambda(i) => i.Kind);
    var seen := 0;
    for var g in groups do
      seen := seen + g.Count();
    end;
    return seen;
  end Pass;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      total := total + Pass();
    end;
    Console.WriteLine($"total={total}");
  end Main;
end Program;
)BZL",
                      "total=600");
}
