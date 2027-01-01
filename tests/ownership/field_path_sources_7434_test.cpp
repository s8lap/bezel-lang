// Issue #7434 — `var b := a.F; var c := move a.F; Domain.Spawn(W, move c); b.M();` was
// accepted: `b` had the source `a` only, and nothing said that `c` holds its object.
//
// §39.2 *Field paths*: a source of a local borrow is a path, and a `move` rewrites it.
// *What a field path freezes*: "A binding may not be consumed at a frozen row of the
// consume table while a live local borrow has a source that begins with that binding".
// §39.3 *Use after a certain end*: a use of a borrow "is a compile error where every
// source the borrow has on every path to the use is ended".
//
// The worked shapes, the admitted ones included, are the corpus cases `s28_3_9_01*` and
// `s28_7_00*`. These rows hold the forms and the bodies that those cases lack. The spec
// revision is v0.387 where no other is named.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAot;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
public class Q
  public N: int := 1;
  public method Me(): Q => this; public method Take(owned q: Q): int q.Dispose(); return N; end Take;
end Q;
public class R
  public owned F: Q? := new Q();
  public owned G: Q := new Q();
end R;
public class S
  public owned H: R := new R();
end S;
public record View(Item: Q, Tag: int);
public class Program
  public owned Mine: Q? := new Q();
  static method Eat(owned q: Q) q.Dispose(); end Eat;
  static method EatR(owned r: R) r.Dispose(); end EatR; static method Look(q: Q): int => q.N;
  )" + member + R"(
  static method Run(c: bool, p: R): int
    )" + body + R"(
  end Run;
  public static method Main(): int
    using var r := new R();
    return Run(true, r);
  end Main;
end Program;
)";
}

// The program prints what `Run` returns.
std::string shown(const std::string& body, const std::string& type = "",
                  const std::string& member = "") {
    std::string all = program(body, member);
    all.replace(all.find("return Run(true, r);"), 20, "Console.WriteLine(Run(true, r)); return 0;");
    return all.insert(all.find("public class Program"), type);
}

// The needle of the freeze: which value may not go, and which borrow holds it.
std::string held(const std::string& value, const std::string& borrow) {
    return "cannot transfer or overwrite `" + value + "`: `" + borrow + "`, read from";
}

}  // namespace

BEZEL_TEST(field_path_sources_7434, value_taken_from_a_field_is_frozen_spec_39_2) {
    const std::string take = "var a := new R(); var b := a.F!; var x := (move a.F)!; ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"argument", program(take + "Eat(move x); return b.N;")},
             {"record over the borrow",
              program("var a := new R(); var v := new View(a.F!, 1); var x := (move a.F)!; "
                      "Eat(move x); return v.Item.N;")},
             {"closure over the borrow",
              program(take + "var f := lambda() => b.N; Eat(move x); return f();")},
             {"result of a call on it",
              program("var a := new R(); var b := a.F!.Me(); var x := (move a.F)!; Eat(move x); "
                      "return b.N;")},
             {"collection", program(take + "using var l := new OwningArray<Q>(); l.Add(move x); "
                                           "return b.N;")},
             {"return", program(take + "try return Give(move x); finally Console.WriteLine(b.N); "
                                       "end try;",
                                "static method Give(owned q: Q): int q.Dispose(); return 1; end "
                                "Give;")},
             {"parameter's field", program("var b := p.F!; var x := (move p.F)!; Eat(move x); "
                                           "return b.N;")},
             {"loop", program("var a := new R(); var b := a.F!; var n := 0; while n < 2 do n := n "
                              "+ b.N; if n = 2 then var x := (move a.F)!; Eat(move x); end; end; "
                              "return n;")},
             {"one arm", program(take + "if c then Eat(move x); else x.Dispose(); end; "
                                        "return b.N;")},
             // The `finally` runs on the way out of the loop, where a loop of its own
             // must not hide the `break` (the second review's `jump`).
             {"`break` through a `finally` that loops",
              program("var a := new R(); var b := a.F!; while true do try var x := (move "
                      "a.F)!; Eat(move x); break; finally var i := 0; while i < 2 do i := i + "
                      "1; end; end try; end; return b.N;")}},
            held("x", "b").substr(0, 33)),
        std::string());
    // §37.4: a `using var` over a borrow keeps it live "exactly as if it were used at
    // every point up to that end" of its scope, a `return` before that end included.
    BEZEL_EXPECT_EQ(
        notRefused({{"under a pin", program("using var b := p.F!; var x := (move p.F)!; "
                                            "Eat(move x); return 1;")}},
                   held("x", "b")),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"directly", program("var a := new R(); var b := a.F!; Eat((move a.F)!); "
                                  "return b.N;")},
             // K5 clause 5 (v0.388): the handler is entered "with each state that the
             // statement reaches before it completes", here after the transfer and
             // before the store that gives `b` another value.
             {"handler entered after the transfer and before the store",
              shown("var a := new R(); var k := new Kp(); var b := a.F!; var n := 0; try b := "
                    "k.Swap((move a.F)!); n := b.N; catch e: Exception => n := b.N; end try; "
                    "return n;",
                    "public class Kp public owned G: Q := new Q(); public method Swap(owned q: "
                    "Q): Q if q.N > 0 then throw new Exception(\"no\"); end; return G; end "
                    "Swap; end Kp;")}},
            held("a.F", "b")),
        std::string());
}

// An operand that a call has evaluated is a borrow the call uses: a later argument of the
// same call may not transfer what it refers to.
BEZEL_TEST(field_path_sources_7434, operand_of_the_same_call_is_live_spec_39_2) {
    const std::string both =
        "static method Both(a: Q, owned q: Q): int q.Dispose(); return a.N; end Both;";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"earlier argument", program("return Both(p.F!, (move p.F)!);", both)},
             {"receiver", program("return p.F!.Take((move p.F)!);")},
             {"expression body",
              program("return Sum(p);", both + " static method Sum(p: R): int => Both(p.F!, "
                                               "(move p.F)!);")}},
            "cannot transfer or overwrite `p.F`: an earlier operand of the same call, read "
            "from `p.F`"),
        std::string());
}

// Clause 5: the value goes from place to place, and the source with it.
BEZEL_TEST(field_path_sources_7434, source_follows_the_value_spec_39_2) {
    const std::string take = "var a := new R(); var b := a.F!; ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"second local", program(take + "var x := (move a.F)!; var y := move x; Eat(move y); "
                                             "return b.N;")},
             {"field of another holder",
              program(take + "var x := (move a.F)!; var d := new R(); d.F := x; EatR(move d); "
                             "return b.N;")},
             {"left operand of `??`", program(take + "var y := (move a.F) ?? new Q(); Eat(move y); "
                                                     "return b.N;")},
             {"two fields deep",
              program("var o := new S(); var b := o.H.F!; var h := o.H; var x := (move h.F)!; "
                      "Eat(move x); return b.N;")}},
            "cannot transfer or overwrite `"),
        std::string());
}

BEZEL_TEST(field_path_sources_7434, use_after_a_certain_end_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"taker disposed", program("var a := new R(); var b := a.F!; var x := (move a.F)!; "
                                        "x.Dispose(); return b.N;")},
             {"taker discarded", program("var a := new R(); var b := a.F!; var x := (move a.F)!; "
                                         "_ := x; return b.N;")},
             {"taker out of scope", program("var a := new R(); var b := a.F!; do using var x := "
                                            "(move a.F)!; end do; return b.N;")},
             {"another holder overwritten",
              program("var a := new R(); var b := a.F!; var d := new R(); d.F := (move a.F); d.F "
                      ":= null; return b.N;")},
             {"each arm its own end",
              program("var a := new R(); var b := a.F!; if c then a.F := null; else var x := (move "
                      "a.F)!; x.Dispose(); end; return b.N;")},
             // A value lent to a plain parameter is not transferred: it ends with the
             // full expression that moved it (§39.2 *Field paths* clause 5, "An owned
             // value that is never bound counts as bound to a hidden local").
             {"lent and never bound",
              program("var a := new R(); var b := a.F!; var n := Look((move a.F)!); return n + "
                      "b.N;")},
             // §39.3: "invoking the closure" is a use, and so is a "lambda literal
             // written as the argument" of a call-bounded parameter.
             {"closure formed after the end, then called",
              program("var a := new R(); var b := a.F!; a.F := null; var show := lambda() => "
                      "b.N; return show();")},
             {"closure local passed to a call-bounded parameter",
              program("var a := new R(); var b := a.F!; var show := lambda() => b.N; a.F := "
                      "null; return Do(show);", "static method Do(g: () -> int): int => g();")},
             {"closure literal passed to a call-bounded parameter",
              program("var a := new R(); var b := a.F!; a.F := null; return Do(lambda() => "
                      "b.N);", "static method Do(g: () -> int): int => g();")},
             // §39.3 *A borrow found `null`* (v0.389, #11646): a path on which the borrow
             // is `null` gives it no source, and "Where paths join, the borrow has the
             // sources that it has on any of them".
             {"`null` on the other path",
              program("var a := new R(); var b: Q? := null; if c then b := a.F; end; a.F := "
                      "null; return (if b <> null then b.N else 0);")},
             {"one arm of the value is `null`",
              program("var a := new R(); var b := (if c then a.F else null); a.F := null; "
                      "return (if b <> null then b.N else 0);")},
             {"copy of a local that holds `null` on the other path",
              program("var a := new R(); var z: Q? := null; var b := a.F; if c then b := z; "
                      "end; a.F := null; return (if b <> null then b.N else 0);")},
             {"found `null` on a path that meets another",
              program("var a := new R(); var b := a.F; var n := 0; if b <> null then n := 1; "
                      "end; a.F := null; return (if b = null then n else 2);")},
             {"disposed, then a `break` through a `finally` that loops",
              program("var a := new R(); var b := a.F!; var x := (move a.F)!; while true do try "
                      "if b.N < 5 then break; end; finally var i := 0; while i < 3 do i := i + "
                      "1; end; end try; end; x.Dispose(); return b.N;")}},
            "use of `b` after the value it borrows has ended: `a.F` was read at line"),
        std::string());
}

// Bodies that run on the parent. Each is refused, or stops the compiler, under a dataflow
// that has the wrong exit of a loop or a `try`, takes a `null` for a value, follows two
// lambdas that capture each other for ever, or keeps a path for every node of a tree.
BEZEL_TEST(field_path_sources_7434, valid_bodies_are_kept_spec_39_2) {
    const std::string take = "var b := p.F!; var x := move p.F; ";
    const std::string tree =
        "public class T public N: int := 7; public owned A: T?; public owned B: T?; public owned "
        "C: T?; public owned D: T?; public owned E: T?; end T;";
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"`while true` left by `break`",
              shown("var b := p.F!; var n := 0; while true do b := p.F!; if n = 2 then break; end; "
                    "n := n + 1; var x := (move p.F)!; p.F := new Q(); Eat(move x); end; return "
                    "b.N;"), "1\n"},
             {"overwrite of a variable that is `null`",
              shown(take + "if x is null then x := new Q(); end; return b.N;"), "1\n"},
             {"`continue` through a `finally`",
              shown("var b := p.F!; var n := 0; for var i in 0..<3 do try n := n + b.N; var x := "
                    "(move p.F)!; Eat(move x); if i < 2 then continue; end; finally p.F := new "
                    "Q(); b := p.F!; end try; end; return n + b.N;"), "4\n"},
             {"two lambdas that capture each other",
              shown("var g: ((int) -> int)? := null; var f := lambda(n: int): int => (if n = 0 "
                    "then 0 else g!(n - 1)); g := lambda(n: int): int => (if n = 0 then 0 else "
                    "f(n - 1)); var k := f(4); g := null; return p.F!.N + k;"), "1\n"},
             {"walk down a tree",
              shown("using var t := new T(); t.C := new T(); var s := t; while s.A <> null or s.B "
                    "<> null or s.C <> null or s.D <> null or s.E <> null do if s.A <> null then "
                    "s := s.A!; elif s.B <> null then s := s.B!; elif s.C <> null then s := s.C!; "
                    "elif s.D <> null then s := s.D!; else s := s.E!; end; end; return s.N;",
                    tree), "7\n"}}),
        std::string());
}

// Bodies that the second and third reviews found refused, each by a rule that the spec
// does not have. Second: a value whose type holds no borrow has no source (§3.6), a
// `return` hands its value to the caller and no handler of the same `try` runs after it,
// and a parameter that only one path reassigns keeps its first source on the other.
// Third, the five causes of the refuted `narrow #7434` commit fc184a895:
//  - §36.5 row 5: a bare `T` result has the receiver "together with every plain parameter
//    whose declared type mentions `T`" as its sources, not every argument;
//  - §36.5 row 4: an instance callee's result has "source = the receiver", also where the
//    receiver is a value that holds no borrow;
//  - §39.3: a closure "reads the variable when it is invoked", not where it is formed;
//  - §39.3 *Use after a certain end*: "every source the borrow has on every path to the
//    use is ended", so a null test takes no live source away;
//  - §9.5: `with` gives "a copy with the named fields replaced".
// Fourth, the causes of the refuted `narrow #7434` commit ecdc5237a, which gave a source
// wherever the type or the producer was not known to have none:
//  - §39.1: only a `ref` or plain `out` location "whose type, after substitution, can
//    carry a borrow" receives the call's borrows, so one of an `int`, an enum or a record
//    of values has none, and the recipient of an `out owned` formal owns its value
//    (§22.4);
//  - §39.1: at a function type "an `out` location carries the empty set";
//  - §3.6: "only a record, an inline array [...] or a choice can hold borrows", through a
//    borrow-carrying part, so `DictionaryEntry<string, int>` and `ExceptionInfo` hold none;
//  - §36.4's announcement table, row 2: the invocation of a function value whose return
//    type is mint-announcing gives an owned frame, and *Pending tasks* clause 4: "A task
//    has certainly settled after an `await` of the task".
// Red under a pass that gives a location or a value a source unless its type is known to
// hold none: ecdc5237a as it was reviewed refuses the last eight bodies at the take.
BEZEL_TEST(field_path_sources_7434, bodies_that_reviews_found_refused_are_kept_spec_39_2) {
    const std::string box =
        "public class Box<T> where T: class private _v: T; public constructor(v: T) _v := v; "
        "end constructor; public method Find(q: Q): T => _v; end Box;";
    const std::string hd =
        "public class Hd public owned D: Dictionary<string, int>? := new Dictionary<string, "
        "int>(); end Hd;";
    const std::string eatD =
        "static method EatD(owned d: Dictionary<string, int>) d.Dispose(); end EatD;";
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"count of a collection that is replaced",
              shown("using var h := new Bag(); h.Xs.Add(new Q()); var n := h.Xs.Count; h.Xs := "
                    "new OwningArray<Q>(); return n + h.Xs.Count;",
                    "public class Bag public owned Xs: OwningArray<Q> := new OwningArray<Q>(); "
                    "end Bag;"), "1\n"},
             {"record of values read from a field that is taken",
              shown("var v := new Pt(p.F!.N, 2); var x := (move p.F)!; Eat(move x); return v.X + "
                    "v.Y;", "public record Pt(X: int, Y: int);"), "3\n"},
             {"`return` of the moved value in a `try` whose handler uses the borrow",
              shown("using var q := Rent(p); return q.N;", "",
                    "static method Check(q: Q) if q.N < 0 then throw new Exception(\"bad\"); "
                    "end; end Check; static method Rent(r: R): owned Q var b := r.F!; try "
                    "Check(b); return (move r.F)!; catch e: Exception => do "
                    "Console.WriteLine(b.N); return new Q(); end; end try; end Rent;"), "1\n"},
             {"parameter reassigned on one path",
              shown("return Last(p.G, p, 0);", "",
                    "static method Last(q: Q, r: R, k: int): int var n := 0; while k > 0 do q "
                    ":= r.F!; n := n + q.N; r.F := new Q(); k := k - 1; end; if n = 0 then n := "
                    "q.N; end; return n; end Last;"), "1\n"},
             {"bare `T` result of an instance method, the argument's type without `T`",
              shown("using var o := new S(); var bx := new Box<S>(o); var r := bx.Find(p.F!); "
                    "Eat((move p.F)!); return r.H.G.N;", box), "1\n"},
             {"bare `T` result of a static method, the argument's type without `T`",
              shown("using var o := new S(); var r := Pick<S>(o, p.F!); Eat((move p.F)!); return "
                    "r.H.G.N;", "", "static method Pick<T>(a: T, b: Q): T return a; end Pick;"),
              "1\n"},
             // §36.6 caller-side clause 2: an argument whose type "mentions the returned
             // parameter only in parameter slots [...] contributes no constraint".
             {"bare `T` result, a predicate that captures the borrow",
              shown("using var xs := new Array<Q>(); xs.Add(p.G); var b := p.F!; var r := "
                    "First<Q>(xs, lambda(q: Q) => q.N >= b.N); Eat((move p.F)!); return r.N;",
                    "", "static method First<T>(xs: Array<T>, f: (T) -> bool): T return "
                        "xs[0]; end First;"), "1\n"},
             {"result of an instance method of a record of values",
              shown("var k := new Kd(3); var r := k.Deflt(p.F!); Eat((move p.F)!); return r.N + "
                    "k.Id;",
                    "public static class St public static owned readonly Q0: Q := new Q(); end "
                    "St; public record Kd(Id: int) public method Deflt(q: Q): Q => St.Q0; end "
                    "Kd;"), "4\n"},
             {"closure formed after the end, the variable assigned again before the call",
              shown("var h := new R(); var cur := h.F!; var n := cur.N; h.F := new Q(); var show "
                    ":= lambda() => cur.N; cur := h.F!; return n + show();"), "2\n"},
             {"closure stored after the end, the variable assigned again before the call",
              shown("var h := new R(); var cur := h.F!; var n := cur.N; var show := lambda() "
                    "=> cur.N; h.F := new Q(); var kept := show; cur := h.F!; return n + "
                    "kept();"), "2\n"},
             {"closure formed after the end and never called",
              shown("var h := new R(); var b := h.F!; var n := b.N; h.F := null; var show := "
                    "lambda() => b.N; return n;"), "1\n"},
             {"null test of the taker where another path's source has ended",
              shown("var h := new R(); var b: Q? := null; var t: Q? := null; var n := 3; if c "
                    "then b := h.F; t := move h.F; else p.G := new Q(); b := p.G; p.G := new "
                    "Q(); end; if t = null then if b <> null then n := b!.N; end; end; return "
                    "n;"), "3\n"},
             {"`with` that replaces the one component that holds a borrow",
              shown("var v := new View(p.F!, 3); var w := v with (Item := p.G); Eat((move "
                    "p.F)!); return w.Item.N + w.Tag;"), "4\n"},
             {"`with` assigned back to the record it copies",
              shown("var v := new View(p.F!, 3); v := v with (Item := p.G); Eat((move p.F)!); "
                    "return v.Item.N + v.Tag;"), "4\n"},
             // §39.1: an `out` location gets what the call's operands contribute; "the
             // current value" counts for a `ref` argument only.
             {"`out` argument onto a borrow whose value was transferred",
              shown("p.F := new Q(); var b := p.F!; var n := b.N; Eat((move p.F)!); Fill(p, out "
                    "b); return n + b.N;", "",
                    "static method Fill(r: R, out q: Q) q := r.G; end Fill;"), "2\n"},
             // §3.6: a builtin value type holds no borrow, whatever it was computed from.
             {"`TimeSpan` computed from the field's value, then the take",
              shown("var d := Dur(p.F!); Eat((move p.F)!); return (if d.TotalSeconds > 0.5 "
                    "then 2 else 3);", "",
                    "static method Dur(q: Q): TimeSpan => TimeSpan.FromSeconds(1.0);"), "2\n"},
             // §39.2 *In a generic body* (v0.389, #11645): a use of a borrow of type `T`
             // is judged at each instantiation, and "At any other type there is no
             // borrow, and they ask nothing": here `T` is `int`.
             {"`T`-typed property read in a generic body before the object is taken",
              shown("using var q := new St<int>(); q.Push(4); q.Push(6); return q.Pop();",
                    "public class Nd<T> private _v: T; public owned Next: Nd<T>? := null; public "
                    "constructor(v: T) _v := v; end constructor; public property V: T => _v; end "
                    "Nd; public class St<T> private owned _top: Nd<T>? := null; private owned "
                    "_pool: OwningArray<Nd<T>> := new OwningArray<Nd<T>>(); public method "
                    "Push(v: T) var n := new Nd<T>(v); n.Next := move _top; _top := n; end Push; "
                    "public method Pop(): T var v := _top!.V; var n := (move _top)!; _top := "
                    "move n.Next; _pool.Add(move n); return v; end Pop; end St;"), "6\n"},
             // §39.3 *A borrow found `null`* (v0.389, #11646): it "refers to no value and
             // has no source".
             {"borrow found to be `null`, then a write to its field",
              shown("p.F := null; var old := p.F; if old <> null then return 1; end; p.F := new "
                    "Q(); return (if old = null then 7 else 8);"), "7\n"},
             {"plain `out` of an `int`, then the argument is taken from its field",
              shown("Num(p.F!, out var n); Eat((move p.F)!); return n + 4;", "",
                    "static method Num(q: Q, out n: int) n := q.N; end Num;"), "5\n"},
             {"plain `out` of a record of values and of an enum",
              shown("Sz(p.F!, out var pt, out var k); Eat((move p.F)!); return pt.X + (if k = "
                    "Kd.B then 2 else 0);",
                    "public record Pt(X: int, Y: int); public enum Kd A, B; end Kd;",
                    "static method Sz(q: Q, out pt: Pt, out k: Kd) pt := new Pt(q.N, 2); k := "
                    "Kd.B; end Sz;"), "3\n"},
             {"recipient of an `out owned` formal",
              shown("Twin(p.F!, out var z); Eat((move p.F)!); var n := z.N; Eat(move z); "
                    "return n + 5;", "",
                    "static method Twin(q: Q, out owned z: Q) z := new Q(); end Twin;"), "6\n"},
             {"plain `out` of a function type",
              shown("Fn(p.F!, out var f); Eat((move p.F)!); return f();", "",
                    "static method Eight(): int => 8; static method Fn(q: Q, out f: () -> int) "
                    "f := Eight; end Fn;"), "8\n"},
             {"`TryGetValue` of a dictionary of `int`, then the dictionary is taken",
              shown("using var h := new Hd(); h.D![\"a\"] := 4; var ok := "
                    "h.D!.TryGetValue(\"a\", out var v); EatD((move h.D)!); return (if ok then "
                    "v! else 0);", hd, eatD), "4\n"},
             {"entry of a dictionary of values, then the dictionary is taken",
              shown("using var h := new Hd(); h.D![\"a\"] := 4; var e := h.D!.First(); "
                    "EatD((move h.D)!); return e.Value;", hd, eatD), "4\n"},
             {"`ExceptionInfo` that a method of the taken object gave",
              shown("using var h := new Hx(); var o := h.D!.Wm(); EatN((move h.D)!); return "
                    "o.Message.Length;",
                    "public class Nd public method Wm(): ExceptionInfo => new "
                    "ExceptionInfo(\"T\", \"msg\", \"\"); end Nd; public class Hx public owned "
                    "D: Nd? := new Nd(); end Hx;",
                    "static method EatN(owned x: Nd) x.Dispose(); end EatN;"), "3\n"},
             {"task that the call of a function value mints, awaited before the take",
              shown("return As().Result;", "",
                    "static async method Nm(q: Q): Task<int> await Task.Delay(1); return q.N; "
                    "end Nm; static async method As(): Task<int> using var r := new R(); var b "
                    ":= r.F!; var g: (Q) -> Task<int> := Nm; using var a := g(b); var n := "
                    "await a; Eat((move r.F)!); return n + 6; end As;"), "7\n"}}),
        std::string());
}

// §36.5: what a call's result may be a borrow of. Row 5 reads the declaration that the
// callee implements; a function value's result has "the function value's source set"
// and "the sources every plain (non-`owned`) argument contributes"; a value type that
// holds borrows "carries the sources row 4 gives that kind"; and a plain `out` location
// takes what the arguments contribute (§39.2 *Field paths* clause 4).
BEZEL_TEST(field_path_sources_7434, call_result_has_the_sources_of_its_row_spec_36_5) {
    const std::string chooser =
        "public interface ICh<C> method Pick(a: C, b: C): C; end ICh; public class QCh: ICh<Q> "
        "public method Pick(a: Q, b: Q): Q => b; end QCh;";
    const std::string after = " Eat((move p.F)!); return r.N;";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"bare `T`, the argument's type is `T`",
              shown("var bx := new Box<Q>(p.G); var r := bx.Or(p.F!);" + after,
                    "public class Box<T> where T: class private _v: T; public constructor(v: T) "
                    "_v := v; end constructor; public method Or(o: T): T => o; end Box;")},
             {"implementation of a bare `T` declaration, called on the class",
              shown("var vc := new QCh(); var r := vc.Pick(p.G, p.F!);" + after, chooser)},
             {"the same, dispatched through the interface",
              shown("var vc := new QCh(); var ch: ICh<Q> := vc; var r := ch.Pick(p.G, p.F!);" +
                    after, chooser)},
             {"function value, plain argument",
              shown("var f := lambda(a: Q): Q => a; var r := f(p.F!);" + after)},
             {"bare `T`, a function that hands the borrow out",
              shown("var b := p.F!; var r := Ap<Q>(lambda() => b);" + after, "",
                    "static method Ap<T>(f: () -> T): T => f();")},
             {"extension method, the receiver",
              shown("var r := p.F!.Other(p.G);" + after,
                    "public extension Q public method Other(q: Q): Q => this; end;")},
             {"record result of a static method",
              shown("var r := Mk(p.G, p.F!); Eat((move p.F)!); return r.Item.N;", "",
                    "static method Mk(a: Q, b: Q): View => new View(b, a.N);")},
             {"plain `out` location",
              shown("var ok := p.Fnd(p.F!, out var r); Eat((move p.F)!); return (if ok then r.N "
                    "else 0);",
                    "public extension R public method Fnd(q: Q, out g: Q): bool g := q; return "
                    "true; end Fnd; end;")},
             // §39.1: "a class or interface type [...] or a borrow-bearing record", and
             // "the current value of every such `ref` argument".
             {"plain `out` location of a record that holds a borrow",
              shown("p.Vw(p.F!, out var r); Eat((move p.F)!); return r.Item.N;",
                    "public extension R public method Vw(q: Q, out g: View) g := new View(q, "
                    "1); end Vw; end;")},
             {"`ref` location",
              shown("var r := p.G; p.Sel(p.F!, ref r); Eat((move p.F)!); return r.N;",
                    "public extension R public method Sel(q: Q, ref g: Q) g := q; end Sel; "
                    "end;")}},
            held("p.F", "r")),
        std::string());
}

// §9.5: the copy keeps "their values from the source record" in the components that are
// not named, and holds each new value.
BEZEL_TEST(field_path_sources_7434, with_copy_holds_what_stays_and_what_is_new_spec_9_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"the borrow stays", shown("var v := new View(p.F!, 3); var w := v with (Tag := 9); "
                                        "Eat((move p.F)!); return w.Item.N;")},
             {"the new value is the borrow",
              shown("var v := new View(p.G, 3); var w := v with (Item := p.F!); Eat((move "
                    "p.F)!); return w.Item.N;")},
             {"one of two components replaced",
              shown("var o := new S(); var v := new Two(p.F!, p.G); var w := v with (B := "
                    "o.H.G); Eat((move p.F)!); return w.A.N;", "public record Two(A: Q, B: Q);")}},
            held("p.F", "w")),
        std::string());
}

// §39.3 names "a value that holds the borrow (a span over it, a borrow-bearing record or
// choice, §9.7)" as a holder, and a "member access through it" as a use. A record built
// from its positional fields holds the path as it was given (§39.2 *Field paths* clause 4).
BEZEL_TEST(field_path_sources_7434, record_that_holds_the_borrow_is_a_holder_spec_39_3) {
    const std::string made = "var h := new R(); var v := new View(h.F!, 1); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field overwritten", program(made + "h.F := null; return v.Item.N;")},
             {"taker disposed", program(made + "var x := (move h.F)!; x.Dispose(); return "
                                               "v.Item.N;")},
             {"component that holds no borrow", program(made + "h.F := null; return v.Tag;")},
             {"passed on", program(made + "h.F := null; return Tag(v);",
                                   "static method Tag(v: View): int => v.Tag + v.Item.N;")},
             {"generic record", shown("var h := new R(); var v := new Bx<Q>(h.F!, 1); h.F := "
                                      "null; return v.V.N;",
                                      "public record Bx<T>(V: T, Tag: int);")}},
            "use of `v` after the value it borrows has ended: `h.F` was read at line"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"copy of the record", program(made + "var w := v; h.F := null; return "
                                                          "w.Item.N;")},
                    {"record of the record",
                     shown(made + "var w := new Outer(v, 2); h.F := null; return w.In.Item.N;",
                           "public record Outer(In: View, K: int);")}},
                   "use of `w` after the value it borrows has ended: `h.F` was read at line"),
        std::string());
}

// Every kind of body is checked, a lambda's included.
BEZEL_TEST(field_path_sources_7434, every_body_is_checked_spec_39_2) {
    const std::string body = "var b := Mine!; var x := (move Mine)!; Eat(move x); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"instance method", program("return 0;", "public method Go(): int " + body +
                                                          "return b.N; end Go;")},
             {"constructor", program("return 0;", "public N: int; public constructor() " + body +
                                                      "N := b.N; end constructor;")},
             {"destructor", program("return 0;", "destructor " + body +
                                                     "Console.WriteLine(b.N); end destructor;")},
             {"getter", program("return 0;", "public property P: int get => do " + body +
                                                 "return b.N; end; end P;")},
             {"expression body",
              program("return 0;", "public method Sum(): int => (var b := Mine!; var x := (move "
                                   "Mine)!; Look(b) + Tell(move x) + b.N); static method "
                                   "Tell(owned q: Q): int q.Dispose(); return 1; end Tell;")},
             {"lambda", program("var f := lambda(a: R) => do var b := a.F!; var x := (move a.F)!; "
                                "Eat(move x); return b.N; end; return f(p);")}},
            held("x", "b")),
        std::string());
}

// "The diagnostic names the borrow, the field it was read from, the `move` that took the
// value, and the surviving use." §39.3 asks for the use, the borrow, the field and the end.
BEZEL_TEST(field_path_sources_7434, diagnostics_name_all_parts_spec_39_2) {
    const std::string begin = "var a := new R();\nvar b := a.F!;\nvar x := (move a.F)!;\n";
    const auto text = [](const std::string& source) {
        std::string all;
        const auto r = runAot(source);
        for (const auto& d : r.diagnostics.diagnostics()) all += d.message;
        return all;
    };
    const std::string frozen = text(program(begin + "Eat(move x);\nreturn b.N;"));
    BEZEL_EXPECT_TRUE(
        frozen.find("cannot transfer or overwrite `x`: `b`, read from `a.F` at line 23, refers "
                    "to this value or to something inside it, which the `move` at line 24 took "
                    "out of the field, and is used later at line 26") != std::string::npos);
    const std::string ended = text(program(begin + "x.Dispose();\nreturn b.N;"));
    BEZEL_EXPECT_TRUE(
        ended.find("`a.F` was read at line 23, and that value ended with the disposal of `x` at "
                   "line 25, on every path to this use") != std::string::npos);
}
