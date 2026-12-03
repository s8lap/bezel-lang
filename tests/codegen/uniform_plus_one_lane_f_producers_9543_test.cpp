// #9543 lane F (sink S37): a FRESH +1 function value that is not an inline
// lambda literal, handed as the callback of a LAZY LINQ operator, is
// TRANSFERRED into the query value (stdlib §5 *Callback retention*; §28.9,
// v0.361: every function-value holder releases exactly one reference).
//
// Each row was RED on r30-c1 (MEASURED, 200 calls under the checked oracle):
// the node RETAINED the producer's value as if it were a borrow and nobody gave
// the producer's own reference back, so the whole closure leaked per call.
//   * a closure-returning user-method CALL as the Where predicate:
//       15200 B / 600 allocations;
//   * a conditional whose arms are both fresh lambdas as the ThenBy key:
//       14000 B / 400 allocations;
//   * a method reference as the GroupBy key (stored query):
//       12800 B / 200 allocations.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}
}  // namespace

static const char* k_lazy_where_over_closure_returning_call = R"BZL(
module M;
import System;
type P := (int) -> bool;
public class Program
  static method MkP(k: int): P return lambda(x: int) => x < 1000 + k; end MkP;
  static method Run(k: int): int
    var t := 0;
    var xs: Array<int> := [1, 2, 3];
    for var y in xs.Where(Program.MkP(k)) do t := t + y; end for;
    return t;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do t := t + Program.Run(i); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_producers_9543,
           lazy_where_over_closure_returning_call_transfers_the_selector_stdlib_5_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_lazy_where_over_closure_returning_call), "1200\n");
}

static const char* k_lazy_thenby_over_conditional_of_fresh_lambdas = R"BZL(
module M;
import System;
public class Program
  static method Run(k: int): int
    var t := 0;
    var xs: Array<int> := [1, 2, 3];
    var q := xs.OrderBy(lambda(x: int) => 0)
               .ThenBy((if k mod 2 = 0 then lambda(x: int) => x + k else lambda(x: int) => x));
    t := t + q.Sum();
    return t;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do t := t + Program.Run(i); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_producers_9543,
           lazy_thenby_over_conditional_of_fresh_lambdas_transfers_the_key_stdlib_5_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_lazy_thenby_over_conditional_of_fresh_lambdas), "1200\n");
}

static const char* k_lazy_groupby_over_method_reference = R"BZL(
module M;
import System;
public class Program
  static method Id(x: int): int return x; end Id;
  static method Run(k: int): int
    var t := 0;
    var xs: Array<int> := [1, 2, 3];
    var qq := xs.GroupBy(Program.Id);
    for var g in qq do t := t + g.Key; end for;
    return t;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do t := t + Program.Run(i); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_producers_9543,
           lazy_groupby_over_method_reference_transfers_the_key_stdlib_5_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_lazy_groupby_over_method_reference), "1200\n");
}
