// §39.1, *Provenance* clause 1 (v0.388): "a lambda's captures include the free bindings
// of every lambda nested in its body that resolve outside that body". A binding that the
// lambda itself declares is none of them, so a closure over nothing else is capture-free.
//
// Inside a lambda, storing such a closure in a field was refused: "borrow of `u` stored
// into a field would outlive its source".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class C
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
end C;
public record W(V: C);
public class K
  public F: () -> int := lambda(): int => 1;
end K;
public class Program
  public static method Main()
    using var k := new K();
    using var d := new C(5);
    var set := lambda() => do
      k.F := lambda(): int => do )" + body + R"( end;
    end;
    for var i in 0..<50 do set(); if k.F() <> 3 then Console.WriteLine("no"); end; end;
    Console.WriteLine(k.F());
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(lambda_own_binding_39_1, closure_over_its_own_bindings_is_stored_spec_39_1) {
    BEZEL_EXPECT_EQ(
        bezel::test::wrongRuns({
            {"local", program("var u := new C(3); return u.Get();"), "3\n"},
            {"record over a local",
             program("var u := new C(3); var w := new W(u); return w.V.N;"), "3\n"},
            {"nested closure",
             program("var u := new C(3); var g := lambda(): int => u.N; return g();"),
             "3\n"},
            {"caught exception",
             program("try return int.Parse(\"3\"); catch x: Exception => "
                     "return x.Message.Length; end try;"),
             "3\n"},
        }),
        std::string{});
}

// What it captures besides is still counted, a nested closure's captures included.
BEZEL_TEST(lambda_own_binding_39_1, a_capture_beside_its_own_binding_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        bezel::test::notRefused(
            {{"beside", program("var u := new C(3); return u.N + d.N;")},
             {"in a nested closure",
              program("var u := new C(3); var g := lambda(): int => u.N + d.N; "
                      "return g();")}},
            "borrow of `d` stored into a field would outlive its source"),
        std::string{});
}
