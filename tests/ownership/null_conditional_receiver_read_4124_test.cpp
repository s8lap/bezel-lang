// Issue #4124 — the receiver of `?.` was not read when it was a call or a construction, so
// an argument in it could name a consumed or disposed local.
//
// §39.3: a use after the source's disposal is an error; §38.2 for a moved one.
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

BEZEL_TEST(null_conditional_receiver_read_4124,
           receiver_over_a_disposed_local_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"borrowing call",
              program("var x := new R(1); x.Dispose(); var t := x.Me()?.N; "
                      "Console.WriteLine(t is null);")},
             {"construction",
              program("var x := new R(1); x.Dispose(); var t := (new "
                      "W(x))?.N; Console.WriteLine(t is null);",
                      "public class W public N: int := 0; public "
                      "constructor(r: R) N := r.N; end constructor; end W;")}},
            "use of `x` after a dominating explicit Dispose() call"),
        std::string{});
}

BEZEL_TEST(null_conditional_receiver_read_4124,
           receiver_over_a_moved_local_is_refused_spec_38_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"argument of a static call",
              program("var x := new R(1); S.Drain(move x); var t := "
                      "W.Peek(x)?.N; Console.WriteLine(t is null);",
                      "public class W public static method Peek(r: R): "
                      "owned R? => new R(r.N); end W;")}},
            "owned value in `x` was already moved out at this point"),
        std::string{});
}
