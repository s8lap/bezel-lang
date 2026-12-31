// Issue #5698 — an enumerator or a lazy query reads the collection it was made over each time
// it advances, and nothing kept that collection alive.
//
// §39.2, *Frame locals*: a local that holds such a value carries the borrows of the call
// that made it, and its own disposal is a use. §29.2: a `for` holds what it iterates until
// the loop ends. #11418: a query over a local, or whose callback reads one, may not leave
// its scope (§39.4).
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Collections.Linq;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
public class S
  public static method EA(xs: Array<int>): IEnumerable<int>
    for var i in 0..<xs.Count do yield return xs[i]; end;
  end EA;
  public static method Each(s: ArraySpan<int>): IEnumerable<int>
    for var i in 0..<s.Length do yield return s[i]; end;
  end Each;
  public static method Take(owned xs: Array<int>) xs.Dispose(); end Take;
  public static method Eat(owned xs: OwningArray<R>) xs.Dispose(); end Eat;
  public static method Over(xs: OwningArray<R>): IEnumerable<int>
    for var x in xs do yield return x.N; end;
  end Over;
end S;
)" + members + R"(
public class Program
  public static method Run(c: bool): int
    )" + body + R"(
    return 0;
  end Run;
  public static method Main(): int => Run(true);
end Program;
)";
}

}  // namespace

BEZEL_TEST(frame_local_holds_its_sources_5698,
           consume_before_the_frame_is_read_is_refused_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"iterator over a span",
              program("var xs: Array<int> := [1, 2]; var it := "
                      "S.Each(xs.AsSpan()); S.Take(move xs); for var x in "
                      "it do Console.WriteLine(x); end;")},
             {"selected iterator",
              program("var xs: Array<int> := [1, 2]; var it := (if c then "
                      "S.EA(xs) else S.EA(xs)); S.Take(move xs); for var x "
                      "in it do Console.WriteLine(x); end;")},
             {"iterator from a method reference",
              program("var xs: Array<int> := [1, 2]; var f := S.EA; var it "
                      ":= f(xs); S.Take(move xs); for var x in it do "
                      "Console.WriteLine(x); end;")},
             {"moved iterator",
              program("var xs: Array<int> := [1, 2]; var it := S.EA(xs); "
                      "var jt := move it; S.Take(move xs); for var x in jt "
                      "do Console.WriteLine(x); end;")},
             {"query",
              program("var b := new OwningArray<R>(); b.Add(new R(1)); var "
                      "it := b.Where(lambda(r: R) => true); S.Eat(move b); "
                      "for var x in it do Console.WriteLine(x.N); end;")},
             {"view in a loop",
              program("var xs: Array<int> := [1, 2]; var v: "
                      "IReadOnlyCollection<int> := xs; for var x in v do xs "
                      ":= [5, 6, 7]; end;")}},
            "is still live"),
        std::string{});
}

BEZEL_TEST(frame_local_holds_its_sources_5698,
           returned_query_over_a_local_is_refused_spec_39_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"captured local",
              program("S.Take(new U().Q([1, 2]).ToArray());",
                      "public class U public method Q(xs: Array<int>): "
                      "owned IEnumerable<int> var a := new Array<int>(); "
                      "var q := xs.Where(lambda(k: int) => a.Contains(k)); "
                      "return q; end Q; end U;")},
             {"receiver",
              program("S.Take(new U().Q().ToArray());",
                      "public class U public method Q(): owned "
                      "IEnumerable<int> var a := new Array<int>(); var q := "
                      "a.Where(lambda(k: int) => k > 0); return q; end Q; "
                      "end U;")}},
            "carries a borrow of `a`"),
        std::string{});
}

BEZEL_TEST(frame_local_holds_its_sources_5698,
           loop_source_replaced_in_the_body_is_refused_spec_29_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"iterator",
              program("var xs: Array<int> := [1, 2]; for var x in S.EA(xs) "
                      "do xs := [5, 6, 7]; Console.WriteLine(x); end;")},
             {"array",
              program("var xs: Array<int> := [1, 2]; for var x in xs do xs "
                      ":= [5, 6, 7]; Console.WriteLine(x); end;")},
             {"query",
              program("var xs: Array<int> := [1, 2]; for var x in "
                      "xs.Where(lambda(k: int) => k > 0) do xs := [5, 6, "
                      "7]; Console.WriteLine(x); end;")},
             {"field of the source",
              program("var u := new U(); for var x in u.L do u := new U(); "
                      "Console.WriteLine(x); end;",
                      "public class U public owned L: Array<int> := [1, 2]; "
                      "end U;")}},
            "the enclosing `for` iterates over it"),
        std::string{});
}

// §39.2: a borrow counts "when some path from the site reaches a later use of it". A local
// that every path has bound to something else holds no element any more.
BEZEL_TEST(frame_local_holds_its_sources_5698, rebound_on_every_arm_is_kept_spec_39_2) {
    const std::string begin =
        "using var other := new R(9); var items: [2 owned]R := [new R(1), new R(2)]; "
        "var best: R := other; for var item in items do best := item; ";
    const std::string end =
        " items := [new R(3), new R(4)]; Console.WriteLine(best.N); break; end;";
    const std::string loop =
        "using var other := new R(9); var items: [2 owned]R := [new R(1), new R(2)]; var best: R "
        ":= other; try for var item in items do best := item; ";
    const std::string caught =
        " Console.WriteLine(best.N); catch var e: Exception => () end try;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"if", program(begin + "if c then best := other; else best := other; end;" +
                                  end), "9\n"},
                   {"case", program(begin + "case c of true => do best := other; end, _ => do "
                                            "best := other; end end case;" + end), "9\n"},
                   {"end of the body",
                    program(begin + "best := other; end; items := [new R(3), new R(4)]; "
                                    "Console.WriteLine(best.N);"), "9\n"},
                   {"next loop",
                    program(begin + "end; items := [new R(3), new R(4)]; for var item in items do "
                                    "best := item; Console.WriteLine(best.N); end;"), "3\n4\n"},
                   {"next loop, on both arms",
                    program(begin + "end; items := [new R(3), new R(4)]; for var i in 0..<2 do if "
                                    "i = 1 then best := other; else best := other; end; "
                                    "Console.WriteLine(best.N); end;"), "9\n9\n"},
                   {"inside `try`",
                    program("using var other := new R(9); var items: [2 owned]R := [new R(1), "
                            "new R(2)]; var best: R := other; try for var item in items do best "
                            ":= item; best := other; end; catch var e: Exception => () end try; "
                            "items := [new R(3), new R(4)]; Console.WriteLine(best.N);"),
                    "9\n"},
                   {"loop, store and use in one `try`",
                    program(loop + "Console.WriteLine(item.N); best := other; end; items := [new "
                                   "R(3), new R(4)];" + caught), "1\n2\n9\n"},
                   {"after the loop, in one `try`",
                    program(loop + "end; best := other; items := [new R(3), new R(4)];" + caught),
                    "9\n"},
                   {"first in a later `try`",
                    program(begin + "end; items := [new R(3), new R(4)]; try best := other;" +
                            caught), "9\n"},
                   {"loop in a `catch`",
                    program("try throw new Exception(\"x\"); catch var e: Exception => do " +
                            begin + "Console.WriteLine(item.N); best := other; end; items := [new "
                            "R(3), new R(4)]; Console.WriteLine(best.N); end end try;"), "1\n2\n9\n"}}),
        std::string{});
}

// §39.2: an exception leaves the body before the assignment that ends the borrow.
BEZEL_TEST(frame_local_holds_its_sources_5698, body_left_before_the_rebind_is_refused_spec_39_2) {
    const std::string begin =
        "using var other := new R(9); var items: [2 owned]R := [new R(1), new R(2)]; var best: R "
        ":= other; var n := int.MaxValue; var ex := new Exception(\"x\"); try for var item in "
        "items do best := item; ";
    const std::string caught =
        " best := other; end; catch var e: Exception => () end try; items := [new R(3), new "
        "R(4)]; Console.WriteLine(best.N);";
    const std::string lazy =
        "public class U public static property V: int get => throw new Exception(\"x\"); end V; "
        "end U;";
    BEZEL_EXPECT_EQ(
        notRefused({{"getter", program(begin + "var k := U.V;" + caught, lazy)},
                    {"throw of a local", program(begin + "throw ex;" + caught)},
                    {"compound assignment", program(begin + "n += 1;" + caught)},
                    {"`try` in a loop",
                     program("using var other := new R(9); var items: [2 owned]R := [new R(1), new "
                             "R(2)]; var best: R := other; for var k in 0..<2 do try var n := k; "
                             "while n < 1 do best := items[1]; if c then throw new "
                             "Exception(\"x\"); end; best := other; n := n + 1; end; items := [new "
                             "R(3), new R(4)]; throw new Exception(\"y\"); catch var e: Exception => "
                             "Console.WriteLine(best.N); end try; end;")}},
                   "cannot consume `items` here"),
        std::string{});
}

BEZEL_TEST(frame_local_holds_its_sources_5698, element_kept_after_the_loop_is_refused_spec_39_2) {
    const std::string begin = "using var other := new R(9); var best: R := other; ";
    const std::string array =
        begin + "var items: [2 owned]R := [new R(1), new R(2)]; for var item in items do ";
    const std::string replace =
        " items := [new R(3), new R(4)]; Console.WriteLine(best.N);";
    BEZEL_EXPECT_EQ(
        notRefused({{"last element", program(array + "best := item; end;" + replace)},
                    {"first match", program(array + "if item.N > 1 then best := item; break; end; "
                                                    "end;" + replace)},
                    {"through a local", program(array + "var k := item; best := k; end;" + replace)}},
                   "cannot consume `items` here"),
        std::string{});
    const std::string list =
        begin + "var l: OwningArray<R> := [new R(1)]; for var item in l do best := item; end; ";
    BEZEL_EXPECT_EQ(
        notRefused({{"reassigned", program(list + "l := [new R(2)]; Console.WriteLine(best.N);")},
                    {"moved", program(list + "S.Eat(move l); Console.WriteLine(best.N);")}},
                   "cannot consume `l` here"),
        std::string{});
}

// §41.1: "A store freezes nothing. The holder may still be consumed or reassigned while the
// collection keeps the borrow", and `d[k] := x` is a store as `d.Add(k, x)` is.
BEZEL_TEST(frame_local_holds_its_sources_5698, indexed_store_freezes_nothing_spec_41_1) {
    const std::string page = "var page := new OwningArray<R>(); page.Add(new R(1)); ";
    const std::string anew = " page := new OwningArray<R>(); page.Add(new R(2)); end;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"dictionary",
                    program(page + "for var i in 0..<3 do var t := new Dictionary<int, R>(); for "
                            "var x in page do t[x.N] := x; end; Console.WriteLine(t.Count);" +
                            anew),
                    "1\n1\n1\n"},
                   {"array",
                    program(page + "for var i in 0..<3 do var t: Array<R?> := [null]; for var x "
                            "in page do t[0] := x; end; Console.WriteLine(t.Count);" + anew),
                    "1\n1\n1\n"}}),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"inline array",
                     program(page + "var a: [2]R? := [null, null]; for var i in 0..<3 do if a[0] "
                             "<> null then Console.WriteLine(a[0]!.N); end; for var y in page do "
                             "a[0] := y; end;" + anew)}},
                   "cannot consume `page` here"),
        std::string{});
}

// §39.2, "some path": every way out of the `try` clears the local.
BEZEL_TEST(frame_local_holds_its_sources_5698, local_cleared_around_a_try_spec_39_2) {
    const auto over = [](const std::string& body, const std::string& handler) {
        return program("var items := new OwningArray<R>(); items.Add(new R(1)); var cur: R? := "
                       "null; try " + body + " catch Exception => " + handler + " end try; items "
                       ":= new OwningArray<R>(); Console.WriteLine(cur?.N ?? -1);",
                       "public class T public static method Up(b: bool) if b then throw new "
                       "Exception(\"x\"); end; end Up; end T;");
    };
    const std::string walk = "for var x in items do cur := x; T.Up(c); end; cur := null;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"body and handler", over(walk, "cur := null;"), "-1\n"},
                   {"handler that leaves",
                    over("for var x in items do cur := x; end; cur := null;", "throw;"), "-1\n"}}),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"handler that clears nothing", over(walk, "Console.WriteLine(1);")},
                    {"body that clears nothing",
                     over("for var x in items do cur := x; end;", "cur := null;")},
                    {"handler that clears on one arm",
                     over(walk, "do if items.Count > 1 then cur := null; end; end;")}},
                   "cannot consume `items` here"),
        std::string{});
}

// §39.3: a closure is used where it is invoked, or passed to be; at every other position "the
// position alone is not a use".
BEZEL_TEST(frame_local_holds_its_sources_5698, closure_copied_after_the_kill_spec_39_3) {
    const auto over = [](const std::string& body, const std::string& kill = "a.Dispose();") {
        return program("var a := new R(1); var g := lambda(): int => a.N; " + kill +
                       " Console.WriteLine((lambda(): int => do " + body + " end)());");
    };
    const std::string cond = "if c then a.Dispose(); end;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"copied", over("var z := g; return 2;"), "2\n"},
                   {"copied twice", over("var z := g; const w := z; return 2;"), "2\n"},
                   {"disposed on one branch", over("var z := g; return 2;", cond), "2\n"}}),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"invoked", over("var z := g; return z();")},
                    {"invoked through a second copy", over("var z := g; var w := z; return w();")},
                    {"invoked in an interpolation",
                     over("var z := g; return $\"{z()}\".Length;")},
                    {"invoked by a range", over("var z := g; for var i in 0..<z() do return 3; "
                                                "end; return 2;")}},
                   "closure captures `a` which was disposed before this invocation"),
        std::string{});
}

// §39.1: a binding no lambda captures "contributes the assignments that reach the read".
BEZEL_TEST(frame_local_holds_its_sources_5698, record_read_before_a_reassignment_spec_39_1) {
    const auto over = [](const std::string& body) {
        return program("using var k := new R(1); Console.WriteLine(M.Mk(k, c).V!.N);",
                       "public record W(V: R?); public class M public static method Mk(p: R, c: "
                       "bool): W var o := new R(9); var q := p; " + body + " end Mk; end M;");
    };
    BEZEL_EXPECT_EQ(
        wrongRuns({{"reassigned after",
                    over("var w := new W(q); q := o; Console.WriteLine(q.N); return w;"),
                    "9\n1\n"},
                   {"reassigned on the other arm",
                    over("var w := new W(p); if c then w := new W(q); else q := o; end; return "
                         "w;"),
                    "1\n"}}),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"reassigned before", over("q := o; var w := new W(q); return w;")},
                    {"reassigned before on one arm",
                     over("if c then q := o; end; var w := new W(q); return w;")}},
                   "`o`"),
        std::string{});
}

// §37.5: "The rule is uniform across body kinds": an iterator's body disposes a move-only
// value that no path consumed where its scope ends, with the must-use warning.
BEZEL_TEST(frame_local_holds_its_sources_5698, move_only_local_of_an_iterator_spec_37_5) {
    const auto over = [](const std::string& body) {
        return program("for var t in I.Go() do Console.WriteLine(t); end;",
                       "public choice Ch A(owned v: R), B; end Ch; public class I public static "
                       "method Go(): IEnumerable<int> var w := Ch.A(new R(1)); " + body +
                       " end Go; end I;");
    };
    const std::string read = " yield return (case w of A(var v) => v.N, _ => 0);";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"assigned from another",
                    over("var u := Ch.A(new R(2)); yield return 1; w := u;" + read), "1\n2\n"},
                   {"assigned from itself", over("yield return 1; w := w;" + read), "1\n1\n"}}),
        std::string{});
}
