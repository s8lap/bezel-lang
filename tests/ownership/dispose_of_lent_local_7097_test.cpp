// #7097 — `Dispose()` through a local that a field or a getter lent was accepted.
//
// §37.3 *Who may call `Dispose()`*: a borrowed local is no owner, and "a non-`owned` field
// read" and "a getter or other non-`owned` call result" are borrows. A built-in collection
// freed its storage twice.
#include <string>
#include <utility>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System; import System.Collections; import System.Collections.Generic;
public class R
  public N: int := 7;
  destructor N := -9; end destructor;
end R;
public record Held(V: Array<int>);
public class H
  public V: Array<int>;
  public Q: R;
  public constructor(v: Array<int>, q: R) V := v; Q := q; end constructor;
  public property P: Array<int> => V;
  public method Own(): () var b := V; b.Dispose(); end Own;
end H;
public class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3]; using var q := new R(); using var h := new H(a, q);
    )" + body + R"(
    Console.WriteLine(a.Count + q.N); return 0;
  end Main;
end Program;
)";
}

std::string withoutOwn(std::string text) {
    const std::string own = "public method Own(): () var b := V; b.Dispose(); end Own;";
    return text.erase(text.find(own), own.size());
}

}  // namespace

BEZEL_TEST(dispose_of_lent_local_7097, alias_of_a_lent_value_is_refused_spec_37_3) {
    std::vector<std::pair<std::string, std::string>> programs{{"in the class", program("")}};
    for (const std::string body :
         {"var b: Array<int> := h.V; b.Dispose();", "var b := h.P; b.Dispose();",
          "var b := h.Q; b.Dispose();", "var b := h.V; var c := b; c.Dispose();",
          "var b := a; b := h.V; b.Dispose();", "var b := h.V; b?.Dispose();",
          "var b := (if q.N > 1 then h.V else a); b.Dispose();",
          "var r := new Held(a); var b := r.V; b.Dispose();",
          "var f := lambda() => do var b := h.V; b.Dispose(); end; f();"})
        programs.push_back({body, withoutOwn(program(body))});
    BEZEL_EXPECT_EQ(notRefused(programs, "cannot call `Dispose()` on `"), std::string{});
}

// Green on the base. The local holds a borrow first and an owned value at the call: a
// check of the declaration alone refuses it.
BEZEL_TEST(dispose_of_lent_local_7097, owned_value_after_a_borrow_is_kept_spec_37_3) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"rebound",
                    withoutOwn(program("for var i in 0..<50 do var b: Array<int>? := h.V; b := "
                                       "null; b := new Array<int>(); b?.Dispose(); end;")),
                    "10\n"}}),
        std::string{});
}

// A lambda body follows each assignment as a method body does.
BEZEL_TEST(dispose_of_lent_local_7097, lambda_local_is_judged_by_its_last_value_spec_37_3) {
    const auto inLambda = [](const std::string& statements) {
        return withoutOwn(program("for var i in 0..<50 do var f := lambda() => do var b: "
                                  "Array<int>? := " +
                                  statements + " b?.Dispose(); end; f(); end;"));
    };
    BEZEL_EXPECT_EQ(notRefused({{"borrow last", inLambda("null; b := h.V;")},
                                {"getter last", inLambda("null; b := h.P;")},
                                {"set where null", inLambda("null; b ??= h.V;")},
                                {"throw skips the copy",
                                 inLambda("h.V; try if i < 90 then throw new Exception(\"x\"); "
                                          "end; b := null; b := [1]; catch Exception => "
                                          "Console.Write(\"\"); end;")}},
                               "cannot call `Dispose()` on `b`"),
                    std::string{});
    BEZEL_EXPECT_EQ(wrongRuns({{"copy", inLambda("h.V; b := null; b := h.V.ToArray();"), "10\n"},
                               {"literal", inLambda("h.P; b := null; b := [1, 2];"), "10\n"}}),
                    std::string{});
}
