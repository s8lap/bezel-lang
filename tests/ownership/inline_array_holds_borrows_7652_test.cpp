// Issue #7652 — an inline array over a class did not hold the borrows of its elements, so
// their source could be consumed, disposed or left behind while the array lent it.
//
// §15.1.2: an inline array without `owned` carries one source set, a slot store adds to
// it, a slot read carries all of it, and a live local array freezes its sources.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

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
public class S
  public static method Drain(owned r: R): () r.N := 2; end Drain;
end S;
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

BEZEL_TEST(inline_array_holds_borrows_7652,
           consume_while_the_array_is_live_is_refused_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array",
              program("var a := new R(1); var p: [2]R := [a, a]; "
                      "S.Drain(move a); Console.WriteLine(p[0].N);")},
             {"slot read",
              program("var a := new R(1); var p: [1]R := [a]; var q := "
                      "p[0]; S.Drain(move a); Console.WriteLine(q.N);")},
             {"slot store",
              program("var a := new R(1); using var b := new R(2); var p: "
                      "[1]R := [b]; p[0] := a; S.Drain(move a); "
                      "Console.WriteLine(p[0].N);")},
             {"reassigned array",
              program("var a := new R(1); using var b := new R(2); var p: "
                      "[1]R := [b]; p := [a]; S.Drain(move a); "
                      "Console.WriteLine(p[0].N);")},
             {"copied array",
              program("var a := new R(1); var p: [1]R := [a]; var q := p; "
                      "S.Drain(move a); Console.WriteLine(q[0].N);")},
             {"captured array",
              program("var a := new R(1); var p: [1]R := [a]; var f := "
                      "lambda() => p[0].N; S.Drain(move a); "
                      "Console.WriteLine(f());")}},
            "is still live"),
        std::string{});
}

BEZEL_TEST(inline_array_holds_borrows_7652,
           use_after_the_source_disposal_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array",
              program("var a := new R(1); var p: [1]R := [a]; a.Dispose(); "
                      "Console.WriteLine(p[0].N);")},
             {"slot read",
              program("var a := new R(1); var p: [1]R := [a]; var q := "
                      "p[0]; a.Dispose(); Console.WriteLine(q.N);")}},
            "after a dominating explicit Dispose() of `a`"),
        std::string{});
}

BEZEL_TEST(inline_array_holds_borrows_7652,
           slot_or_literal_that_outlives_the_source_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"slot to an outer local",
              program("var k: R? := null; do using var a := new R(1); var "
                      "p: [1]R := [a]; k := p[0]; end; "
                      "Console.WriteLine(k!.N);")},
             {"loop variable to an outer local",
              program("var k: R? := null; do using var a := new R(1); var "
                      "p: [1]R := [a]; for var x in p do k := x; end; end; "
                      "Console.WriteLine(k!.N);")},
             {"literal to an outer array",
              program("using var b := new R(2); var p: [1]R := [b]; do "
                      "using var a := new R(1); p := [a]; end; "
                      "Console.WriteLine(p[0].N);")},
             {"literal to a field",
              program("using var u := new U(); u.P(); "
                      "Console.WriteLine(u.F[0]!.N);",
                      "public class U public F: [1]R? := [null]; public "
                      "method P() using var a := new R(1); F := [a]; end P; "
                      "end U;")},
             {"literal to an out parameter",
              program("U.Q(out var p); Console.WriteLine(p[0].N);",
                      "public class U public static method Q(out p: [1]R) "
                      "using var a := new R(1); p := [a]; end Q; end U;")}},
            "would outlive its source"),
        std::string{});
}

BEZEL_TEST(inline_array_holds_borrows_7652,
           returned_array_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local array",
              program("var p := U.G(); Console.WriteLine(p[0].N);",
                      "public class U public static method G(): [1]R var a "
                      ":= new R(1); var p: [1]R := [a]; return p; end G; "
                      "end U;")}},
            "carrying a borrow of `a`"),
        std::string{});
}
