// What a captured variable and a closure borrow, for the consume-site freeze.
//
// §27.5 (v0.388): "A captured variable therefore has one source set at every read,
// inside or outside the lambda: the union over every assignment to it, in the
// declaring body or in any lambda body". §39.1 provenance clause 1 (v0.388): "It
// holds, for this count and wherever else its source set is read, every value it is
// ever assigned", and "a lambda's captures include the free bindings of every lambda
// nested in its body". §39.2 (v0.388): consuming an owned binding "while a live local
// borrow of its current value exists is a compile error".
//
// Each refused program below was accepted before. It read freed memory, or it is
// one that the sentences above refuse and that ran clean: the programs of the
// `holds every value` row, and `result of the closure` in the `free binding` row
// (provenance clause 4: "Invoking a function value yields a value carrying the
// invoked value's set").
#include <string>
#include <tuple>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefusedChecked;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& methods, const std::string& body,
                    const std::string& types = "") {
    return R"(module M;
public class Q
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Q;
public record View(Item: Q, Tag: int);
public record Two(A: Q, B: Q, Tag: int);
public choice Pick One(Item: Q), Nil; end Pick;
public choice Num Of(K: int, Item: Q), NoNum; end Num;
public choice Txt Says(T: string, Item: Q), NoTxt; end Txt;
public class Holder
  public F2: () -> int := lambda(): int => 2;
  public property Pf: () -> int := lambda(): int => 4;
  public method MakeFn(): () -> int => lambda(): int => 3;
end Holder;
)" + types + R"(public class Program
  static method Eat(owned q: Q): int
    var n := q.N; q.Dispose(); return n;
  end Eat;
  static method EatH(owned h: Holder) h.Dispose(); end EatH;
  static method EatF(owned a: Array<() -> int>) a.Dispose(); end EatF;
  static method MkFn(q: Q, out f: () -> int) f := lambda(): int => 1; end MkFn;
  static method SetFn(q: Q, ref f: () -> int) f := lambda(): int => 5; end SetFn;
  static method MkO(q: Q, out owned r: Q) r := new Q(q.N); end MkO;
  static method Sw(ref a: View, ref b: View) var t := a; a := b; b := t; end Sw;
  static method Mk(q: Q): View => new View(q, 1);
  static method Get(q: Q, out r: View) r := new View(q, 1); end Get;
  static method Set(ref r: View, q: Q) r := new View(q, 1); end Set;
  static method Run(f: () -> int): int => f();
  static method Do(f: () -> ()) f(); end Do;
)" + methods + R"(
  static method Go(c: bool, y: Q, p: Two): int
    var x := new Q(1); var v := new View(y, 3); var w := new View(y, 4);
)" + body + R"(
  end Go;
  public static method Main(): int
    using var y := new Q(4);
    var t := 0;
    for var i in 0..<50 do t := t + Go(i mod 2 = 0, y, new Two(y, y, 1)); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)";
}

// `before`, the consume of `x`, then a read of `use`.
std::string reads(const std::string& before, const std::string& use) {
    return program("", "    " + before + "\n    var n := Eat(move x); return n + " + use + ";");
}

const char* const kFreeze = "cannot consume `x` here";

// A record of `int`s with methods, and a record that holds one beside a borrow.
const char* const kShapes = R"(public interface IArea method Area(): int; end IArea;
public record Sq(S: int): IArea
  public method Area(): int => S * S;
  public method Twice(): IArea => new Sq(S * 2);
  public method Near(q: Q, out r: Q) r := q; end Near;
end Sq;
public record Shaped(Item: Q, Shape: Sq);
)";

// A class whose constructor has an `out owned` parameter.
const char* const kParser = R"(public class Parser
  public Ok: bool;
  public constructor(text: string, out owned found: Q)
    Ok := text.Length > 0; found := new Q(text.Length);
  end constructor;
end Parser;
)";

// The labels of the programs that do not compile, run clean under the sanitizer
// and print their total: empty when every program does.
std::string notClean(
    const std::vector<std::tuple<std::string, std::string, std::string>>& programs) {
    std::string out;
    for (const auto& [label, source, total] : programs) {
        const auto r = runAotChecked(source);
        if (!r.ran || r.exitCode != 0 || r.stdoutText != total) out += label + "; ";
    }
    return out;
}

}  // namespace

// A store that a lambda body makes to a captured variable is an assignment to it,
// whatever the way the stored value takes inside the body.
BEZEL_TEST(captured_binding_sources, store_in_a_lambda_body_counts_spec_27_5) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"record",
              reads("var f := lambda() => do v := new View(x, 1); end; f();", "v.Item.N")},
             {"lambda argument",
              reads("Do(lambda() => do v := new View(x, 1); end);", "v.Item.N")},
             {"nested lambda",
              reads("var f := lambda() => do var h := lambda() => do v := new View(x, 1); "
                    "end; h(); end; f();",
                    "v.Item.N")},
             {"class",
              reads("var b := y; var f := lambda() => do b := x; end; f();", "b.N")},
             {"parameter",
              reads("var f := lambda() => do p := new Two(x, y, 1); end; f();", "p.A.N")},
             {"slot",
              reads("var a: [2]Q := [y, y]; var f := lambda() => do a[0] := x; end; f();",
                    "a[0].N")},
             {"with",
              reads("var f := lambda() => do v := v with (Item := x); end; f();", "v.Item.N")},
             {"call result",
              reads("var f := lambda() => do v := Mk(x); end; f();", "v.Item.N")},
             {"out", reads("var f := lambda() => do Get(x, out v); end; f();", "v.Item.N")},
             {"ref", reads("var f := lambda() => do Set(ref v, x); end; f();", "v.Item.N")},
             {"under an if",
              reads("var f := lambda() => do if c then v := new View(x, 1); end; end; f();",
                    "v.Item.N")},
             {"second lambda",
              reads("var f := lambda() => do v := w; end; "
                    "var g := lambda() => do w := new View(x, 1); end; g(); f();",
                    "v.Item.N")},
             {"read by a closure",
              reads("var f := lambda() => do v := new View(x, 1); end; "
                    "var g := lambda(): int => v.Item.N; f();",
                    "g()")},
             {"read by an alias",
              reads("var f := lambda() => do v := new View(x, 1); end; f(); var u := v;",
                    "u.Item.N")}},
            kFreeze),
        std::string());
}

// The stored value by way of the lambda's own locals: a record, a class alias, a
// slot, a constant, a pattern binding, a `for` variable, an `out var`, and a local
// that a lambda nested in the body stores to.
BEZEL_TEST(captured_binding_sources, store_by_way_of_a_local_of_the_lambda_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"record",
              reads("var f := lambda() => do var u := new View(x, 1); v := u; end; f();",
                    "v.Item.N")},
             {"class alias",
              reads("var f := lambda() => do var q := x; v := new View(q, 1); end; f();",
                    "v.Item.N")},
             {"slot",
              reads("var f := lambda() => do var u: [2]Q := [y, y]; u[0] := x; "
                    "v := new View(u[0], 1); end; f();",
                    "v.Item.N")},
             {"constant",
              reads("var f := lambda() => do const u := new View(x, 1); v := u; end; f();",
                    "v.Item.N")},
             {"pattern binding",
              reads("var f := lambda() => do case new View(x, 1) of "
                    "View(var q, _) => v := new View(q, 1); end; end; f();",
                    "v.Item.N")},
             {"case expression binding",
              reads("var f := lambda() => do var k := Pick.One(x); "
                    "v := (case k of One(var q) => new View(q, 1), Nil => w); end; f();",
                    "v.Item.N")},
             {"for variable",
              reads("var f := lambda() => do var a: [2]Q := [x, x]; "
                    "for var q in a do v := new View(q, 1); end; end; f();",
                    "v.Item.N")},
             {"out var",
              reads("var f := lambda() => do Get(x, out var r); v := r; end; f();",
                    "v.Item.N")},
             {"stored by a nested lambda",
              reads("var f := lambda() => do var u := new View(y, 1); "
                    "var h := lambda() => do u := new View(x, 1); end; h(); v := u; end; f();",
                    "v.Item.N")}},
            kFreeze),
        std::string());
}

// A closure counts for what its captured variable holds when the closure is used,
// not for what the variable held where the closure was formed.
BEZEL_TEST(captured_binding_sources, closure_reads_the_variable_when_it_is_used_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"class", reads("var b := y; var g := lambda(): int => b.N; b := x;", "g()")},
             {"record",
              reads("var g := lambda(): int => v.Item.N; v := new View(x, 1);", "g()")},
             {"passed",
              reads("var g := lambda(): int => v.Item.N; v := new View(x, 1);", "Run(g)")},
             {"copied",
              reads("var g := lambda(): int => v.Item.N; var h := g; v := new View(x, 1);",
                    "h()")},
             {"through a second closure",
              reads("var g := lambda(): int => v.Item.N; var h := lambda(): int => g(); "
                    "v := new View(x, 1);",
                    "h()")},
             {"closure stored by a lambda",
              reads("var g := lambda(): int => 0; "
                    "var f := lambda() => do g := lambda(): int => x.N; end; f();",
                    "g()")}},
            kFreeze),
        std::string());
}

// A free binding is one wherever the body names it.
BEZEL_TEST(captured_binding_sources, free_binding_in_any_expression_of_the_body_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"case", reads("var g := lambda(): int => (case x.N of 0 => 0, _ => 1);", "g()")},
             {"interpolation", reads("var g := lambda(): int => $\"{x.N}\".Length;", "g()")},
             {"with", reads("var g := lambda(): int => (w with (Tag := x.N)).Tag;", "g()")},
             {"atom", reads("var g := lambda(): int => (var u := x; u.N);", "g()")},
             {"range", reads("var g := lambda(): int => (0..<x.N).Count();", "g()")},
             {"literal",
              reads("var g := lambda(): int => do var u: [1]int := [x.N]; return u[0]; end;",
                    "g()")},
             {"case of a borrow",
              reads("var b := x; var g := lambda(): int => (case b.N of 0 => 0, _ => 1);",
                    "g()")},
             {"interpolation of a borrow",
              reads("var b := x; var g := lambda(): int => $\"{b.N}\".Length;", "g()")},
             {"result of the closure",
              reads("var f := lambda(): () -> string => do var z := $\"{x.N}\"; "
                    "var h := lambda(): string => z; return h; end; var g := f();",
                    "g().Length")}},
            kFreeze),
        std::string());
}

// "It holds ... every value it is ever assigned ... whatever the assignment's
// position relative to the capture or to the read": a later store to a captured
// variable ends no earlier one, in the declaring body either, and "an alias ...
// initialized from the variable ... takes the whole union". §39.2 (v0.389): "A
// read of it in the declaring body, and a use of a closure that captures it, is
// therefore a later use of each of those borrows, even where an assignment stands
// between the consume and the read."
BEZEL_TEST(captured_binding_sources, captured_binding_holds_every_value_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"record",
              reads("v := new View(x, 1); v := new View(y, 1); "
                    "var g := lambda(): int => v.Item.N;",
                    "g()")},
             {"class",
              reads("var b := x; b := y; var g := lambda(): int => b.N;", "g()")},
             {"read in the declaring body",
              reads("var g := lambda(): int => v.Tag; v := new View(x, 1); var m := v.Item.N; "
                    "v := new View(y, m);",
                    "v.Item.N")},
             {"store of a lambda, then a store in the declaring body",
              reads("var f := lambda() => do v := new View(x, 1); end; f(); "
                    "var m := v.Item.N; v := new View(y, m);",
                    "v.Item.N")},
             {"alias takes the union",
              reads("var b := y; var g := lambda(): int => b.N; var k := g(); var q := b; "
                    "b := x;",
                    "k + q.N")},
             {"store after the consume, read by the closure",
              program("", "    var g := lambda(): int => v.Item.N; v := new View(x, 1); "
                          "var n := Eat(move x); v := new View(y, 1); return n + g();")},
             {"store after the consume, read in the declaring body",
              program("", "    var g := lambda(): int => v.Item.N; v := new View(x, 1); "
                          "var n := g() + Eat(move x);\n"
                          "    v := new View(y, 1); return n + v.Item.N;")},
             {"store in the next iteration",
              program("", "    var g := lambda(): int => v.Item.N; var n := 0;\n"
                          "    for var i in 0..<3 do v := new View(x, 1); n := n + v.Item.N; "
                          "n := n + Eat(move x); x := new Q(i); end;\n"
                          "    return n + Eat(move x);")},
             {"closure replaced after the consume, called in the declaring body",
              program("", "    var g := lambda(): int => x.N; var h := lambda(): int => g(); "
                          "var n := h() + Eat(move x);\n"
                          "    g := lambda(): int => 5; return n + g();")}},
            kFreeze),
        std::string());
}

// What a call carries (§39.1, v0.388). "Invoking a function value yields a value
// carrying the invoked value's set" (provenance clause 4), an inline array of
// borrows as a record. A `ref` location receives "the current value of every such
// `ref` argument" (*A `ref` or plain `out` location outlives the call*).
BEZEL_TEST(captured_binding_sources, value_that_a_call_carries_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"inline array that a closure returns",
              reads("var mk := lambda(): [2]Q => do var t: [2]Q := [x, y]; return t; end; "
                    "var a := mk();",
                    "a[0].N")},
             {"ref location beside a ref argument",
              reads("v := new View(x, 1); var g := lambda(): int => w.Item.N; "
                    "Sw(ref v, ref w);",
                    "g()")}},
            kFreeze),
        std::string());
}

// A read of the captured binding in the declaring body is a reading of its set
// (§39.1 provenance clause 1, v0.388): a value built from it carries the set, as a
// record, a choice or an inline array does (§39.2: "The inline array in
// `var ys: [1]Item := [x];` is a holder").
BEZEL_TEST(captured_binding_sources, value_built_from_a_captured_binding_spec_39_1) {
    const std::string stored = "var b := y; var f := lambda() => do b := x; end; f(); ";
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"record in a record",
              reads("var f := lambda() => do v := new View(x, 1); end; f(); "
                    "var d := new Two(new View(v.Item, 2).Item, y, 1);",
                    "d.A.N")},
             {"choice", reads(stored + "var k := Pick.One(b);",
                              "(case k of One(var q) => q.N, Nil => 0)")},
             {"inline array", reads(stored + "var a: [2]Q := [b, y];", "a[0].N")}},
            kFreeze),
        std::string());
}

// §39.2 (v0.388), #11641: "A local closure that captures `x` carries `x`, so
// `f(move x)` is rejected": the call runs the closure after the argument has
// taken `x`. A closure that captures a borrow of `x` carries `x` as well
// (§39.1 provenance clause 1: "a captured borrowed local or parameter contributes
// that binding's source"; a record, "the sources of the borrows it carries").
BEZEL_TEST(captured_binding_sources, closure_called_with_its_capture_moved_spec_39_2) {
    const auto calls = [](const std::string& body) {
        return program("", "    " + body + "\n    return n;");
    };
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"capture of a borrow",
              calls("var b := x; var f := lambda(k: int): int => k + b.N; "
                    "var n := f(Eat(move x));")},
             {"capture of a record that borrows",
              calls("v := new View(x, 1); var f := lambda(k: int): int => k + v.Item.N; "
                    "var n := f(Eat(move x));")},
             {"capture of a binding that a lambda stores to",
              calls("var b := y; var s := lambda() => do b := x; end; s(); "
                    "var f := lambda(k: int): int => k + b.N; var n := f(Eat(move x));")}},
            kFreeze),
        std::string());
}

// A lambda body is a body: a consume in it is frozen by what a captured local of
// the body, or a closure formed in it, holds.
BEZEL_TEST(captured_binding_sources, consume_inside_a_lambda_body_spec_39_2) {
    const auto inLambda = [](const std::string& body) {
        return program("", "    var h := lambda(): int => do var z := new Q(2); " + body +
                               " end;\n    return h() + Eat(move x);");
    };
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"closure formed before the store",
              inLambda("var b := new View(y, 1); var f := lambda(): int => b.Item.N; "
                       "b := new View(z, 1); var t := Eat(move z); return t + f();")},
             {"store by a nested lambda",
              inLambda("var b := new View(y, 1); "
                       "var f := lambda() => do b := new View(z, 1); end; f(); "
                       "var t := Eat(move z); return t + b.Item.N;")}},
            "cannot consume `z` here"),
        std::string());
}

// §39.1 *A `ref` or plain `out` location outlives the call* (v0.389), #11649:
// "Where a function value is invoked, the receiver is the function value, which
// contributes its source set, as it does to the result", so the location that a
// call of a closure is given by `ref` or `out` borrows what the closure captures.
BEZEL_TEST(captured_binding_sources, location_of_a_function_value_call_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"ref location",
              reads("var set := lambda(ref r: View) => do r := new View(x, 1); end; "
                    "set(ref v);",
                    "v.Item.N")},
             {"out location",
              reads("var get := lambda(out r: View) => do r := new View(x, 1); end; "
                    "get(out var u);",
                    "u.Item.N")},
             {"ref location that a lambda captures",
              reads("var set := lambda(ref r: View) => do r := new View(x, 1); end; "
                    "var g := lambda(): int => v.Item.N; set(ref v);",
                    "g()")},
             {"ref location of class type",
              reads("var b := y; var set := lambda(ref r: Q) => do r := x; end; set(ref b);",
                    "b.N")}},
            kFreeze),
        std::string());
}

// Boundary control. A binding is given a set only by a producer that the text
// makes a borrow, and only at a type that is proven to carry one (v0.388). An
// owned result of a function value is its own value (§36.5 row 1, §27.3
// *Inferring `owned`*); "A captured value that carries no borrow — a value type
// that holds none, a null-source value, a `string` — contributes nothing" (§39.1
// provenance clause 1); "A function value read from a field, a collection, a
// property or an indexer carries the empty set", and "a method call's result
// carries the empty set" (clauses 5 and 4); "an `out` location carries the empty
// set and a `ref` location the set it carried before the call" at a function type,
// and an `out owned` parameter is no "plain `out`" one (*A `ref` or plain `out`
// location outlives the call*). A value of a built-in value type holds no borrow;
// "A heap collection is no such holder, whether the borrow came into it by a store
// or in a literal" (§39.2); a result of a type-parameter type is of no proven kind
// in the generic body, and an `owned T` one is its own value; the variable of an
// owning iteration owns its element (§29.2); and an awaited task has settled
// (§39.2 *Pending tasks*). "The receiver is counted as an argument of its type"
// (§39.1 *A `ref` or plain `out` location outlives the call*), and a "value-typed
// ... argument, contributes nothing" (§36.5 item 5): a component of `int`s, read
// out of a record that borrows `x`, gives its `out` argument and its result no
// borrow of `x`. Red under a fix that gives a binding the set of what it was read
// from without asking its type or its producer (measured: the first form of this
// fix refused the first seven programs, the form that gave every value a set
// unless its type was proven to hold no borrow refused the next six, and the form
// that did not ask the type of a receiver refused the last two).
BEZEL_TEST(captured_binding_sources, value_that_cannot_carry_a_borrow_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notClean(
            {{"owned result of a function value",
              reads("var mk := lambda() => new Q(x.N + 1); var r := mk(); "
                    "var g := lambda(): int => r.N;",
                    "g()"),
              "150\n"},
             {"scalar bound by a pattern",
              program("", "    var k := Num.Of(3, x); var n := 0;\n"
                          "    case k of\n"
                          "      Of(var j, var q) => do var g := lambda(): int => j; "
                          "n := q.N + Eat(move x); n := n + g(); end,\n"
                          "      NoNum => do n := Eat(move x); end\n"
                          "    end;\n"
                          "    return n;"),
              "250\n"},
             {"string bound by a pattern",
              program("", "    var k := Txt.Says(\"ab\", x); var n := 0;\n"
                          "    case k of\n"
                          "      Says(var t, var q) => do var g := lambda(): int => t.Length; "
                          "n := q.N + Eat(move x); n := n + g(); end,\n"
                          "      NoTxt => do n := Eat(move x); end\n"
                          "    end;\n"
                          "    return n;"),
              "200\n"},
             {"function value read from a field, a property and a method's result",
              program("", "    var h := new Holder(); var a := h.F2; var b := h.Pf; "
                          "var d := h.MakeFn();\n"
                          "    var g := lambda(): int => a() + b() + d(); var n := g(); "
                          "EatH(move h); n := n + g();\n"
                          "    return n + Eat(move x);"),
              "950\n"},
             {"function value read from a collection",
              program("", "    var fs := new Array<() -> int>(); fs.Add(lambda(): int => 2); "
                          "var r := fs[0];\n"
                          "    var g := lambda(): int => r(); EatF(move fs); "
                          "return g() + Eat(move x);"),
              "150\n"},
             {"out and ref location of function type",
              reads("var f := lambda(): int => 0; MkFn(x, out var e); SetFn(x, ref f); "
                    "var g := lambda(): int => e() + f();",
                    "g()"),
              "350\n"},
             {"out owned parameter",
              reads("MkO(x, out var r); var g := lambda(): int => r.N;",
                    "g() + Eat(move r)"),
              "150\n"},
             {"value of a built-in value type",
              reads("var mk := lambda(): DateTime => new DateTime(2020, 1, x.N); "
                    "var r := mk(); var g := lambda(): int => r.Day;",
                    "g()"),
              "100\n"},
             {"heap collection made from a literal",
              program("", "    var xs: Array<Q> := [x]; var cnt := lambda(): int => xs.Count; "
                          "var n := cnt(); xs.Clear();\n"
                          "    n := n + Eat(move x); return n + cnt();"),
              "100\n"},
             {"result of a type-parameter type",
              program("  static method Make<T>(owned q: Q, f: (Q) -> T, done: (T) -> int): int\n"
                      "    var r := f(q); var g := lambda(): int => done(r); "
                      "var n := Eat(move q); return n + g();\n"
                      "  end Make;\n",
                      "    return Make<int>(move x, lambda(q: Q) => q.N + 1, "
                      "lambda(k: int): int => k);"),
              "150\n"},
             {"owned result of a type-parameter type",
              program("  static method MakeO<T>(owned q: Q, f: (Q) -> owned T, "
                      "done: (T) -> int): int where T: class\n"
                      "    var r := f(q); var g := lambda(): int => done(r); "
                      "var n := Eat(move q); return n + g();\n"
                      "  end MakeO;\n",
                      "    return MakeO<Q>(move x, lambda(q: Q) => new Q(q.N + 1), "
                      "lambda(k: Q): int => k.N);"),
              "150\n"},
             {"element moved out of a drained collection",
              program("  static method EatOs(owned q: OwningArray<Q>): int\n"
                      "    var n := q.Count; q.Dispose(); return n;\n"
                      "  end EatOs;\n",
                      "    var pool := new OwningArray<Q>(); pool.Add(new Q(1)); "
                      "pool.Add(new Q(2)); var first: Q? := null;\n"
                      "    var show := lambda(): int => (if first is null then 0 else first.N);\n"
                      "    for var it in pool.Drain() do first := move it; end;\n"
                      "    var n := EatOs(move pool); return n + show() + Eat(move x);"),
              "150\n"},
             {"awaited task",
              program("  static async method Wait(owned q: Q): Task<int>\n"
                      "    var f := async lambda(): Task<int> => do await Task.Delay(1); "
                      "return q.N; end;\n"
                      "    using var t := f(); var n := await t; return n + Eat(move q);\n"
                      "  end Wait;\n",
                      "    return Wait(move x).Result;"),
              "100\n"},
             {"receiver of a value type, `out` location",
              program("",
                      "    var s := new Shaped(x, new Sq(3)); s.Shape.Near(y, out var it); "
                      "var g := lambda(): int => it.N;\n"
                      "    var n := Eat(move x); return n + g();",
                      kShapes),
              "250\n"},
             {"receiver of a value type, result",
              program("",
                      "    var s := new Shaped(x, new Sq(3)); var a := s.Shape.Twice(); "
                      "var g := lambda(): int => a.Area();\n"
                      "    var n := Eat(move x); return n + g();",
                      kShapes),
              "1850\n"}}),
        std::string());
}

// Boundary control: the order that the text does give. "a binding no lambda
// captures contributes the assignments that reach the read" (§39.1 provenance
// clause 1, v0.388), and a local of a lambda is such a binding; the freeze is of "a
// live local borrow of its current value" (§39.2), so a store that cannot have run
// before the consume, in a lambda formed after it or on another branch, borrows the
// binding's next value. Red under a fix that gives a lambda's own local every
// value the body ever assigns it, and under one that counts every store of every
// lambda body from the start of the method (measured: the refuted 58754f970
// refuses the first two programs). A `using var` local of function type "serves
// only the non-reassignability role" (§37.8), so it is no read at the end of its
// scope; and "each execution of its declaration binds a fresh variable" (§27.5)
// holds for an `out var` among the arguments of a `new`. Red under a fix that pins
// every `using var` to the end of its scope, and under one that reads the
// arguments of a `new` without declaring its `out var` (measured: the form of this
// fix before the repair refused the last two programs).
BEZEL_TEST(captured_binding_sources, stores_are_read_in_the_order_the_text_gives_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notClean(
            {{"own local of a lambda",
              program("", R"(    var n := 0;
    var f := lambda() => do var q := x; var m := q.N; q := y; v := new View(q, m); end;
    var g := lambda() => do var q := y; w := new View(q, 1); q := x; if q.N > 100 then Console.Write(""); end; end;
    var h := lambda() => do var u := new View(x, 1); var m := u.Item.N; u := new View(y, m); v := u; end;
    f(); g(); h();
    n := n + Eat(move x);
    return n + v.Item.N + w.Item.N;)"),
              "450\n"},
             {"store that cannot precede the consume",
              program("", R"(    var n := v.Item.N;
    if c then
      n := n + Eat(move x); x := new Q(5);
      var f := lambda() => do v := new View(x, 1); end; f();
      n := n + v.Item.N;
    else
      var z := new Q(7);
      if n > 100 then var k := lambda() => do w := new View(z, 1); end; k(); n := w.Tag + Eat(move z);
      else n := n + Eat(move z); n := n + w.Item.N; end;
    end;
    return n + Eat(move x);)"),
              "775\n"},
             {"`using var` of function type",
              program("", "    using var show := lambda(): int => x.N; var n := show();\n"
                          "    return n + Eat(move x);"),
              "100\n"},
             {"`out var` at a constructor call in a loop",
              program("", R"(    var t := Eat(move x);
    for var i in 0..<3 do
      var p := new Parser("abc", out var found); var size := lambda(): int => found.N;
      if p.Ok then t := t + size(); end;
      t := t + Eat(move found);
    end;
    return t;)",
                      kParser),
              "950\n"}}),
        std::string());
}
