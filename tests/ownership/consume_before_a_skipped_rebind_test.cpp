// A consume after which a holder gets another value, on most paths only.
//
// §31.2, v0.390: "`finally` runs whether the protected block completed normally, was exited by
// an exception (caught or uncaught), or was exited by `return`, or by a `break` or `continue`
// targeting an enclosing loop." So an assignment after the `try` is not on every path from a
// consume in its `finally`.
//
// §7.5, v0.390: "If it is null, the access does not occur and nothing to its right in the chain
// is evaluated", so `x?.M(out b)` may leave `b` as it was.
#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;
public class Hold
  public method Reset(o: R, out b: R) b := o; end Reset;
  public method Try(o: R, out b: R): bool b := o; return true; end Try;
end Hold;
public class Program
  static method Go(c: bool, hold: Hold?): int
    using var o := new R(9);
    var a := new R(1);
    var n := 0;
    var b := a;
    )" + body + R"(
    a.Dispose();
    return n;
  end Go;
  public static method Main()
    Console.WriteLine(Go(true, null));
  end Main;
end Program;
)";
}

const std::string kFrozen = "cannot consume `a` here: the borrow held by `b` is still live";

// The labels of the programs that are not refused for that. Not `notRefused`: the compiler
// checks a `finally` once for the code after it and once for the jumps, and reports a fault
// of both twice.
std::string notFrozen(const std::vector<std::pair<std::string, std::string>>& programs) {
    std::string out;
    for (const auto& [label, source] : programs)
        if (!bezel::test::diagnosticMessageContains(bezel::test::runAot(source), kFrozen.c_str()))
            out += label + "; ";
    return out;
}

}  // namespace

// §39.2: "A borrow is live at a consume site when some path from the site reaches a later use
// of it."
BEZEL_TEST(consume_before_a_skipped_rebind, jump_runs_the_finally_spec_31_2) {
    const auto loop = [](const std::string& body) {
        return program("for var i in 0..<2 do n := n + b.N; " + body + " b := a; end;");
    };
    BEZEL_EXPECT_EQ(
        notFrozen(
            {{"`continue` to the loop head",
              loop("try if c then continue; end; b := o; finally a := new R(3); end try;")},
             {"`break` to the code after the loop",
              program("for var i in 0..<2 do try if c then break; end; b := o; "
                      "finally a := new R(3); end try; b := a; end; n := b.N;")},
             {"out of an inner `try`",
              loop("try try if c then continue; end; finally a := new R(3); end try; "
                   "finally n := n + 1; end try;")},
             {"out of the inner of two",
              loop("try try if c then continue; end; finally n := n + 1; end try; "
                   "finally a := new R(3); end try;")},
             {"in a `catch`",
              loop("try if c then throw new Exception(\"k\"); end; catch var e: Exception => "
                   "continue; finally a := new R(3); end try;")},
             {"to the code after an outer loop",
              program("outer: for var i in 0..<2 do for var j in 0..<2 do "
                      "try if c then break outer; end; finally a := new R(3); end try; "
                      "b := a; end; end outer; n := b.N;")}}),
        std::string{});
}

BEZEL_TEST(consume_before_a_skipped_rebind, call_behind_a_null_test_spec_7_5) {
    BEZEL_EXPECT_EQ(
        notRefused({{"as a statement",
                     program("a := new R(3); hold?.Reset(o, out b); n := b.N;")},
                    {"its result is discarded",
                     program("a := new R(3); _ := hold?.Try(o, out b); n := b.N;")},
                    {"on the way to the loop head",
                     program("for var i in 0..<2 do n := n + b.N; a := new R(3); "
                             "hold?.Reset(o, out b); end;")}},
                   kFrozen),
        std::string{});
}
