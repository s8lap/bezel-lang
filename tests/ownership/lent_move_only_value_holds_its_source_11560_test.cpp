// Issue #11560 — `q := h.O;` over a move-only field lends the field's value, and `q` could
// outlive `h`, or be read after `h` was disposed, moved or replaced.
//
// §15.3: a binding to a storage read is a borrow, "its validity is bounded by the storage's
// holder (a use of it after a dominating disposal of the holder is §39.3's compile error)",
// and §39.1 and §39.2 apply to it as to any borrow.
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
public choice P
  One(owned V: R),
  Nil;
end P;
public class H
  public O: [2 owned]R := [new R(1), new R(2)];
  public Q: P := P.One(new R(3));
end H;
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

BEZEL_TEST(lent_move_only_value_holds_its_source_11560,
           lent_array_may_not_outlive_its_holder_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array",
              program("var q: [2 owned]R; do var h := new H(); q := h.O; "
                      "end; Console.WriteLine(q[0].N);")}},
            "would outlive its source `h`"),
        std::string{});
}

BEZEL_TEST(lent_move_only_value_holds_its_source_11560,
           holder_is_frozen_while_its_value_is_lent_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"reassignment",
              program("var h := new H(); var q := h.O; h := new H(); "
                      "Console.WriteLine(q[0].N);")},
             {"move",
              program("var h := new H(); var q := h.O; var g := move h; "
                      "g.Dispose(); Console.WriteLine(q[0].N);")},
             {"choice",
              program("var h := new H(); var q := h.Q; h := new H(); "
                      "Console.WriteLine((case q of One(var v) => v.N, Nil "
                      "=> 0));")}},
            "is still live"),
        std::string{});
}

BEZEL_TEST(lent_move_only_value_holds_its_source_11560,
           lent_value_is_not_read_after_its_holder_is_disposed_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array",
              program("var h := new H(); var q := h.O; h.Dispose(); "
                      "Console.WriteLine(q[0].N);")},
             {"slot",
              program("var h := new H(); var s := h.O[0]; h.Dispose(); "
                      "Console.WriteLine(s.N);")},
             {"choice",
              program("var h := new H(); var q := h.Q; h.Dispose(); "
                      "Console.WriteLine((case q of One(var v) => v.N, Nil "
                      "=> 0));")},
             {"payload",
              program("var h := new H(); case h.Q of One(var v) => do "
                      "h.Dispose(); Console.WriteLine(v.N); end, Nil => "
                      "Console.WriteLine(0) end case;")}},
            "after a dominating explicit Dispose() of `h`"),
        std::string{});
}
