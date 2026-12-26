// Issues #8836 and #8885 — a borrow of an owned local that passed through an
// `if` or `case` expression lost its source, so it could leave the scope that
// frees the local: by `return`, in a returned closure, or in an outer local.
//
// §36.4, the `if`/`case` row: an unmarked name written as an arm "remains a
// borrow arm". K7.2: the join carries the union of the arms' sources, and each
// later escape is judged against it. The `??` spelling was already refused.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

// `F` has a borrowed `p` and an int `k` in scope and declares the rest.
std::string program(const std::string& returnType, const std::string& body) {
    return R"(module M;
public class Cell
  public v: int;
  public constructor(x: int) this.v := x; end constructor;
end Cell;
public class H
  public owned g: Cell := new Cell(3);
  public method F(k: int, p: Cell): )" + returnType + "\n" + body + R"(
  end F;
end H;
public class Program
  public static method Main(): int
    using var h := new H();
    using var z := new Cell(4);
    var c := h.F(200, z);
    return 0;
  end Main;
end Program;
)";
}

// One owned local `t` is an arm, so each program has one error.
std::string holds(const std::string& value) {
    return program("Cell",
                   "var t := new Cell(8); var b := " + value + "; return b;");
}

std::string returns(const std::string& value) {
    return program("Cell", "var t := new Cell(8); return " + value + ";");
}

}  // namespace

BEZEL_TEST(borrow_through_if_case_arm_8885,
           holder_of_a_join_keeps_the_arm_sources_spec_36_4_k7_2) {
    BEZEL_EXPECT_EQ(
        notRefused({{"`if`", holds("(if k > 100 then p else t)")},
                    {"`if` under `!`", holds("(if k > 100 then t else p)!")},
                    {"nested `if`",
                     holds("(if k > 100 then p else (if k > 50 then p else t))")},
                    {"`case`", holds("(case k of 1 => p, _ => t)")},
                    {"binding atom", holds("(var q := 1; t)")},
                    {"both arms owned", holds("(if k > 100 then t else t)")},
                    {"lambda arm",
                     program("() -> int",
                             "var t := new Cell(8); var b := (if k > 100 then "
                             "lambda() => 1 else lambda() => t.v); return b;")}},
                   "returned `b` carries a borrow of `t`") +
            notRefused({{"captured holder",
                         program("() -> int",
                                 "var t := new Cell(8); var b := (if k > 100 "
                                 "then p else t); return lambda() => b.v;")}},
                       "returned closure captures `b`, a borrow of `t`") +
            notRefused({{"outer local",
                         program("int",
                                 "var o: Cell := p; do var t := new Cell(1); "
                                 "o := (if k > 100 then p else t); end; "
                                 "return o.v;")}},
                       "borrow held by `o` would outlive its source `t`"),
        std::string());
}

BEZEL_TEST(borrow_through_if_case_arm_8885,
           returned_join_borrows_its_arms_spec_36_4_k7_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`if`", returns("(if k > 100 then p else t)")},
             {"`if` with a `null` arm",
              program("Cell?", "var t := new Cell(8); "
                               "return (if k > 100 then null else t);")},
             {"`if` under `!`", returns("(if k > 100 then t else p)!")},
             {"`case`", returns("(case k of 1 => p, _ => t)")},
             {"`using var` arm",
              program("Cell", "using var t := new Cell(8); "
                              "return (if k > 100 then p else t);")},
             {"field of an owned local",
              program("Cell", "var t := new H(); "
                              "return (if k > 100 then p else t.g);")}},
            "borrow returned from `t` would outlive its source"),
        std::string());
}

// K7.2 carries the union of the arms' sources, so the one whose scope ends first
// bounds the value, whichever arm it is.
BEZEL_TEST(borrow_through_if_case_arm_8885,
           shorter_lived_arm_bounds_a_join_spec_k7_2) {
    const auto stores = [](const std::string& value) {
        return program("int", "using var y := new Cell(1); var o: Cell := p; "
                              "do var t := new Cell(2); o := " +
                                  value + "; end; return o.v;");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`if`", stores("(if k > 100 then y else t)")},
             {"`case`", stores("(case k of 1 => y, _ => t)")},
             {"nested", stores("(if k > 100 then y else (if k > 50 then y "
                               "else t))")}},
            "borrow held by `o` would outlive its source `t`"),
        std::string());
}
