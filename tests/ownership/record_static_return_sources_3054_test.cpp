// Issue #3054, the record half — a static method could not return a record, a
// span or a choice that borrows from its plain parameter, and a choice that
// borrows from a local was returned unchecked (a use after free).
//
// §9.7, the return bullet: "argument-sourced, from a static method or operator:
// a borrow of a plain parameter"; "at the call the value carries what each plain
// argument contributes". An instance member is refused, and so are a local and
// an `owned` parameter in either.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& member, const std::string& body) {
    return R"(module M;
public class C public X: int := 5; end C;
public record W(K: int, V: C?);
public record E
  public V: C?;
  public constructor(c: C) V := c; end constructor;
end E;
public record Op(V: C?)
  public static method operator +(a: Op, k: C): Op => new Op(k);
end Op;
public choice Q A(v: C?), B; end Q;
public choice P A(v: W), B; end P;
public record N(I: W?) public method Me(): N => this; end N;
public class Program
  static method Read(q: Q): int => (case q of A(v) => v!.X, B => 0);
  static method Same(w: W): W => w;
  static method Pick(q: Q): Q => q;
  static method Wrap(c: C): W => new W(1, c);
  )" + member + R"(
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

std::string member(const std::string& head, const std::string& body) {
    return program(head + "\n    " + body + "\n  end Mk;", "");
}

std::string outer(const std::string& type, const std::string& value) {
    return program("", "var o: " + type + "? := null; do var c := new C(); o := " +
                           value + "; end; Console.WriteLine(o is null);");
}

}  // namespace

BEZEL_TEST(record_static_return_sources_3054,
           static_method_lends_a_plain_parameter_spec_9_7) {
    const auto r = runAotChecked(program(
        R"(static method Join(t: bool, a: C, b: C): W
    => (if t then new W(1, a) else Wrap(b));
  static method Held(c: C): Q
    var q := Pick(Q.A(c));
    return q;
  end Held;
  static method Ctor(c: C): E => new E(c);
  static method View(a: Array<int>): ArraySpan<int> => a.AsSpan();
  static method With(w: W, c: C): W => w with(V := c);)",
        R"(var c := new C();
    var d := new C();
    d.X := 6;
    var a: Array<int> := [7];
    var w := Join(false, c, d);
    var s := View(a);
    Console.WriteLine(
        $"{w.V!.X} {Read(Held(c))} {Ctor(c).V!.X} {s[0]} {With(w, c).V!.X}");)"));
    BEZEL_EXPECT_EQ(r.stdoutText, "6 5 5 7 5\n");
}

BEZEL_TEST(record_static_return_sources_3054,
           returned_choice_keeps_no_borrow_of_the_frame_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local", member("static method Mk(): Q",
                              "var x := new C(); return Q.A(x);")},
             {"local, held", member("static method Mk(): Q",
                                    "var x := new C(); var q := Q.A(x); return q;")},
             {"local, in a call", member("static method Mk(): Q",
                                         "var x := new C(); return Pick(Q.A(x));")},
             {"local, in an arm",
              member("static method Mk(t: bool): Q",
                     "var x := new C(); return (if t then Q.A(x) else Q.B);")}},
            "whose source is disposed at scope end") +
            notRefused({{"owned parameter",
                         member("static method Mk(owned x: C): Q",
                                "return Q.A(x);")}},
                       "carries a borrow of parameter `x`"),
        std::string());
}

BEZEL_TEST(record_static_return_sources_3054,
           value_read_out_of_a_holder_keeps_its_sources_spec_9_7) {
    const std::string record = "static method Mk(): W?";
    const std::string held = "var x := new C(); var n := new N(Wrap(x)); ";
    const std::string cls = "public method Mk(): C?";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"member of a local", member(record, held + "return n.I;")},
             {"member of a value built here",
              member(record, "var x := new C(); return (new N(Wrap(x))).I;")},
             {"from a method of the holder",
              member("static method Mk(): N", held + "return n.Me();")},
             {"payload of a case arm",
              member("static method Mk(): W",
                     "var x := new C(); var q := P.A(Wrap(x)); "
                     "return (case q of A(v) => v, B => new W(0, null));")}},
            "carries a borrow of `x` whose source is disposed at scope end") +
            notRefused(
                {{"class member of a local",
                  member(cls, "var x := new C(); var w := new W(1, x); return w.V;")},
                 {"class member of a result",
                  member(cls, "var x := new C(); return Wrap(x).V;")},
                 {"in a `??`", member("public method Mk(k: C): C?",
                                      "var x := new C(); return Wrap(x).V ?? k;")}},
                "returned value is a borrow of `x`"),
        std::string());
}

BEZEL_TEST(record_static_return_sources_3054,
           instance_member_lends_no_parameter_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"choice", member("public method Mk(x: C): Q", "return Q.A(x);")},
             {"choice, held", member("public method Mk(x: C): Q",
                                     "var q := Q.A(x); return q;")},
             {"record, held", member("public method Mk(x: C): W",
                                     "var w := new W(1, x); return w;")},
             {"record, from a static call",
              member("public method Mk(x: C): W", "return Wrap(x);")},
             {"record, in an arm",
              member("public method Mk(x: C, t: bool): W",
                     "return (if t then new W(1, x) else new W(1, null));")},
             {"record, by `with`",
              member("public method Mk(x: C): W",
                     "return new W(1, null) with(V := x);")}},
            "carries a borrow of parameter `x`"),
        std::string());
}

BEZEL_TEST(record_static_return_sources_3054,
           caller_bounds_the_result_by_each_argument_spec_9_7) {
    BEZEL_EXPECT_EQ(notRefused({{"record", outer("W", "Wrap(c)")},
                                {"nested call", outer("W", "Same(Wrap(c))")},
                                {"choice", outer("Q", "Pick(Q.A(c))")},
                                {"operator", outer("Op", "new Op(null) + c")},
                                {"atom", outer("W", "(var t := Wrap(c); t)")}},
                               "carries a borrow of `c`, which is disposed first"),
                    std::string());
}

BEZEL_TEST(record_static_return_sources_3054,
           result_stored_past_its_source_is_refused_spec_9_7) {
    const auto inner = [](const std::string& before, const std::string& store) {
        return program("", before + " do var c := new C(); " + store + " end;");
    };
    const std::string slots = "var w := new W(1, null); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array slot",
              inner(slots + "var xs: Array<W> := [w];", "xs[0] := Wrap(c);")},
             {"inline-array slot",
              inner(slots + "var xs: [1]W := [w];", "xs[0] := Wrap(c);")},
             {"dictionary slot", inner("var xs := new Dictionary<int, W>();",
                                       "xs[1] := Wrap(c);")},
             {"field of the result", inner("var o: C? := null;", "o := Wrap(c).V;")},
             {"out parameter", member("static method Mk(out w: W)",
                                      "var c := new C(); w := Wrap(c);")},
             {"returned literal", member("static method Mk(): owned Array<W>",
                                         "var c := new C(); return [Wrap(c)];")},
             {"operator, returned", member("static method Mk(): Op",
                                           "var c := new C(); "
                                           "return new Op(null) + c;")}},
            "`c`"),
        std::string());
}

BEZEL_TEST(record_static_return_sources_3054,
           result_over_a_temporary_is_not_bound_spec_9_7_k8_4) {
    BEZEL_EXPECT_EQ(notRefused({{"record", program("", "var w := Wrap(new C());")},
                                {"span", program("static method View(a: Array<int>): "
                                                 "ArraySpan<int> => a.AsSpan();",
                                                 "var s := View([1, 2]);")}},
                               "borrows an argument that is a temporary"),
                    std::string());
}

// Announcement table: a function argument contributes what the value captures.
BEZEL_TEST(record_static_return_sources_3054,
           lambda_argument_lends_what_it_captures_spec_36_5) {
    const auto over = [](const std::string& body) {
        return program("static method Call(f: () -> W): W => f();\n"
                       "  static method Mk(): W var c := new C(); " +
                           body + " end Mk;",
                       "");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"returned", over("return Call(lambda(): W => new W(1, c));")},
             {"held", over("var r := Call(lambda(): W => new W(1, c)); return r;")},
             {"outer local",
              program("static method Call(f: () -> W): W => f();",
                      "var o: W? := null; do var c := new C(); "
                      "o := Call(lambda(): W => new W(1, c)); end; "
                      "Console.WriteLine(o is null);")}},
            "borrow of `c`"),
        std::string());
}

// A reassigned parameter lends its new value, not the caller's argument.
BEZEL_TEST(record_static_return_sources_3054,
           reassigned_parameter_lends_its_new_value_spec_36_6) {
    const auto over = [](const std::string& body) {
        return program("static method Mk(c: C, n: int): W var d := new C(); " + body +
                           " end Mk;",
                       "");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"straight line", over("c := d; return new W(1, c);")},
             {"on one path", over("if n > 1 then c := d; end; return new W(1, c);")},
             {"over the back edge",
              over("for var i in 0..<n do if i = 1 then return new W(1, c); end; "
                   "c := d; end; return new W(1, null);")},
             {"held", over("c := d; var w := new W(1, c); return w;")}},
            "borrow of `d`"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"span", program("static method Mk(s: ArraySpan<int>): ArraySpan<int> "
                              "var d: Array<int> := [1, 2]; s := d.AsSpan(); "
                              "return s.Slice(1); end Mk;",
                              "")},
             {"span through `!`",
              program("static method Mk(): ArraySpan<int> var d: Array<int>? := "
                      "[1, 2]; return d!.AsSpan(); end Mk;",
                      "")}},
            "views `d`"),
        std::string());
}

BEZEL_TEST(record_static_return_sources_3054,
           result_used_after_its_source_is_disposed_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"record", program("", "var c := new C(); var w := Wrap(c); "
                                           "c.Dispose(); Console.WriteLine(w.K);")},
                    {"choice", program("", "var c := new C(); var q := Pick(Q.A(c)); "
                                           "c.Dispose(); Console.WriteLine(Read(q));")}},
                   "after a dominating explicit Dispose() of `c`"),
        std::string());
}
