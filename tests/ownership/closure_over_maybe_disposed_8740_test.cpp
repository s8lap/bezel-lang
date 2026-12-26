// Issue #8740 — a closure over a local that one branch had disposed was invoked at the
// join, and read the disposed value.
//
// §39.3: a closure reads a captured variable when it is invoked. §36.3: a use after a
// conditional disposal is an error.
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

BEZEL_TEST(closure_over_maybe_disposed_8740,
           invocation_at_the_join_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"through a local",
              program("var d := new R(7); var g := lambda() => d.Get(); if "
                      "c then d.Dispose(); end; Console.WriteLine(g());")},
             {"inside a closure",
              program("var d := new R(7); var g := lambda() => d.Get(); if "
                      "c then d.Dispose(); end; var h := lambda() => g(); "
                      "Console.WriteLine(h());")},
             {"in a condition",
              program("var d := new R(7); var g := lambda() => d.Get(); if "
                      "c then d.Dispose(); end; if g() > 0 then "
                      "Console.WriteLine(1); end;")}},
            "which may have already been disposed on another branch, and is invoked here"),
        std::string{});
}
