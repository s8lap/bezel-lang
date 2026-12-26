// Issue #7441 — an enumerator or a lazy query was enumerated after the explicit disposal of
// the collection it reads.
//
// §39.3: a use of a local that holds a borrow of a value is an error where the value is
// disposed on every path to it, and an enumerator holds what its call was given (§39.4).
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
import System.Collections.Linq;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
public class S
  public static method EA(xs: Array<int>): IEnumerable<int>
    for var i in 0..<xs.Count do yield return xs[i]; end;
  end EA;
  public static method Each(s: ArraySpan<int>): IEnumerable<int>
    for var i in 0..<s.Length do yield return s[i]; end;
  end Each;
  public static method Take(owned xs: Array<int>) xs.Dispose(); end Take;
  public static method Eat(owned xs: OwningArray<R>) xs.Dispose(); end Eat;
  public static method Over(xs: OwningArray<R>): IEnumerable<int>
    for var x in xs do yield return x.N; end;
  end Over;
end S;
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

BEZEL_TEST(frame_use_after_source_disposal_7441,
           enumeration_after_the_source_disposal_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"query in a loop",
              program("var b := new OwningArray<R>(); b.Add(new R(1)); var "
                      "q := b.Where(lambda(r: R) => true); b.Dispose(); for "
                      "var x in q do Console.WriteLine(x.N); end;")},
             {"query run at once",
              program("var b := new OwningArray<R>(); b.Add(new R(1)); var "
                      "q := b.Where(lambda(r: R) => true); b.Dispose(); "
                      "Console.WriteLine(q.Count());")},
             {"iterator",
              program("var b := new OwningArray<R>(); b.Add(new R(1)); var "
                      "it := S.Over(b); b.Dispose(); for var x in it do "
                      "Console.WriteLine(x); end;")},
             {"query in a `using var`",
              program("var b := new OwningArray<R>(); b.Add(new R(1)); using "
                      "var q := b.Where(lambda(r: R) => true); b.Dispose(); "
                      "Console.WriteLine(q.Count());")}},
            "after a dominating explicit Dispose() of `b`"),
        std::string{});
}
