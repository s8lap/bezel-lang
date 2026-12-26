// Issue #5973 — a plain parameter took a borrow of a local of a nested block and was read
// after that block ended.
//
// §39.1: a parameter's scope is the body's outermost block, so a whole-value assignment
// from a source declared in a nested block is refused.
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
public record Rec(V: R);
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

BEZEL_TEST(parameter_takes_nested_borrow_5973,
           assignment_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"the local",
              program("using var r := new R(8); Console.WriteLine(W.Go(r));",
                      "public class W public static method Go(p: R): int do "
                      "using var i := new R(3); p := i; end; return p.N; "
                      "end Go; end W;")},
             {"result of a borrowing call",
              program("using var r := new R(8); Console.WriteLine(W.Go(r));",
                      "public class W public static method Go(p: R): int do "
                      "using var i := new R(3); p := i.Me(); end; return "
                      "p.N; end Go; end W;")},
             {"record",
              program("using var r := new R(8); Console.WriteLine(W.Go(r, "
                      "new Rec(r)));",
                      "public class W public static method Go(p: R, w: "
                      "Rec): int do using var i := new R(3); w := new "
                      "Rec(i); end; return w.V.N; end Go; end W;")},
             {"closure",
              program("using var r := new R(8); Console.WriteLine(W.Go(r, "
                      "lambda() => 1));",
                      "public class W public static method Go(p: R, f: () "
                      "-> int): int do using var i := new R(3); f := "
                      "lambda() => i.N; end; return f(); end Go; end W;")},
             {"element of a nested collection",
              program("using var r := new R(8); Console.WriteLine(W.Go(r));",
                      "public class W public static method Go(p: R): int do "
                      "var o := new OwningArray<R>(); o.Add(new R(4)); for "
                      "var x in o do p := x; end; end; return p.N; end Go; "
                      "end W;")},
             {"in a loop",
              program("using var r := new R(8); Console.WriteLine(W.Go(r));",
                      "public class W public static method Go(p: R): int "
                      "while p.N > 5 do using var i := new R(3); p := i; "
                      "end; return p.N; end Go; end W;")}},
            "would outlive its source"),
        std::string{});
}
