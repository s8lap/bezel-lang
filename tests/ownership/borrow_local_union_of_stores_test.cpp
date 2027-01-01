// `var v := new View(y, 3); if c then v := Mk(x); end; Eat(move x); return v.Item.N;` was
// accepted and read freed memory: the store in the arm was not counted, for a record, a
// choice, an inline array, a span and a parameter of such a type, and for a call, a copy
// of a local, a `with` and a binding atom as the value. A borrow read out of such a local
// (`var b := v.Item;`) lost the source with a store on every path too.
//
// §39.2 (v0.387): "A live local of a value type that holds borrows ... counts as a live
// local borrow of every held borrow's source", and "Consuming an owned binding ... while a
// live local borrow of its current value exists is a compile error". What the local holds
// at the consume is §39.2 *Field paths* clause 4: sources go "into a re-borrow, a capture,
// a borrow-bearing value, a frame, and a `ref` or plain `out` location, with the union at
// every join"; §9.7: a record value at a named location "is read with one source set", and
// "A whole-value assignment gives the location the assigned value's set".
//
// The valid twins that a store-by-store count refuses (a later store ends the borrow, the
// arm leaves) are the first control row. The second is K5 clause 3: an explicit
// `Dispose()` is a site-announced kill and is not frozen.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

// `Go` runs with `c` true and with `c` false, unless `both` is off: then with `c` false.
// No body names an owned field.
std::string program(const std::string& body, const std::string& member = "",
                    bool both = true) {
    return R"(module M;
import System;
public class Q
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Me(): Q => this;
end Q;
public record View(Item: Q, Tag: int);
public choice P One(Item: Q), Nil; end P;
public record Two(A: Q, B: Q, Tag: int);
public class Program
  static method Eat(owned q: Q): int => q.N;
  static method Mk(q: Q): View => new View(q, 1);
  static method Same<T>(t: T): T => t;
  )" + member + R"(
  static method Go(c: bool, y: Q, v0: View): int
    )" + body + R"(
  end Go;
  public static method Main(): int
    using var y := new Q(4);
    Console.WriteLine()" +
           (both ? "Go(true, y, new View(y, 0)) + " : "") + R"(Go(false, y, new View(y, 0)));
    return 0;
  end Main;
end Program;
)";
}

const char* const kConsume = "cannot consume `x` here: `v` may hold a borrow of its value";
const std::string kStart = "var x := new Q(1); var v := new View(y, 3); ";
const std::string kEnd = " var n := Eat(move x); return n + v.Item.N;";

}  // namespace

BEZEL_TEST(borrow_local_union_of_stores, store_on_one_path_adds_its_sources_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"a call", program(kStart + "if c then v := Mk(x); end;" + kEnd)},
             {"a copy of a local",
              program(kStart + "var w := new View(x, 9); if c then v := w; end;" + kEnd)},
             {"a `with`", program(kStart + "if c then v := v with (Item := x); end;" + kEnd)},
             {"a binding atom",
              program(kStart + "if c then v := (var q := x; new View(q, 1)); end;" + kEnd)},
             {"the `else` arm",
              program(kStart + "if c then v := Mk(y); else v := Mk(x); end;" + kEnd)},
             {"an arm in an arm",
              program(kStart + "if c then if y.N > 0 then v := Mk(x); end; end;" + kEnd)},
             // §22.4: "the callee produces an owned value through the output parameter,
             // and the caller's recipient takes ownership of it".
             {"the owned value came through `out owned`",
              program("Twin(y, out var x); var v := new View(y, 3); if c then v := Mk(x); end;" +
                      kEnd,
                      "static method Twin(q: Q, out owned x: Q) x := new Q(1); end Twin;")},
             {"a `case` arm",
              program(kStart + "case c of true => v := Mk(x), _ => do end end case;" + kEnd)},
             {"a `try`", program(kStart + "try v := Mk(x); catch e: Exception => do end; end "
                                          "try;" + kEnd)},
             {"a generic call",
              program(kStart + "if c then v := Same<View>(Mk(x)); end;" + kEnd)}},
            kConsume),
        std::string());
}

BEZEL_TEST(borrow_local_union_of_stores, store_in_a_loop_adds_its_sources_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`for`", program(kStart + "for var i in 0..<2 do v := Mk(x); end;" + kEnd)},
             {"`while`", program(kStart + "var i := 0; while i < 2 do if i = 1 then v := "
                                          "Mk(x); end; i := i + 1; end;" + kEnd)},
             {"`break` after the store",
              program(kStart + "for var i in 0..<3 do if i = 1 then v := Mk(x); break; end; "
                               "end;" + kEnd)}},
            kConsume),
        std::string());
}

// §39.2 lists the value types that hold borrows: a record, "a span being the canonical
// case", an inline array, a choice. A plain parameter of such a type is a location too.
BEZEL_TEST(borrow_local_union_of_stores, every_value_that_holds_borrows_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"a choice",
              program("var x := new Q(1); var v := P.One(y); if c then v := P.One(x); end; var "
                      "n := Eat(move x); return n + (case v of One(var q) => q.N, Nil => 0);")},
             {"an inline array",
              program("var x := new Q(1); var v: [2]Q := [y, y]; if c then v := [y, x]; end; "
                      "var n := Eat(move x); return n + v[1].N;")},
             {"a nullable record",
              program("var x := new Q(1); var v: View? := null; if c then v := Mk(x); end; var "
                      "n := Eat(move x); return n + (if v <> null then v!.Item.N else 0);")},
             {"a record of two",
              program("var x := new Q(1); var v := new Two(y, y, 3); if c then v := v with (B "
                      ":= x); end; var n := Eat(move x); return n + v.B.N;")}},
            kConsume),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"a parameter", program("var x := new Q(1); if c then v0 := Mk(x); end; "
                                            "var n := Eat(move x); return n + v0.Item.N;")}},
                   "cannot consume `x` here: `v0` may hold a borrow of its value"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"a span",
              program("var b := new OwningBuffer<int>(4); var d := new OwningBuffer<int>(4); "
                      "var s := d.AsSpan(); if c then s := b.AsSpan(); end; Drop(move b); var "
                      "t := s[0]; d.Dispose(); return t;",
                      "static method Drop(owned b: OwningBuffer<int>) => b.Dispose();")}},
            "cannot consume `b` here: `s` may hold a borrow of its value"),
        std::string());
}

// *Field paths* clause 4: the sources go "into a re-borrow" and into the next value.
BEZEL_TEST(borrow_local_union_of_stores, borrow_read_out_of_the_holder_spec_39_2) {
    const std::string start = "var x := new Q(1); var v := Mk(y); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"a component, with no store in an arm",
              program("var x := new Q(1); var v := Mk(x); var b := v.Item; var n := Eat(move "
                      "x); return n + b.N;")},
             {"a component", program(start + "if c then v := Mk(x); end; var b := v.Item; var "
                                             "n := Eat(move x); return n + b.N;")},
             {"a result of a call on a component",
              program(start + "if c then v := Mk(x); end; var b := v.Item.Me(); var n := "
                              "Eat(move x); return n + b.N;")}},
            "cannot consume `x` here: `b` may hold a borrow of its value"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"a second local",
              program(start + "var w := Mk(y); if c then w := Mk(x); end; v := w;" + kEnd)},
             {"an element in a record",
              program("var x := new Q(1); var a: [2]Q := [y, y]; if c then a := [x, y]; end; "
                      "var v := new View(a[0], 1);" + kEnd)}},
            kConsume),
        std::string());
}

// The consume table's frozen rows: an `owned` argument, a marked transfer into a binding,
// and the overwrite that disposes the value (K3.11, K5.2).
BEZEL_TEST(borrow_local_union_of_stores, every_frozen_consume_spec_39_2) {
    const std::string start = "var x := new Q(1); var v := Mk(y); if c then v := Mk(x); end; ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"overwrite", program(start + "x := new Q(7); return x.N + v.Item.N;")},
             {"marked transfer",
              program(start + "var z := move x; return z.N + v.Item.N;")},
             {"holder passed afterwards",
              program(start + "var n := Eat(move x); return n + Tag(v);",
                      "static method Tag(v: View): int => v.Item.N;")},
             // K5 clause 5 (v0.388): the handler is entered "with each state that the
             // statement reaches before it completes", here after the consume and
             // before the store that gives `v` another value.
             {"handler entered after the consume and before the store",
              program(start + "var n := 0; try v := Risky(move x, y); n := v.Item.N; catch e: "
                              "Exception => n := v.Item.N; end try; return n;",
                      "static method Risky(owned q: Q, y: Q): View if q.N > 0 then throw new "
                      "Exception(\"no\"); end; return new View(y, 2); end Risky;")}},
            kConsume),
        std::string());
}

// CONTROL (green before the fix). "A whole-value assignment gives the location the
// assigned value's set" (§9.7): a later store ends what an earlier one gave, and a path
// that leaves the body reaches no later use. Red under a count that adds the sources of
// every store in the text and retires none. The last body: a local that starts as `null`
// adopts the state "of the first non-null such assignment" (§36.3), and a plain `out`
// stores a borrow there (§39.1), so the next store displaces nothing that the local owns.
// Red under a rule that reads a local as owned after a call wrote it unless it held a
// borrow before (e2fea52a8 as it was reviewed).
BEZEL_TEST(borrow_local_union_of_stores, later_store_ends_the_borrow_spec_9_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"stored back in the arm",
              program(kStart + "if c then v := new View(x, 1); v := new View(y, 2); end;" + kEnd),
              "10\n"},
             {"the arm returns",
              program(kStart + "if c then v := Mk(x); var r := v.Item.N; return r + Eat(move "
                               "x); end;" + kEnd),
              "7\n"},
             {"stored back in the loop",
              program(kStart + "var k := 0; for var i in 0..<3 do v := new View(x, i); k := k + "
                               "v.Item.N; v := new View(y, i); end; k := k + Eat(move x); "
                               "return k + v.Item.N;"),
              "16\n"},
             {"stored after the arm",
              program(kStart + "var w := new View(x, 4); if c then v := w; end; v := Mk(y);" +
                      kEnd),
              "10\n"},
             {"each arm ends it",
              program(kStart + "var k := 0; if c then k := Eat(move x); else v := Mk(x); k := "
                               "v.Item.N; k := k + Eat(move x); v := Mk(y); end; return k + "
                               "v.Item.N;"),
              "11\n"},
             {"used, then stored",
              program(kStart + "if c then v := v with (Item := x); end; var k := v.Item.N; v := "
                               "new View(y, 1); k := k + Eat(move x); return k + v.Item.N;"),
              "15\n"},
             {"local that starts as `null`, written through a plain `out`, stored again",
              program("var hit: Q? := null; Pick(y, out hit); var first := hit; hit := "
                      "v0.Item; return (if first <> null then first.N else 0) + hit.N;",
                      "static method Pick(q: Q, out g: Q?) g := q; end Pick;"),
              "16\n"}}),
        std::string());
}

// CONTROL (green before the fix). K5 clause 3: "the K4.2 site-announced kills ... are
// unfrozen", and §39.3 refuses the use only where "every value in the holder's source set
// has been so disposed". The run takes the path that did not store. Red under a rule that
// reads every end of the binding as a consume.
BEZEL_TEST(borrow_local_union_of_stores, explicit_disposal_is_not_frozen_spec_39_2) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"a record",
              program("var x := new Q(1); var v := Mk(y); if c then v := Mk(x); end; "
                      "x.Dispose(); return v.Item.N;",
                      "", /*both=*/false),
              "4\n"},
             {"a span",
              program("var b := new OwningBuffer<int>(4); var d := new OwningBuffer<int>(4); "
                      "var s := d.AsSpan(); if c then s := b.AsSpan(); end; b.Dispose(); var t "
                      ":= s[0]; d.Dispose(); return t;",
                      "", /*both=*/false),
              "0\n"}}),
        std::string());
}
