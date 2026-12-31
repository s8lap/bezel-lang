// Issue #7720 — a method declared `: IEnumerable<T>` could return a parameter, or a view of
// its receiver. The caller disposes the frame that such a call mints, so it disposed a
// source that somebody else owns, and the next reader found freed memory.
//
// §36.6 *Calls mint for the mint-announcing families*:
// - clause 6: a borrow is refused at such a return, on every path;
// - clause 7: so does a lambda whose own return type, or whose slot, announces the frame;
// - clause 8: a return declared as a bare type parameter announces nothing. Its call lends
//   at every instantiation, and the caller disposes nothing.
#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::notRefused;
using bezel::test::wrongRuns;
using bezel::test::runAotChecked;

namespace {

using Programs = std::vector<std::pair<std::string, std::string>>;

std::string program(const std::string& member, const std::string& body) {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Collections.Linq;
public class Program
  public static method Id<T>(x: T): T => x;
  )" + member + R"(
  public static method Main(): int
    using var a: Array<int> := [1, 2, 3];
    var sum := 0;
    for var i in 0..<50 do
      var e: IEnumerable<int> := a;
      var kept := new Array<IEnumerable<int>>();
      kept.Add(e);
      )" + body + R"(
    end;
    Console.WriteLine($"{sum} {a.Count}");
    return 0;
  end Main;
end Program;
)";
}

std::string method(const std::string& result, const std::string& body) {
    return program("public static method M(e: IEnumerable<int>, c: bool): " + result + " " +
                       body,
                   "for var x in Program.M(e, true) do sum := sum + x; end;");
}

}  // namespace

BEZEL_TEST(borrow_at_iterable_return_7720, method_returns_a_borrow_spec_36_6) {
    Programs programs;
    for (const std::string body :
         {"=> e;", "=> (if c then e else e);", "=> (case c of true => e, _ => e);",
          "var o := Program.M(e, true); return (if c then o else o); end M;",
          "if c then return e; end; return Program.M(e, true); end M;", "var b := e; return b; end M;",
          "var o: IEnumerable<int>? := null; return o ?? e; end M;", "=> (var q := e; q);",
          "=> Program.Id(e);"})
        programs.push_back({body, method("IEnumerable<int>", body)});
    for (const std::string body :
         {"=> k.First();", "=> k[0];", "=> k.LastOrNull()!;", "=> Program.Id(k[0]);",
          "=> (if k.Count > 0 then k.First() else k[0]);", "var z := k.First(); return z; end M;"})
        programs.push_back(
            {body, program("public static method M(k: Array<IEnumerable<int>>): "
                           "IEnumerable<int> " + body,
                           "for var x in Program.M(kept) do sum := sum + x; end;")});
    BEZEL_EXPECT_EQ(notRefused(programs, "a borrow may not be returned through"),
                    std::string());
    // An arm that calls beside an arm that lends is refused before that (§36.4).
    Programs mixed;
    for (const std::string body :
         {"=> (if c then e else Program.M(e, true));",
          "=> (case c of false => Program.M(e, true), _ => e);",
          "var o: IEnumerable<int>? := Program.M(e, true); return o ?? Program.M(e, true); end M;"})
        mixed.push_back({body, method("IEnumerable<int>", body)});
    BEZEL_EXPECT_EQ(notRefused(mixed, "mix an owned value with a borrow"), std::string());
}

BEZEL_TEST(borrow_at_iterable_return_7720, method_marked_owned_returns_a_borrow_spec_36_6) {
    Programs programs;
    for (const std::string body :
         {"=> e;", "=> (if c then e else e);", "var b := e; return b; end M;",
          "=> Program.Id(e);"})
        programs.push_back({body, method("owned IEnumerable<int>", body)});
    BEZEL_EXPECT_EQ(notRefused(programs, "borrow"), std::string());
}

BEZEL_TEST(borrow_at_iterable_return_7720, lambda_returns_a_borrow_spec_36_6) {
    const std::string use =
        "public static method Use(f: () -> IEnumerable<int>): int => f().Count();";
    const std::string read = " for var x in f(e) do sum := sum + x; end;";
    const Programs programs = {
        {"slot type", program("", "var f: (IEnumerable<int>) -> IEnumerable<int> := "
                                  "lambda(z) => z;" + read)},
        {"own return type", program("", "var f := lambda(z: IEnumerable<int>): "
                                        "IEnumerable<int> => z;" + read)},
        {"block", program("", "var f := lambda(z: IEnumerable<int>): IEnumerable<int> => do "
                              "var b := z; return b; end;" + read)},
        {"inferred", program("", "var f := lambda() => e; sum := sum + f().Count();")},
        {"element", program("", "var f := lambda() => kept.First(); sum := sum + "
                                "f().Count();")},
        {"argument", program(use, "sum := sum + Program.Use(lambda() => e);")}};
    BEZEL_EXPECT_EQ(notRefused(programs, "a borrow may not be returned through"),
                    std::string());
}

BEZEL_TEST(borrow_at_iterable_return_7720, call_that_announces_nothing_lends_spec_36_6) {
    const std::string loop = " do sum := sum + x; end;";
    std::string wrong;
    for (const std::string& body : std::vector<std::string>{
          "for var x in Program.Id(e)" + loop,
          "var z := Program.Id(e); for var x in z" + loop,
          "for var x in Program.Id(Program.Id(e))" + loop,
          "for var x in kept.First()" + loop, "for var x in kept[0]" + loop,
          "for var x in kept.FirstOrNull()!" + loop,
          "for var x in (if i > 3 then kept.First() else kept[0])" + loop,
          "for var x in (if i > 3 then e else kept[0])" + loop,
          "for var x in (kept.FirstOrNull() ?? e)" + loop,
          "sum := sum + 2 * kept.First().Count();",
          "sum := sum + 2 * kept[0].Count();",
          "sum := sum + 2 * (kept.FirstOrNull()?.Count() ?? 0);",
          "var z := kept.First(); z := kept.Last(); sum := sum + 2 * z.Count();",
          "using var g := kept.First().GetEnumerator(); while g.MoveNext() do sum := sum + "
          "g.Current; end;",
          "var s := new Stack<IEnumerable<int>>(); s.Push(e); for var x in s.Peek()" + loop,
          "var d := new Dictionary<int, IEnumerable<int>>(); d[1] := e; for var x in "
          "d.GetOrNull(1)!" + loop,
          "for var x in Program.Id(Program.G()).Where(lambda(z) => z > 0)" + loop}) {
        const auto r = runAotChecked(program(
            "static method G(): IEnumerable<int> yield return 2; yield return 4; end G;",
            body + " sum := sum + e.Count() - 3;"));
        if (checkedToolchainSkipped(r) || r.exitCode != 0 || r.stdoutText != "300 3\n")
            wrong += body + " " + r.stdoutText + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// §37.6: nobody else names the frame of `Id(Two())`, so whoever reads the result releases
// it, on each evaluation of a condition too. A frame that is one choice of two is
// released by the call's own statement.
BEZEL_TEST(borrow_at_iterable_return_7720, passed_on_temporary_is_released_once_spec_37_6) {
    const std::string members =
        "static method Two(): IEnumerable<int> yield return 2; yield return 4; end Two; "
        "static method Pick<T>(x: T, y: T): T => y; "
        "static method Slot<T>(x: T, ys: [1]T): T => ys[0]; "
        "public method Own<T>(x: T): T => x;";
    std::vector<bezel::test::AcceptedProgram> programs;
    for (const std::string body :
         {"var j := 0; while Id(Two()).Count() > j do j := j + 1; end; sum := sum + j;",
          "sum := sum + Id((if i > 3 then Two() else Two())).Count();",
          "sum := sum + Id((case i of 1 => Two(), _ => Two())).Count();",
          "using var p := new Program(); sum := sum + p.Own(Two()).Count();",
          "sum := sum + Id((var z := 1; Two())).Count();",
          "sum := sum + (if i > 3 then Id(Two()) else Id(Two())).Count();",
          "sum := sum + (Id(Two()) ?? Id(Two())).Count();",
          "sum := sum + Slot(Two(), [e]).Count() - 1;",
          "sum := sum + Pick(Two(), e).Count() - 1;",
          "sum := sum + Id(kept.Aggregate(e, lambda(a, b) => b)).Count() - 1; "
          "sum := sum + e.Count() - 3;"})
        programs.push_back({body, program(members, body), "100 3\n"});
    BEZEL_EXPECT_EQ(wrongRuns(programs), std::string());
}
