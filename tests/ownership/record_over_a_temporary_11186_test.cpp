// Issue #11186 — a record built over a temporary was refused as the value of a local,
// an assignment or a return, and accepted everywhere else. Nobody owned the temporary
// there, so it leaked, and a collection kept the record.
//
// §9.7: "A borrow-bearing record may not be constructed from a temporary bound to one of
// its borrow-carrying fields." The rule names no position.
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
public class Item
  public N: int := 7;
  destructor N := -9; end destructor;
end Item;
public record Pair(It: Item, K: int);
public choice Ch
  One(A: Item),
  None;
end Ch;
public class Holder(p: Pair)
  public N: int := p.K;
end Holder;
public class Program
  static method Use(p: Pair): int => p.It.N;
  static method UseC(c: Ch): int => (case c of One(var a) => a.N, None => 0);
  )" + member + R"(
  public static method Main()
    using var kept := new Item();
    )" + body + R"(
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(record_over_a_temporary_11186, every_position_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"collection store",
              program("using var xs := new Array<Pair>(); xs.Add(new Pair(new Item(), 1));")},
             {"argument", program("Console.WriteLine(Use(new Pair(new Item(), 1)));")},
             {"constructor argument",
              program("using var h := new Holder(new Pair(new Item(), 1)); "
                      "Console.WriteLine(h.N);")},
             {"with", program("var p := new Pair(kept, 1); Console.WriteLine(Use(p with (It := "
                              "new Item())));")},
             {"literal element",
              program("using var xs: Array<Pair> := [new Pair(new Item(), 1)]; "
                      "Console.WriteLine(xs.Count);")},
             {"yield", program("for var p in Pairs() do Console.WriteLine(p.K); end;",
                               "static method Pairs(): IEnumerable<Pair> yield return new "
                               "Pair(new Item(), 1); end Pairs;")},
             {"expression body", program("Console.WriteLine(Get());",
                                         "static method Get(): int => Use(new Pair(new Item(), "
                                         "1));")},
             {"member read", program("Console.WriteLine(new Pair(new Item(), 1).K);")},
             {"atom local, given to an object",
              program("using var h := (var z := new Item(); new Holder(new Pair(z, 1))); "
                      "Console.WriteLine(h.N);")},
             {"named argument of a lending call",
              program("Console.WriteLine(Use(new Pair(Same<Item>(x := new Item()), 1)));",
                      "static method Same<T>(x: T): T => x;")},
             {"clause of a binding atom",
              program("Console.WriteLine(Use(new Pair((var z := new Item(); Same(z)), 1)));",
                      "static method Same<T>(x: T): T => x;")},
             {"record given out of an atom",
              program("Console.WriteLine(Use((var z := new Item(); var p := new Pair(z, 1); "
                      "p)));")}},
            "a borrow-bearing record may not be constructed from a temporary"),
        std::string());
    // §35.3: the rule holds for a choice as well.
    BEZEL_EXPECT_EQ(
        notRefused({{"choice given out of an atom",
                     program("Console.WriteLine(UseC((var z := new Item(); Ch.One(z))));")}},
                   "a choice that holds borrows may not be constructed from a temporary"),
        std::string());
}

// §36.4: a `throw` arm gives no value. §36.5: a call lends what its arguments are.
BEZEL_TEST(record_over_a_temporary_11186, record_over_a_named_object_is_kept_spec_9_7) {
    const std::string same = "static method Same<T>(x: T): T => x;";
    std::vector<bezel::test::AcceptedProgram> programs;
    for (const std::string value :
         {"(if kept.N > 1 then kept else throw new Exception(\"x\"))",
          "(case kept.N of 7 => kept, _ => throw new Exception(\"x\"))",
          "Same<Item>(kept)", "Same<Item>(x := kept)", "f(kept)"})
        programs.push_back({value,
                            program("var f: (Item) -> Item := lambda(x) => x; "
                                    "Console.WriteLine(Use(new Pair(" + value + ", 1)));", same),
                            "7\n"});
    // §17.15: within the atom the name of a clause is a named binding.
    for (const std::string value :
         {"Use(new Pair(z, 1))", "UseC(Ch.One(z))", "var p := new Pair(z, 1); Use(p)",
          "var p := Ch.One(z); UseC(p)", "var p := new Pair(z, 1); p.It.N",
          "(case new Pair(z, 1) of var p => p.It.N)"})
        programs.push_back(
            {value, program("Console.WriteLine((var z := new Item(); " + value + "));"), "7\n"});
    BEZEL_EXPECT_EQ(wrongRuns(programs), std::string());
}

// §9.7 (v0.381, #11615): "The argument is judged by the borrows it carries". A record that is
// built in place is one, and a span is another. The outer record is bounded by each of them,
// so what keeps it is asked for the source that ends first.
BEZEL_TEST(record_over_a_temporary_11186, nested_record_is_judged_by_its_borrows_spec_9_7) {
    const std::string types = R"(end Program;
public record Win(S: ArraySpan<int>, K: int);
public record Outer(In: Pair, Log: Item);
public record Two(A: Item, B: Item);
public class Rest
  public static method Nums(): owned Array<int> => [1, 2];
end Rest;
)";
    const auto nested = [&](const std::string& body, const std::string& member = "") {
        std::string text = program(body, member);
        const std::string end = "end Program;\n";
        return text.replace(text.rfind(end), end.size(), types);
    };
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"bound", nested("using var s := new Item(); var o := new Outer(new Pair(s, 1), kept); "
                              "Console.WriteLine(o.In.It.N);"),
              "7\n"},
             {"returned",
              nested("Console.WriteLine(Get(kept).In.It.N);",
                     "static method Get(p: Item): Outer => new Outer(new Pair(p, 1), p);"),
              "7\n"},
             {"span over a named array",
              nested("using var xs := Rest.Nums(); Console.WriteLine(new Win(xs.AsSpan(), 1).S[1]);"),
              "2\n"}}),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"inner over a temporary",
                     nested("var o := new Outer(new Pair(new Item(), 1), kept);")},
                    {"span over a temporary array",
                     nested("var w := new Win(Rest.Nums().AsSpan(), 1);")}},
                   "a borrow-bearing record may not be constructed from a temporary"),
        std::string());
    std::vector<std::pair<std::string, std::string>> stores, sets, closures;
    const std::string inner = " do using var s := new Item(); ";
    for (const auto& [value, type, read] :
         {std::tuple{"new Outer(new Pair(s, 1), kept)", "Outer", "In.It.N"},
          std::tuple{"new Two(kept, s)", "Two", "B.N"}}) {
        const std::string v = value, t = type, r = read;
        stores.push_back({v + " stored", nested("using var xs := new Array<" + t + ">();" + inner +
                                                "xs.Add(" + v + "); end;")});
        stores.push_back({v + " stored by name",
                          nested("using var xs := new Array<" + t + ">();" + inner + "var b := " +
                                 v + "; xs.Add(b); end;")});
        const std::string first =
            t == "Two" ? "new Two(kept, kept)" : "new Outer(new Pair(kept, 1), kept)";
        sets.push_back({v + " set", nested("using var xs: Array<" + t + "> := [" + first + "];" +
                                           inner + "xs[0] := " + v + "; end;")});
        closures.push_back({v + " captured",
                            nested("var f: () -> int := lambda() => 0;" + inner + "var b := " + v +
                                   "; f := lambda() => b." + r + "; end; Console.WriteLine(f());")});
    }
    BEZEL_EXPECT_EQ(notRefused(stores, "borrow of `s` passed to `.Add(...)`"), std::string());
    BEZEL_EXPECT_EQ(notRefused(sets, "borrow of `s` stored into `xs[...]`"), std::string());
    BEZEL_EXPECT_EQ(notRefused(closures, "closure capturing `s` is assigned to `f`"),
                    std::string());
}

// §17.11: the default of a nullable type is `null`, so it is a null source (§9.7).
BEZEL_TEST(record_over_a_temporary_11186, default_is_a_null_source_spec_17_11) {
    const std::string types = R"(end Program;
public record Opt(It: Item?, K: int);
public choice May
  Some(It: Object?),
  None;
end May;
)";
    const auto over = [&](const std::string& body, const std::string& member = "") {
        std::string text = program(body, member);
        const std::string end = "end Program;\n";
        return text.replace(text.rfind(end), end.size(), types);
    };
    BEZEL_EXPECT_EQ(
        wrongRuns({{"record", over("var p := new Opt(default(Item?), 1); Console.WriteLine(p.K);"),
                    "1\n"},
                   {"choice", over("var c := May.Some(default(Object?)); Console.WriteLine((case c "
                                   "of Some(_) => 1, None => 0));"),
                    "1\n"},
                   {"returned", over("Console.WriteLine(Get().K);",
                                     "static method Get(): Opt => new Opt(default(Item?), 3);"),
                    "3\n"},
                   {"arm", over("var p := new Opt((if kept.N > 9 then kept else default(Item?)), "
                                "2); Console.WriteLine(p.K);"),
                    "2\n"},
                   {"with", over("var p := new Opt(kept, 4); var q := p with (It := "
                                 "default(Item?)); Console.WriteLine(q.It is null);"),
                    "True\n"}}),
        std::string());
}

// §9.7: a value that holds borrows "is judged by the borrows it carries". An inline array is
// one, and the slot holds a copy of the literal.
BEZEL_TEST(record_over_a_temporary_11186, inline_array_literal_is_judged_by_its_borrows_spec_9_7) {
    const std::string types = R"(end Program;
public record Two(Xs: [2]Item, K: int);
public choice Few
  Some(xs: [2]Item),
  None;
end Few;
)";
    const auto over = [&](const std::string& body) {
        std::string text = program(body, "static method Eat(owned x: Item) => x.Dispose();");
        const std::string end = "end Program;\n";
        return text.replace(text.rfind(end), end.size(), types);
    };
    BEZEL_EXPECT_EQ(
        wrongRuns({{"record", over("var t := new Two([kept, kept], 1); "
                                   "Console.WriteLine(t.Xs[1].N);"), "7\n"},
                   {"element", over("var t := new Two([kept, kept], 1); var z := t.Xs[1]; "
                                    "Console.WriteLine(z.N);"), "7\n"},
                   {"choice", over("var c := Few.Some([kept, kept]); Console.WriteLine((case c of "
                                   "Some(var xs) => xs[1].N, None => 0));"), "7\n"}}),
        std::string());
    // The record is bounded by each element (§9.7, first bullet), and what is read out of it
    // has the record's sources.
    const std::string two = "var s := new Item(); var t := new Two([kept, s], 1); ";
    BEZEL_EXPECT_EQ(
        notRefused({{"element moved", over(two + "Eat(move s); Console.WriteLine(t.Xs[1].N);")},
                    {"element read out",
                     over(two + "var z := t.Xs[1]; Eat(move s); Console.WriteLine(z.N);")}},
                   "cannot consume `s` here: the borrow held by"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"element that leaves its scope",
                     over("var z := kept; do var s := new Item(); var t := new Two([s, s], 1); "
                          "z := t.Xs[1]; end; Console.WriteLine(z.N);")}},
                   "would outlive its source `s`"),
        std::string());
}

// §39.1, *Provenance* clause 1: a closure that captures a record holds "the sources of the
// borrows it carries", all of them.
BEZEL_TEST(record_over_a_temporary_11186, closure_holds_each_source_of_a_record_spec_39_1) {
    const auto over = [](const std::string& made) {
        std::string text = program("var s := new Item(); var t := " + made +
                                       "; var f := lambda(): int => t.K; Eat(move s); "
                                       "Console.WriteLine(f());",
                                   "static method Eat(owned x: Item) => x.Dispose();");
        const std::string end = "end Program;\n";
        return text.replace(text.rfind(end), end.size(),
                            "end Program;\npublic record Duo(A: Item, B: Item)\n  public "
                            "property K: int => A.N + B.N;\nend Duo;\npublic record Two(Xs: "
                            "[2]Item)\n  public property K: int => Xs[0].N + Xs[1].N;\nend Two;\n");
    };
    BEZEL_EXPECT_EQ(notRefused({{"second component", over("new Duo(kept, s)")},
                                {"first component", over("new Duo(s, kept)")},
                                {"inline array", over("new Two([kept, s])")}},
                               "cannot consume `s` here: the borrow held by `f` is still live"),
                    std::string());
}
