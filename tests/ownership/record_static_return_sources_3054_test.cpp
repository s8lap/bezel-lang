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
public choice Q A(v: C?), B; end Q;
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
                     "var x := new C(); return (if t then Q.A(x) else Q.B);")},
             {"owned parameter",
              member("static method Mk(owned x: C): Q", "return Q.A(x);")}},
            "whose source is disposed at scope end"),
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
                                {"choice", outer("Q", "Pick(Q.A(c))")}},
                               "carries a borrow of `c`, which is disposed first"),
                    std::string());
}
