// Issue #11056 — an owning iterator accepted `yield return k.G;`, so the
// consumer freed a value its holder frees again.
//
// §29.2 *Iterator yield ownership*: the operand of `yield return` in an iterator
// with an owning return interface is consumed "exactly as for `return` under an
// `owned` return type". Nothing asked whether the operand is a borrow. The
// `yield return` now refuses a value that is a borrow for certain.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

// `iterator` declares `Items`; `call` is Main's call of it.
std::string program(const std::string& iterator, const std::string& call,
                    const std::string& decls = "") {
    return R"(module M;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class K
  public owned F: I := new I();
  public property G: I => this.F;
  public method Get(): I => this.F;
end K;
)" + decls + "public class Program\n" + iterator +
           R"(
  public static method Main(): int
    using var i := new I();
    using var k := new K();
    using var a := new Array<I>();
    a.Add(i);
    using var l := new LinkedList<I>();
    l.AddLast(i);
)" + call +
           R"(
    return 0;
  end Main;
end Program;
)";
}

std::string yields(const std::string& parameters, const std::string& arguments,
                   const std::string& body,
                   const std::string& type = "IOwningEnumerable<I>") {
    return program("  static method Items(" + parameters + "): " + type + " " +
                       body + " end Items;",
                   "for var x in Program.Items(" + arguments +
                       ") do Console.WriteLine(x.N); end;");
}

constexpr char kBorrowYielded[] =
    "a borrow cannot be yielded from an owning iterator";

}  // namespace

// The issue's repro, and a borrow of each kind.
BEZEL_TEST(owning_iterator_yield_borrow_11056,
           borrow_is_refused_at_an_owning_yield_spec_29_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"property", yields("k: K", "k", "yield return k.G;")},
             {"owned field", yields("k: K", "k", "yield return k.F;")},
             {"call", yields("k: K", "k", "yield return k.Get();")},
             {"plain parameter", yields("i: I", "i", "yield return i;")},
             {"local holding a borrow",
              yields("k: K", "k", "var b := k.G; yield return b;")},
             {"standard-library property",
              yields("l: LinkedList<I>", "l", "yield return l.First!;")},
             {"element", yields("a: Array<I>", "a", "yield return a[0];")},
             {"loop variable",
              yields("a: Array<I>", "a",
                     "for var x in a do yield return x; end;")},
             {"conditional",
              yields("k: K", "k",
                     "yield return (if k.F.N = 7 then k.G else k.F);")},
             {"`??`", yields("k: K, j: I?", "k, null",
                            "yield return j ?? k.G;")},
             {"binding atom",
              yields("k: K", "k", "yield return (var z := 1; k.G);")},
             {"`this`",
              program("", "using var t := new T(); "
                          "for var x in t.Items() do Console.WriteLine(\"x\"); "
                          "end;",
                      "public class T "
                      "  public method Items(): IOwningEnumerable<T> "
                      "    yield return this; "
                      "  end Items; "
                      "end T;\n")}},
            kBorrowYielded),
        "");
}

// §36.3 *Where two paths meet*: a join applies K7's "meet to each variable's
// tracked state". The local began with a fresh array; a borrow reaches the
// yield round a loop, through an arm, or by `??=`. One path with a borrow is
// enough: the meet is then borrowed or mixed, never owned.
BEZEL_TEST(owning_iterator_yield_borrow_11056,
           local_that_may_hold_a_borrow_is_refused_spec_36_3) {
    const std::string kHolder =
        "public class A public owned L: Array<int> := new Array<int>(3); "
        "end A;\n";
    const auto arrays = [&](const std::string& body,
                            const std::string& result, const std::string& use) {
        return program("  static method Items(h: A, s: Array<int>, "
                       "n: Array<int>?, b: bool): " +
                           result + " " + body + " end Items;",
                       "using var h := new A(); using var s := new Array<int>(3); " +
                           use,
                       kHolder);
    };
    const auto yielded = [&](const std::string& body) {
        return arrays(body, "IOwningEnumerable<Array<int>>",
                      "for var x in Program.Items(h, s, null, true) do "
                      "Console.WriteLine(x.Count); end;");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"loop", yielded("var c := s.Sorted(); for var i in 0..<2 do "
                              "if i = 1 then yield return c; end; c := h.L; "
                              "end;")},
             {"one arm", yielded("var c := s.Sorted(); if b then c := h.L; end; "
                                 "yield return c;")},
             {"`??=`", yielded("var c: Array<int>? := n?.ToArray(); "
                               "c ??= h.L; yield return c!;")},
             {"conditional", yielded("var c := (if b then h.L else "
                                     "s.Sorted()); yield return c;")},
             {"`case` of borrows",
              yielded("yield return (case b of true => h.L, _ => s);")}},
            kBorrowYielded),
        "");
    BEZEL_EXPECT_EQ(
        notRefused({{"`return` in a loop",
                     arrays("var c := s.Sorted(); for var i in 0..<2 do "
                            "if i = 1 then return c; end; c := h.L; end; "
                            "return s.ToArray();",
                            "owned Array<int>",
                            "using var x := Program.Items(h, s, null, true);")}},
                   "a borrow cannot be returned as an `owned` value"),
        "");
}

// §29.2 names four owning interfaces: `IOwningEnumerable<T>`,
// `IOwningEnumerator<T>` and the async pair. A module-qualified name is the
// same interface.
BEZEL_TEST(owning_iterator_yield_borrow_11056,
           every_owning_return_interface_refuses_a_borrow_spec_29_2) {
    const std::string kEnumerate =
        "using var q := Program.Items(k); "
        "while q.MoveNext() do using var t := q.TakeCurrent(); end;";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"IOwningEnumerator",
              program("  static method Items(k: K): IOwningEnumerator<I> "
                      "yield return k.G; end Items;",
                      kEnumerate)},
             {"qualified name",
              yields("k: K", "k", "yield return k.G;",
                     "System.Collections.Generic.IOwningEnumerable<I>")},
             {"IOwningAsyncEnumerable",
              program("  static async method Items(k: K): "
                      "IOwningAsyncEnumerable<I> yield return k.G; end Items;",
                      "using var q := Program.Items(k);")}},
            kBorrowYielded),
        "");
}
