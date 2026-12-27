// Issue #11207 — `yield return s.Append("x")` in an owning iterator was accepted over a
// borrowed `StringBuilder`, and the consumer disposed it a second time. An `owned`
// argument, an `owned` field, an owning collection and an owned local took it as well.
//
// §36.4 *Producers*: a call without an `owned` return lends. A fluent member of the
// builder returns its receiver (stdlib §3.1), so the result is a borrow of it.
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& member, const std::string& use) {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Text;
public class Program
  public owned F: StringBuilder? := null;
  public static method Eat(owned s: StringBuilder) s.Dispose(); end Eat;
  )" + member + R"(
  public static method Main(): int
    using var s := new StringBuilder();
    )" + use + R"(
    Console.WriteLine(s.Length);
    return 0;
  end Main;
end Program;
)";
}

std::string iterator(const std::string& body) {
    return program("static method Y(s: StringBuilder): IOwningEnumerable<StringBuilder> " + body +
                       " end Y;",
                   "for var x in Y(s) do Console.WriteLine(x.Length); end;");
}

}  // namespace

BEZEL_TEST(fluent_result_is_its_receiver_11207, owning_yield_is_refused_spec_29_2) {
    BEZEL_EXPECT_EQ(
        notRefused({{"append", iterator("yield return s.Append(\"x\");")},
                    {"chain", iterator("yield return s.Append(\"x\").AppendLine(\"y\");")},
                    {"named", iterator("var q := s.Append(\"x\"); yield return q;")},
                    {"own local", iterator("using var q := new StringBuilder(); yield return "
                                           "q.Append(\"x\");")}},
                   "a borrow cannot be yielded from an owning iterator"),
        std::string());
}

BEZEL_TEST(fluent_result_is_its_receiver_11207, owned_location_is_refused_spec_36_4) {
    std::string wrong = notRefused(
        {{"argument", program("", "Eat(s.Append(\"x\"));")},
         {"owned field", program("public method Z() Eat(F!.Append(\"x\")); end Z;",
                                 "using var p := new Program(); p.Z();")},
         {"collection", program("", "using var a := new OwningArray<StringBuilder>(); "
                                    "a.Add(s.Append(\"x\"));")},
         {"new builder", program("", "Eat(new StringBuilder().Append(\"x\"));")}},
        "a borrow cannot be passed where an `owned` value is required");
    wrong += notRefused(
        {{"field", program("public method Z(s: StringBuilder) F := s.Append(\"x\"); end Z;",
                           "using var p := new Program(); p.Z(s);")},
         {"field, new builder", program("public method Z() F := new "
                                        "StringBuilder().Append(\"x\"); end Z;",
                                        "using var p := new Program(); p.Z();")}},
        "a borrow cannot be stored into an `owned` field");
    wrong += notRefused({{"local", program("", "var q := new StringBuilder(); q := "
                                               "s.Append(\"x\"); q.Dispose();")}},
                        "cannot assign a BORROW to `q`");
    BEZEL_EXPECT_EQ(wrong, std::string());
}
