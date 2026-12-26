// Issue #5972 — one call could receive a value and a borrow of it, and the callee read the
// borrow after it disposed the value.
//
// §39.2: a borrow of the consumed binding passed to an earlier argument of the same call
// is live at the consume.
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
  public static method Apply(f: () -> int): int => f();
  public static method Sink(view: R, owned c: R): int c.Dispose(); return view.N; end Sink;
  public static method Id(owned r: R): owned R => move r;
end S;
public class K
  public V: int := 0;
  public constructor(f: () -> int) V := f(); end constructor;
end K;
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

BEZEL_TEST(argument_borrow_beside_its_owner_5972,
           consume_after_a_borrowing_argument_is_refused_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"the binding",
              program("var x := new R(1); Console.WriteLine(S.Sink(x, move "
                      "x));")},
             {"result of a borrowing call",
              program("var x := new R(1); Console.WriteLine(S.Sink(x.Me(), "
                      "move x));")},
             {"through a local",
              program("var x := new R(1); var y := x; "
                      "Console.WriteLine(S.Sink(y, move x));")},
             {"nested consume",
              program("var x := new R(1); Console.WriteLine(S.Sink(x, "
                      "S.Id(move x)));")},
             {"consume in one arm",
              program("var x := new R(1); Console.WriteLine(S.Sink(x, (if c "
                      "then move x else new R(3))));")}},
            "an earlier argument of this call is a live borrow of it"),
        std::string{});
}
