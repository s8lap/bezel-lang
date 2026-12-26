// Issue #11213 — a generic method could box a value that holds a borrow at one
// instantiation, and the box outlived the source.
//
// §9.7, the borrow-erasing bullet: "A value that holds borrows may not reach a
// borrow-erasing position: a position declared `Object` or an interface type ... The
// check is ... per instantiation (§3.6 rule 2)".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body, const std::string& extension = "") {
    return R"(module M;
import System;
import System.Collections;
public class C public N: int := 5; end C;
public record W(V: C?);
public record G<T>(V: T);
public class Keep<T>
  private _o: Object? := null;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method Hold() _o := _v; end Hold;
end Keep;
)" + extension + R"(
public class Program
  static method Box<T>(v: T): Object => v;
  static method BoxIn<T>(v: T): Object
    var w := new G<T>(v);
    return w;
  end BoxIn;
  static method Relay<T>(v: T): Object => Box<T>(v);
  static method RelayIn<T>(v: T): Object => Box<G<T>>(new G<T>(v));
  static method Slot<T>(v: T): int
    var xs: Array<Object> := [v];
    return xs.Count;
  end Slot;
  public static method Main(): int
    using var c := new C();
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(generic_boxes_a_borrow_11213,
           instantiation_that_boxes_a_borrow_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused({{"returned", program("var o := Box<W>(new W(c));")},
                    {"inferred", program("var o := Box(new W(c));")},
                    {"a record over the parameter", program("var o := BoxIn<C>(c);")},
                    {"through a second method", program("var o := Relay<W>(new W(c));")},
                    {"through both", program("var o := RelayIn<C>(c);")},
                    {"collection element", program("var n := Slot<W>(new W(c));")},
                    {"field of a generic class",
                     program("using var k := new Keep<W>(new W(c)); k.Hold();")},
                    {"extension block",
                     program("var xs: Array<W> := [new W(c)]; var o := xs.First();",
                             "extension Array<T>\n  public method First(): Object "
                             "=> this[0];\nend extension;")}},
                   "whose values hold borrows, to a value that the generic body "
                   "converts to `Object"),
        std::string{});
}

BEZEL_TEST(generic_boxes_a_borrow_11213,
           instantiation_that_boxes_no_borrow_runs_spec_9_7) {
    const auto r = runAotChecked(program(R"(using var a := new Keep<string>("k");
    a.Hold();
    Console.WriteLine($"{Relay<string>("r") is string} {Box<C>(c) is C} {Slot<string>("s")}");)"));
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True True 1\n"));
}
