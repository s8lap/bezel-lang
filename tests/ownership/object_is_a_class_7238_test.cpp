// Issue #7238 — `Object` is modelled as a primitive type, so several ownership rules for
// class types did not see it, and a program could read a destroyed instance.
//
// §3.1 (v0.387): "`Object` is a class". Each program below is judged as the one with a
// class type in the place of `Object`.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotCheckedLenient;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System;
public class Dq
  public id: int;
  public constructor(i: int) this.id := i; end constructor;
  destructor Console.WriteLine("D" + this.id.ToString()); end destructor;
end Dq;
public class H
  public owned f: Object;
  public constructor(n: int) this.f := new Dq(n); end constructor;
  public method G(): Object => this.f;
  public method L(): Object var x: Object := this.f; return x; end L;
  public property P: Object => this.f;
  public property Kind: string => "k";
end H;
public record Ob(O: Object, N: int);
public choice Slot
  Any(O: Object),
  Empty;
end Slot;
public class Program
  )" + member + R"(
  static method Show(o: Object)
    var d := o as Dq;
    if d is not null then Console.WriteLine(d.id); else Console.WriteLine(o); end;
  end Show;
  public static method Main()
    )" + body + R"(
  end Main;
end Program;
)";
}

std::string returning(const std::string& body) {
    return program("Show(F(1));", "static method F(n: int): Object " + body + " end F;");
}

}  // namespace

// §39.1: a returned borrow may not outlive its source.
BEZEL_TEST(object_is_a_class_7238, a_borrow_of_a_dying_owner_is_not_returned_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"cast", returning("var o := new Dq(n); return o as Object;")},
                    {"conditional",
                     returning("var o: Object := new Dq(n); return (if n > 0 then o else 5);")},
                    {"method", returning("using var h := new H(n); return h.G();")},
                    {"property", returning("using var h := new H(n); return h.P;")}},
                   "would outlive its source"),
        "");
}

// §36.3: a join is judged by its arms, and §36.6 clause 2 counts the arms that lend. A
// string arm lends nothing of the dying owner; an `Object` arm beside it still does.
// (Boundary control: a rule that takes the roots of every arm refuses these programs.)
BEZEL_TEST(object_is_a_class_7238, a_string_arm_of_a_return_lends_nothing_spec_36_6) {
    const auto get = [](const std::string& value) {
        return program(
            "for var i in 0..<50 do using var q := new Dq(7); Show(Get(i, q)); end;",
            "static method Get(i: int, p: Object): Object using var h := new H(5); return " +
                value + "; end Get;");
    };
    std::string conditional, coalesced;
    for (int i = 0; i < 50; ++i) {
        conditional += i % 2 ? "D5\nk\nD7\n" : "D5\n7\nD7\n";
        coalesced += "D5\n7\nD7\n";
    }
    BEZEL_EXPECT_EQ(
        wrongRuns({
            {"conditional", get("(if i mod 2 = 0 then p else h.Kind)"), conditional},
            {"case", get("(case i mod 2 of 0 => p, _ => h.Kind)"), conditional},
            {"cast", get("((if i mod 2 = 0 then p else h.Kind) as Object)!"), conditional},
            {"coalesced", get("((p as Object) ?? h.Kind)"), coalesced},
        }),
        "");
    BEZEL_EXPECT_EQ(
        notRefused({{"object arm", get("(if i mod 2 = 0 then h.Kind else h.f)")},
                    {"case arm", get("(case i of 0 => p, 1 => h.Kind, _ => h.G())")}},
                   "would outlive its source"),
        "");
}

// §36.5: a fresh value leaves through a return that says `owned`.
BEZEL_TEST(object_is_a_class_7238, a_fresh_value_needs_an_owned_return_spec_36_5) {
    BEZEL_EXPECT_EQ(
        notRefused({{"instance method",
                     program("using var p := new Program(); Show(p.Make());",
                             "public method Make(): Object => new Dq(2);")}},
                   "owned"),
        "");
}

BEZEL_TEST(object_is_a_class_7238, an_object_is_lent_and_moved_like_a_class_spec_36_5_38_4) {
    BEZEL_EXPECT_EQ(
        wrongRuns({
            // §37.4: "a borrow-pin" disposes nothing.
            {"using var of a lent object",
             program("using var h := new H(4); do using var q := h.L(); Show(q); end; Show(h.f);"),
             "4\n4\nD4\n"},
            {"moved object",
             program("var o: Object := new Dq(5); var q := move o; Show(q);"),
             "5\nD5\n"},
        }),
        "");
}

// §8.6: a value at an `Object` location is boxed. The raw bits were stored.
BEZEL_TEST(object_is_a_class_7238, a_value_in_a_record_or_a_choice_is_boxed_spec_8_6) {
    const auto record = runAotCheckedLenient(program("var r := new Ob(3 + 4, 5); Show(r.O);"));
    BEZEL_EXPECT_TRUE(record.ran);
    BEZEL_EXPECT_EQ(record.stdoutText, "7\n");
    const auto choice = runAotCheckedLenient(program(
        "var n := 8; var s := Slot.Any(n); case s of Any(o) => Show(o), Empty => Console.WriteLine(0) end;"));
    BEZEL_EXPECT_TRUE(choice.ran);
    BEZEL_EXPECT_EQ(choice.stdoutText, "8\n");
}
