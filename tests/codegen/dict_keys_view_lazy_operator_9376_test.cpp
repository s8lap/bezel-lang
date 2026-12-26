// Regression rows for #9376: a lazy operator over a Dictionary `Keys` view
// leaked the view's snapshot on every read.
//
// DOCUMENTS (v0.360): stdlib §4.8 (`Keys` is the table's keys, in insertion
// order), stdlib §4.9 ("The view objects are owned by the collection and
// handed out as receiver-sourced borrows ... they stay valid while the
// collection lives"), stdlib §5 (the lazy operators and `GroupBy`), spec
// §28.9 / §28.11 (every runtime-managed value is released exactly once) and
// §29.11 (a stored query is consumed once).
//
// THE DEFECT. `d.Keys.Take(1)` (and Where / Select / Skip / Concat / Union /
// GroupBy / SelectMany over a Keys source) built a FRESH `Array<K>` snapshot
// of the keys and wrapped it with a BORROWING lazy source. Nothing owned the
// snapshot, so each read leaked its 96-byte `bz_array_t` header, its store,
// one decoded string per Key and (for a string K) the raw key copies and
// spines `bz_dict_keys_str` returned. Two earlier fixes made the lazy
// pipeline the snapshot's only owner and released the strings at its
// dispose; that turned the leak into use-after-frees for every consumer that
// passes a source string through (ToArray retains AFTER the dispose; a
// grouping, Concat, Union or SelectMany copies the slot). Those shapes are
// the print-the-elements rows below.
//
// THE ORACLE. Every row runs under `runAotChecked` (generated-code
// ASan/LSan), so a leaked snapshot or a use-after-free fails it, and asserts
// the stdout stdlib §4.8 / §5 decide (insertion order; `Union` / `Distinct`
// keep first occurrences; `GroupBy` groups in first-key order). The leak rows
// read a view 200 times. Every row except the one named CONTROL fails on the
// pre-fix compiler.
//
// NOT HERE: an identity `Select(lambda(x) => x)` over a string source
// over-retains each element on ANY source, Array included (#9501), and a
// SelectMany selector that returns a fresh collection leaks it (#7184), so
// review probes m1, m2, m7 and m8 still report those leaks; their
// pass-through shapes without those two defects are rows c1/c2/c7/c8.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

void expectOutChecked(const std::string& src, const std::string& want) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}

}  // namespace


// The issue's own repro: `for k in d.Keys.Take(1)` over a one-key table, read 200
// times. Pre-fix each read leaked one snapshot (header, store, the decoded Key).
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_4_9_take_over_keys_view_issue_repro_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    using var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var i in 0..<200 do
      for var k in d.Keys.Take(1) do if i = 199 then Console.WriteLine(k); end; end;
    end;
  end Main;
end Program;
)", "a\n");
}

// `Where` over a fresh table's `Keys`, 200 tables. Sum of the matched Key
// lengths is 200 x (2 + 3) = 1000.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_4_9_where_over_keys_view_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var n := 0;
    for var i in 0..<200 do
      using var d := new Dictionary<string, int>();
      d["a"] := 1; d["bb"] := 2; d["ccc"] := 3;
      for var k in d.Keys.Where(lambda(x) => x.Length > 1) do n := n + k.Length; if i = 199 then Console.WriteLine(k); end; end;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)", "bb\nccc\n1000\n");
}

// `Skip(1)` over `Keys`: the Keys after the first in insertion order (stdlib §4.8).
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_4_9_skip_over_keys_view_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var i in 0..<200 do
      using var d := new Dictionary<string, int>();
      d["a"] := 1; d["bb"] := 2; d["ccc"] := 3;
      for var k in d.Keys.Skip(1) do if i = 199 then Console.WriteLine(k); end; end;
    end;
  end Main;
end Program;
)", "bb\nccc\n");
}

// `Select` projecting each Key's `Length` (4 Keys: 5 + 4 + 5 + 5 = 19).
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_4_9_select_projection_over_keys_view_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    var n := 0;
    for var s in d.Keys.Select(lambda(x) => x.Length) do n := n + s; end;
    if j = 199 then Console.WriteLine(n); end;
    end;
  end Main;
end Program;
)", "19\n");
}

// The issue's OwningDictionary<string, Box> spelling (`k1.bzl`): Take and Where.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_4_9_take_where_over_owning_dictionary_keys_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Box
  public N: int := 5;
  public constructor() end constructor;
end Box;
public class Program
  public static method Main()
    for var i in 0..<200 do
      using var d := new OwningDictionary<string, Box>();
      d.Add("a", new Box());
      d.Add("bb", new Box());
      for var k in d.Keys.Take(1) do if i = 199 then Console.WriteLine(k); end; end;
      for var k in d.Keys.Where(lambda(x) => x.Length > 1) do if i = 199 then Console.WriteLine(k); end; end;
    end;
  end Main;
end Program;
)", "a\nbb\n");
}

// Review probe m3: `GroupBy` over `Keys`, each grouping's elements printed. A
// grouping's elements are copies of the view's slots, so they must stay valid
// for the whole loop and be released once, with the table.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_groupby_over_keys_view_prints_groups_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    for var g in d.Keys.GroupBy(lambda(x) => x.Length) do
      if j = 199 then Console.WriteLine(g.Key); for var s in g do Console.WriteLine(s); end; end;
    end;
    end;
  end Main;
end Program;
)", "5\nalpha\ngamma\ndelta\n4\nbeta\n");
}

// Review probe m4: `GroupBy` over the `Concat` of two tables' `Keys` views.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_groupby_over_concat_of_two_keys_views_prints_groups_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    for var g in d.Keys.Concat(e.Keys).GroupBy(lambda(x) => x.Length) do
      if j = 199 then Console.WriteLine(g.Key); for var s in g do Console.WriteLine(s); end; end;
    end;
    end;
  end Main;
end Program;
)", "5\nalpha\ngamma\ndelta\nalpha\n4\nbeta\n1\nx\n");
}

// Review probe m1's pass-through shape: `d.Keys.Concat(e.Keys).ToArray()`.
// The ToArray result's strings are the views' own (the drain retains them after
// the pipeline's dispose), so they must outlive the dispose.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_concat_of_two_keys_views_to_array_prints_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    using var u := d.Keys.Concat(e.Keys).ToArray();
    if j = 199 then for var s in u do Console.WriteLine(s); end; end;
    end;
  end Main;
end Program;
)", "alpha\nbeta\ngamma\ndelta\nx\nalpha\n");
}

// Review probe m2's pass-through shape, the filtered view on the left.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_where_concat_keys_views_to_array_prints_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    using var u := e.Keys.Where(lambda(x) => x.Length > 0).Concat(d.Keys).ToArray();
    if j = 199 then for var s in u do Console.WriteLine(s); end; end;
    end;
  end Main;
end Program;
)", "x\nalpha\nalpha\nbeta\ngamma\ndelta\n");
}

// Review probe m7's pass-through shape: `Union` keeps the first occurrence of
// `alpha` (stdlib §5) and drops the second.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_union_of_keys_view_and_filtered_keys_view_prints_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    using var u := d.Keys.Union(e.Keys.Where(lambda(x) => x.Length > 0)).ToArray();
    if j = 199 then for var s in u do Console.WriteLine(s); end; end;
    end;
  end Main;
end Program;
)", "alpha\nbeta\ngamma\ndelta\nx\n");
}

// Review probe m8's pass-through shapes: a `SelectMany` whose source is a Keys
// view and whose selector borrows a named array, and a Concat of two views.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_selectmany_and_concat_over_keys_views_prints_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    using var names := new Array<string>();
    names.Add("n" + j.ToString());
    using var u := d.Keys.Take(2).SelectMany(lambda(k) => names).ToArray();
    using var w := e.Keys.Concat(d.Keys.Skip(3)).ToArray();
    if j = 199 then for var s in u do Console.WriteLine(s); end; for var s in w do Console.WriteLine(s); end; end;
    end;
  end Main;
end Program;
)", "n199\nn199\nx\nalpha\ndelta\n");
}

// `Union` of two views to an array, and a `for` over `Distinct` of their Concat.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_union_and_distinct_concat_over_keys_views_prints_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    using var u := d.Keys.Union(e.Keys).ToArray();
    for var s in d.Keys.Concat(e.Keys).Distinct() do if j = 199 then Console.WriteLine(s); end; end;
    if j = 199 then for var s in u do Console.WriteLine(s); end; end;
    end;
  end Main;
end Program;
)", "alpha\nbeta\ngamma\ndelta\nx\nalpha\nbeta\ngamma\ndelta\nx\n");
}

// Early exit: `First` after `Where` and after `Take(1)`, and a `break` out of a
// `for` over `Take(3)`. The enumerators are disposed before they are drained.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_early_exit_first_and_break_over_keys_views_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
    using var d := new Dictionary<string, int>();
    d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["delta"] := 4;
    using var e := new Dictionary<string, int>();
    e["x"] := 1; e["alpha"] := 2;
    var f := d.Keys.Where(lambda(x) => x.Length > 4).First();
    var g := e.Keys.Take(1).First();
    for var s in d.Keys.Take(3) do if s = "beta" then break; end; end;
    if j = 199 then Console.WriteLine(f); Console.WriteLine(g); end;
    end;
  end Main;
end Program;
)", "alpha\nx\n");
}

// A STORED GroupBy (F5 #4694) over `Keys`, enumerated by a `for`.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_stored_groupby_over_keys_view_prints_groups_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3; d["xy"] := 4;
      var q := d.Keys.GroupBy(lambda(x) => x.Length);
      for var g in q do
        if j = 199 then Console.WriteLine(g.Key); for var s in g do Console.WriteLine(s); end; end;
      end;
    end;
  end Main;
end Program;
)", "5\nalpha\ngamma\n4\nbeta\n2\nxy\n");
}

// A stored `Where` query over `Keys`, consumed once by a `for` (§29.11).
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           spec_29_11_stored_where_query_over_keys_view_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var n := 0;
    for var i in 0..<200 do
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3;
      var q := d.Keys.Where(lambda(x) => x.Length > 4);
      for var k in q do n := n + 1; if i = 199 then Console.WriteLine(k); end; end;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)", "alpha\ngamma\n400\n");
}

// A non-string (`int`) key table: the generic-key snapshot is freed too.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_4_9_where_select_take_over_int_keys_view_200x_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var i in 0..<200 do
      using var d := new Dictionary<int, string>();
      d[3] := "c"; d[1] := "a"; d[2] := "b";
      var s := 0;
      for var k in d.Keys.Where(lambda(x) => x > 1) do s := s + k; end;
      using var arr := d.Keys.Select(lambda(x) => x * 10).ToArray();
      var t := d.Keys.Take(2).Sum();
      if i = 199 then Console.WriteLine(s.ToString()); Console.WriteLine(arr.Count.ToString()); Console.WriteLine(t.ToString()); end;
    end;
  end Main;
end Program;
)", "5\n3\n4\n");
}

// Terminals (`First`, `Count`, `Any`, `Last`) over lazy chains on `Keys`, the
// table binding then reassigned: the bound results are the program's own
// strings, valid after the old table is gone.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_terminals_over_keys_views_then_table_reassigned_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var saved := "";
    for var i in 0..<200 do
      var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3;
      var f := d.Keys.Where(lambda(x) => x.Length > 4).First();
      var c := d.Keys.Skip(1).Count();
      var a := d.Keys.Take(1).Any();
      var g := d.Keys.Take(2).Last();
      d := new Dictionary<string, int>();
      d["zz"] := 9;
      saved := f + g;
      if i = 199 then Console.WriteLine(f); Console.WriteLine(c.ToString()); Console.WriteLine(a.ToString()); Console.WriteLine(g); end;
    end;
    Console.WriteLine(saved);
  end Main;
end Program;
)", "alpha\n2\nTrue\nbeta\nalphabeta\n");
}

// CONTROL (base-green, the issue's k3): the plain `for k in d.Keys` loop, which
// lowers through lowerDictKeysFor and never built a lazy source.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           control_plain_for_over_keys_view_is_clean_9376) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    for var i in 0..<200 do
      using var d := new Dictionary<string, int>();
      d["a"] := 1; d["bb"] := 2;
      for var k in d.Keys do if i = 199 then Console.WriteLine(k); end; end;
    end;
  end Main;
end Program;
)", "a\nbb\n");
}

// ---------------------------------------------------------------------------
// fix-forward #9376 (review r43-rev-c100-9376). A view read by a
// sub-enumerator that its parent disposes EARLY lost its last non-table
// reference while the parent, or a materialising consumer downstream, still
// held borrowed copies of its slots:
//   * SELECTMANY disposes each exhausted inner enumerator, while OrderBy's
//     buffer and GroupBy's groupings keep the elements (and bz_groupby_to_array
//     collected its pins BEFORE the drain, so it missed views read by inner
//     enumerators created during it);
//   * UNION / INTERSECT / EXCEPT drain and dispose their second source when
//     the operator is built, and keep its elements in their `other` dict.
// When that table then died inside the `for` (`outer.Clear()`, `Remove`, a
// reassigned captured binding), bz_dict_free_keys_views released the strings
// under those copies: a SEGV in bz_string_to_utf8z, where the base only
// leaked. The parent now keeps a reference on each such view until its own
// dispose (bz_lazy_dispose_keeping_views) and groupings pin after the drain.
//
// THE ORACLE. These rows use runAotCheckedLenient: the generated-code ASan is
// on (a use-after-free or SEGV fails the row) and LeakSanitizer is off,
// because the table these programs free mid-iteration leaves an ORPHANED view
// whose strings are deliberately kept (a bounded leak, never a UAF). The
// expected stdout is the base compiler's, which ran these programs correctly.
// Each row fails on cb65b66ee (the narrow commit).

namespace {

void expectOutNoUaf(const std::string& src, const std::string& want) {
    JitResult r = runAotCheckedLenient(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}

// §29.2, §39.2 (#5698): the loop holds the table that its query reads, here `e`, so
// the body may not replace it.
void expectReassignmentRefused(const std::string& src) {
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot consume `e` here: the enclosing `for` iterates over it"));
}

}  // namespace


// Review probe n20: a GroupBy over a SelectMany whose inner enumerator reads a
// captured table's `Keys`; the captured binding is reassigned in the body, so
// that table dies while the groupings still hold copies of its Keys.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_groupby_over_selectmany_inner_keys_view_captured_table_reassigned_9376) {
    expectReassignmentRefused(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      var e := new Dictionary<string, int>();
      e["x1"] := 1; e["y22"] := 2;
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2;
      for var g in d.Keys.SelectMany(lambda(k) => e.Keys.Where(lambda(x) => x.Length > 1)).GroupBy(lambda(x) => x.Length) do
        e := new Dictionary<string, int>();
        e["zz"] := 3;
        if j = 199 then Console.WriteLine(g.Key); end;
        for var s in g do if j = 199 then Console.WriteLine(s); end; end;
      end;
    end;
  end Main;
end Program;
)");
}

// Review probe n22: the same with OrderBy, whose sorted buffer holds the copies.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_orderby_over_selectmany_inner_keys_view_captured_table_reassigned_9376) {
    expectReassignmentRefused(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      var e := new Dictionary<string, int>();
      e["x1"] := 1; e["y22"] := 2;
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2;
      for var s in d.Keys.SelectMany(lambda(k) => e.Keys.Where(lambda(x) => x.Length > 1)).OrderBy(lambda(x) => x) do
        e := new Dictionary<string, int>();
        e["zz"] := 3;
        if j = 199 then Console.WriteLine(s); end;
      end;
    end;
  end Main;
end Program;
)");
}

// Review probe n23: inner tables owned by an OwningDictionary; `outer.Clear()`
// inside the `for` frees every inner table while OrderBy's buffer holds their
// Keys.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_orderby_over_selectmany_inner_keys_views_outer_cleared_9376) {
    expectOutNoUaf(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      using var outer := new OwningDictionary<string, Dictionary<string, int>>();
      var a := new Dictionary<string, int>();
      a["x1"] := 1; a["x22"] := 2;
      outer["a"] := a;
      var b := new Dictionary<string, int>();
      b["y1"] := 1; b["y333"] := 3;
      outer["b"] := b;
      for var s in outer.Values.SelectMany(lambda(inner) => inner.Keys.Where(lambda(x) => x.Length > 1)).OrderBy(lambda(x) => x) do
        outer.Clear();
        if j = 199 then Console.WriteLine(s); end;
      end;
    end;
  end Main;
end Program;
)", "x1\nx22\ny1\ny333\n");
}

// Review probe n29 (the review's minimal repro): one inner table, Skip(0).
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_orderby_over_selectmany_inner_keys_view_outer_cleared_minimal_9376) {
    expectOutNoUaf(R"(module Conf;
public class Program
  public static method Main()
    using var outer := new OwningDictionary<string, Dictionary<string, int>>();
    var a := new Dictionary<string, int>();
    a["x1"] := 1; a["x22"] := 2;
    outer["a"] := a;
    for var s in outer.Values.SelectMany(lambda(inner) => inner.Keys.Skip(0)).OrderBy(lambda(x) => x) do
      outer.Clear();
      Console.WriteLine(s);
    end;
  end Main;
end Program;
)", "x1\nx22\n");
}

// Review probe n24: GroupBy, with the inner tables freed by `outer.Remove`.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_groupby_over_selectmany_inner_keys_views_outer_removed_9376) {
    expectOutNoUaf(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      using var outer := new OwningDictionary<string, Dictionary<string, int>>();
      var a := new Dictionary<string, int>();
      a["x1"] := 1; a["x22"] := 2;
      outer["a"] := a;
      var b := new Dictionary<string, int>();
      b["y1"] := 1; b["y333"] := 3;
      outer["b"] := b;
      for var g in outer.Values.SelectMany(lambda(inner) => inner.Keys.Skip(0)).GroupBy(lambda(x) => x.Length) do
        outer.Remove("a");
        outer.Remove("b");
        for var s in g do if j = 199 then Console.WriteLine(s); end; end;
      end;
    end;
  end Main;
end Program;
)", "x1\ny1\nx22\ny333\n");
}

// `Union`'s second source is drained and disposed when the operator is built;
// its elements are yielded later from the operator's own copy, after the
// second table has been reassigned (stdlib §5: first occurrences, `beta` once).
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_union_other_keys_view_table_reassigned_mid_iteration_9376) {
    expectReassignmentRefused(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      var e := new Dictionary<string, int>();
      e["x1"] := 1; e["beta"] := 2; e["y22"] := 3;
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2;
      for var s in d.Keys.Union(e.Keys) do
        e := new Dictionary<string, int>();
        e["zz"] := 3;
        if j = 199 then Console.WriteLine(s); end;
      end;
    end;
  end Main;
end Program;
)");
}

// The same Union feeding OrderBy.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_orderby_over_union_other_keys_view_table_reassigned_9376) {
    expectReassignmentRefused(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      var e := new Dictionary<string, int>();
      e["x1"] := 1; e["beta"] := 2; e["y22"] := 3;
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2;
      for var s in d.Keys.Union(e.Keys).OrderBy(lambda(x) => x) do
        e := new Dictionary<string, int>();
        e["zz"] := 3;
        if j = 199 then Console.WriteLine(s); end;
      end;
    end;
  end Main;
end Program;
)");
}

// `Except` compares each later element against the second source's copied Keys.
BEZEL_TEST(dict_keys_view_lazy_operator_9376,
           stdlib_5_except_other_keys_view_table_reassigned_mid_iteration_9376) {
    expectReassignmentRefused(R"(module Conf;
public class Program
  public static method Main()
    for var j in 0..<200 do
      var e := new Dictionary<string, int>();
      e["x1"] := 1; e["beta"] := 2; e["y22"] := 3;
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2;
      for var s in d.Keys.Except(e.Keys) do
        e := new Dictionary<string, int>();
        e["zz"] := 3;
        if j = 199 then Console.WriteLine(s); end;
      end;
    end;
  end Main;
end Program;
)");
}
