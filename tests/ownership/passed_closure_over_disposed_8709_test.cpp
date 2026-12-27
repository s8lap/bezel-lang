// Issue #8709 — a closure over a disposed local was refused where it was invoked, and
// accepted as an argument of a call that invoked it.
//
// §39.3: passing a closure over the variable to a call-bounded parameter after the
// disposal is a use of the variable.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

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

BEZEL_TEST(passed_closure_over_disposed_8709,
           argument_the_call_may_invoke_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local",
              program("var d := new R(7); var h := lambda() => d.N; "
                      "d.Dispose(); Console.WriteLine(S.Apply(h));")},
             {"literal",
              program("var d := new R(7); d.Dispose(); "
                      "Console.WriteLine(S.Apply(lambda() => d.Get()));")},
             {"constructor argument",
              program("var d := new R(7); var h := lambda() => d.N; "
                      "d.Dispose(); using var k := new K(h); "
                      "Console.WriteLine(k.V);")},
             {"argument of a function value",
              program("var d := new R(7); var h := lambda() => d.N; var f "
                      ":= lambda(q: () -> int): int => q(); d.Dispose(); "
                      "Console.WriteLine(f(h));")}},
            "captures `d` which was disposed before this invocation"),
        std::string{});
}

BEZEL_TEST(passed_closure_over_disposed_8709,
           argument_at_a_join_is_refused_spec_36_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local",
              program("var d := new R(7); var h := lambda() => d.N; if c "
                      "then d.Dispose(); end; "
                      "Console.WriteLine(S.Apply(h));")}},
            "which may have already been disposed on another branch, and a call it is passed to may invoke it here"),
        std::string{});
}

BEZEL_TEST(passed_closure_over_disposed_8709,
           query_enumerated_after_the_kill_is_refused_spec_39_3) {
    const std::string gen =
        "public class G public static method Of(f: () -> int): IEnumerable<int> "
        "yield return f(); end Of; end G;";
    const std::string begin =
        "var d := new R(7); var h := lambda() => d.N; var xs: Array<int> := [3, 1]; "
        "d.Dispose(); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"loop", program(begin + "for var x in xs.Where(lambda(a) => d.N > a) do "
                                      "Console.WriteLine(x); end;")},
             {"loop over a call of a closure",
              program(begin + "for var x in xs.Select(lambda(a) => h() + a) do "
                              "Console.WriteLine(x); end;")},
             {"terminal operator",
              program(begin + "Console.WriteLine(xs.Where(lambda(a) => d.N > a)"
                              ".Select(lambda(a) => a).Count());")},
             {"named query",
              program(begin + "using var q := xs.Where(lambda(a) => d.N > a); "
                              "Console.WriteLine(q.Count());")},
             {"iterator", program(begin + "for var x in G.Of(h) do Console.WriteLine(x); end;",
                                  gen)}},
            "captures `d` which was disposed before this invocation"),
        std::string{});
}

// A callee that returns a finished object has invoked its callback already.
BEZEL_TEST(passed_closure_over_disposed_8709, finished_iterable_is_kept_spec_39_3) {
    const std::string sequence = R"(
public class Seq: IEnumerable<int>
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method GetEnumerator(): owned IEnumerator<int> yield return _n; end GetEnumerator;
end Seq;
public class Make public static method Of(f: () -> int): owned Seq => new Seq(f()); end Make;)";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"loop", program("var d := new R(7); using var e: IEnumerable<int> := "
                                    "Make.Of(lambda() => d.N); d.Dispose(); for var x in e do "
                                    "Console.WriteLine(x); end;", sequence),
                    "7\n"}}),
        std::string{});
}
