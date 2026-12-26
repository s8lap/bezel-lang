// Issue #11280 — a lambda that returns a borrow was accepted as an element whose type
// returns `owned`, and an owned result called through an element was disposed twice.
//
// §36.5: a borrow is not an `owned` result. §15.4: an element of a collection literal
// has the collection's element type. §37.6: only a result that no owner takes is
// disposed at the end of the full expression.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
)" + members + R"(
public class Program
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

const std::string taker =
    "public class T public static method Take(owned r: R): int return r.N; "
    "end Take; public static method Mk(): () -> owned R => lambda() => new R(6); "
    "end T;";

}  // namespace

BEZEL_TEST(owned_lambda_element_11280,
           borrow_returning_element_is_refused_spec_15_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array literal",
              program("using var w := new R(7); var fs: Array<() -> owned R> := "
                      "[lambda() => w]; Console.WriteLine(fs.Count);")},
             {"added",
              program("using var w := new R(7); var fs := new Array<() -> owned "
                      "R>(); fs.Add(lambda() => w); Console.WriteLine(fs.Count);")},
             {"dictionary value",
              program("using var w := new R(7); var fs := new Dictionary<string, "
                      "() -> owned R>(); fs.Add(\"a\", lambda() => w); "
                      "Console.WriteLine(fs.Count);")},
             {"literal argument",
              program("using var w := new R(7); "
                      "Console.WriteLine(C.Run([lambda() => w]));", "public class C public static method Run(fs: Array<() -> owned R>): int => fs.Count; end C;")}},
            "a borrow cannot be returned as an `owned` value"),
        std::string{});
}

BEZEL_TEST(owned_lambda_element_11280,
           result_taken_by_an_owner_is_disposed_once_spec_37_6) {
    const auto r = bezel::test::runAotChecked(program(
        "for var i in 0..<50 do "
        "var fs: Array<() -> owned R> := [lambda() => new R(1)]; "
        "var a := fs[0](); using var b := fs[0](); "
        "var xs := new OwningArray<R>(); xs.Add(fs[0]()); xs.Add(T.Mk()()); "
        "xs[0] := fs[0](); "
        "var n := T.Take(fs[0]()) + T.Take(T.Mk()()) + fs[0]().N; "
        "if i = 49 then Console.WriteLine(a.N + b.N + xs[0].N + xs[1].N + n); end; end;",
        taker));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string{"17\n"});
}
