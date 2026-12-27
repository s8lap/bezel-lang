// Issue #11225 — `var s := a[0]; a := other;` over an owning inline array `a` was accepted,
// and `s` then named an object that the store had disposed. A lambda's `out owned` slot and
// a payload of an owning choice were open in the same way.
//
// §15.3: moving or overwriting a move-only local is frozen while a borrow of it is live, "a
// borrow of any slot's object included". §39.2: so is the callee's slot of an `out owned`
// parameter. §39.1: a borrow may not outlive its source.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
public choice P
  One(owned V: R),
  Nil;
end P;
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

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           overwrite_under_a_live_slot_borrow_is_refused_spec_15_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local",
              program("var a: [2 owned]R := [new R(1), new R(2)]; var s := "
                      "a[0]; a := [new R(3), new R(4)]; "
                      "Console.WriteLine(s.N);")},
             {"whole move",
              program("var a: [2 owned]R := [new R(1), new R(2)]; var s := "
                      "a[0]; var b := a; Console.WriteLine(s.N + b[1].N);")},
             {"loop",
              program("var a: [2 owned]R := [new R(1), new R(2)]; for var x "
                      "in a do a := [new R(3), new R(4)]; "
                      "Console.WriteLine(x.N); end;")},
             {"lambda local",
              program("var f := lambda() => do var a: [2 owned]R := [new "
                      "R(1), new R(2)]; var s := a[0]; a := [new R(3), new "
                      "R(4)]; Console.WriteLine(s.N); end; f();")},
             {"payload of a choice",
              program("var q: P := P.One(new R(1)); var s: R? := null; case "
                      "q of One(var v) => do s := v; end, Nil => "
                      "Console.WriteLine(0) end case; q := P.Nil; "
                      "Console.WriteLine(s!.N);")},
             {"payload in its arm",
              program("var q: P := P.One(new R(1)); case q of One(var v) => "
                      "do q := P.One(new R(2)); Console.WriteLine(v.N); end, Nil => "
                      "Console.WriteLine(0) end case;")}},
            "is still live"),
        std::string{});
}

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           overwrite_of_a_borrowed_out_slot_is_refused_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`out owned` array",
              program("U.G(out var r); Console.WriteLine(r[0].N);",
                      "public class U public F: R? := null; public static "
                      "method G(out owned r: [2 owned]R): () r := [new "
                      "R(1), new R(2)]; var s := r[0]; r := [new R(3), new "
                      "R(4)]; Console.WriteLine(s.N); end G; end U;")},
             {"plain `out` array",
              program("U.G(out var r); Console.WriteLine(r[0].N);",
                      "public class U public F: R? := null; public static "
                      "method G(out r: [2 owned]R): () r := [new R(1), new "
                      "R(2)]; var s := r[0]; r := [new R(3), new R(4)]; "
                      "Console.WriteLine(s.N); end G; end U;")},
             {"lambda",
              program("var f := lambda(out owned r: R) => do r := new R(1); "
                      "var s := r; r := new R(2); Console.WriteLine(s.N); "
                      "end; f(out var z); Console.WriteLine(z.N);")}},
            "is still live"),
        std::string{});
}

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           slot_borrow_may_not_outlive_its_array_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"outer local",
              program("var s: R? := null; do var a: [2 owned]R := [new "
                      "R(1), new R(2)]; s := a[0]; end; "
                      "Console.WriteLine(s!.N);")},
             {"field",
              program("var k := new U(); k.G(); Console.WriteLine(k.F!.N);",
                      "public class U public F: R? := null; public method "
                      "G(): () var a: [2 owned]R := [new R(1), new R(2)]; F "
                      ":= a[0]; end G; end U;")},
             {"collection",
              program("var xs := new Array<R>(); do var a: [2 owned]R := "
                      "[new R(1), new R(2)]; xs.Add(a[0]); end; "
                      "Console.WriteLine(xs[0].N);")}},
            "`a` is an owned scope-bound local"),
        std::string{});
}

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           returned_closure_over_an_owning_array_is_refused_spec_27_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array",
              program("var f := U.G(); Console.WriteLine(f());",
                      "public class U public F: R? := null; public static "
                      "method G(): () -> int var a: [2 owned]R := [new "
                      "R(1), new R(2)]; return lambda() => a[0].N; end G; "
                      "end U;")},
             {"slot borrow",
              program("var f := U.G(); Console.WriteLine(f());",
                      "public class U public F: R? := null; public static "
                      "method G(): () -> int var a: [2 owned]R := [new "
                      "R(1), new R(2)]; var s := a[0]; return lambda() => "
                      "s.N; end G; end U;")}},
            "whose source is disposed at scope end"),
        std::string{});
}

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           payload_borrow_may_not_outlive_its_choice_spec_35_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"outer local",
              program("var s: R? := null; do var q: P := P.One(new R(1)); "
                      "case q of One(var v) => do s := v; end, Nil => "
                      "Console.WriteLine(0) end case; end; "
                      "Console.WriteLine(s!.N);")}},
            "would outlive its source `q`"),
        std::string{});
}

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           choice_may_not_be_replaced_under_a_later_payload_read_spec_35_5) {
    const auto over = [](const std::string& arm) {
        return program("var q: P := P.One(new R(1)); case q of One(var v) => do " + arm +
                       " end, Nil => () end case;");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"next iteration", over("for var i in 0..<2 do Console.WriteLine(v.N); "
                                     "q := P.Nil; end;")},
             {"after the loop", over("var i := 0; while i < 1 do q := P.Nil; i := i + 1; "
                                     "end; Console.WriteLine(v.N);")}},
            "the borrow held by the match binding `v` is still live"),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"closure", over("var f := lambda(): int => v.N; q := P.One(new R(2)); "
                                     "Console.WriteLine(f());")}},
                   "cannot consume `q` here: the borrow held by `f` is still live"),
        std::string{});
}

BEZEL_TEST(move_only_binding_is_a_borrow_source_11225,
           choice_replaced_on_one_path_is_owned_on_both_spec_35_4) {
    auto r = runAotChecked(R"(module M;
class R
  public static D: int := 0;
  destructor D := D + 1; end destructor;
end R;
choice P
  One(owned V: R),
  Nil;
end P;
class Program
  static method T(i: int)
    var o := P.One(new R());
    var moved := P.One(new R()); if i mod 2 = 0 then moved := o; end;
    var marked := P.One(new R()); if i mod 2 = 0 then marked := move moved; end;
    var filled := P.Nil; if i mod 2 = 0 then filled := P.One(new R()); end;
    var cleared := P.One(new R()); if i mod 2 = 0 then cleared := P.Nil; end;
  end T;
  public static method Main()
    for var i in 0..<100 do T(i); end;
    Console.WriteLine(R.D);
  end Main;
end Program;
)");
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("450\n"));
}

// §39.2: the closure in `f` when the choice is overwritten reads no payload of it.
BEZEL_TEST(move_only_binding_is_a_borrow_source_11225, closure_replaced_before_is_kept_spec_39_2) {
    const std::string begin =
        "var q := P.One(new R(2)); var f := lambda(): int => 0; var g := lambda(): int => 1; ";
    const std::string body =
        "case q of One(var v) => do f := lambda(): int => v.N; Console.WriteLine(f()); f := g; "
        "q := P.One(new R(n)); Console.WriteLine(f()); end, Nil => () end case; end;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"while", program(begin + "var n := 0; while n < 2 do n := n + 1; " + body),
                    "2\n1\n1\n1\n"},
                   {"for", program(begin + "for var n in 5..<7 do " + body), "2\n1\n5\n1\n"}}),
        std::string{});
    // An exception leaves the body before the assignment.
    BEZEL_EXPECT_EQ(
        notRefused({{"thrown over",
                     program(begin + "try for var n in 0..<1 do case q of One(var v) => do f := "
                             "lambda(): int => v.N; end, Nil => () end case; if c then throw new "
                             "Exception(\"x\"); end; f := g; end; catch var e: Exception => () end "
                             "try; q := P.One(new R(5)); Console.WriteLine(f());")}},
                   "cannot consume `q` here"),
        std::string{});
}
