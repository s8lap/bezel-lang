// Issue #7651 — a closure held by a `using var` did not freeze what it captured, so the
// captured local could be consumed before the closure ran.
//
// §39.2: a source may not be consumed while a borrow of it is live.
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

BEZEL_TEST(using_closure_freezes_its_capture_7651,
           consume_is_refused_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"closure",
              program("var a := new R(1); using var g := lambda() => "
                      "a.Get(); S.Drain(move a); Console.WriteLine(g());")},
             {"method reference",
              program("var a := new R(1); using var g := a.Get; "
                      "S.Drain(move a); Console.WriteLine(g());")}},
            "the borrow held by `g` is still live"),
        std::string{});
}
