// Issue #11007 — a closure body could store a freshly made owned value in a field that
// does not own it, and assign a record built over one. The same store in a method was
// refused.
//
// §37.3: nothing would own the value. §9.7: "a borrow-bearing record may not be
// constructed from a temporary bound to one of its borrow-carrying fields".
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
  public static method Mk(n: int): owned R => new R(n);
end R;
public class H
  public B: R? := null;
  public property A: R?;
  private _p: R?;
  public property P: R? get => _p; set => _p := value; end P;
end H;
public record Rc(V: R);
)" + members + R"(
public class Program
  public static method Main(): int
    using var h := new H(); )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(closure_stores_fresh_value_11007,
           fresh_value_in_a_plain_field_is_refused_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"field", program("var g := lambda() => do h.B := new R(3); end; g();")},
                    {"owned result",
                     program("var g := lambda() => do h.B := R.Mk(3); end; g();")},
                    {"in a branch",
                     program("var g := lambda(c: bool) => do if c then h.B := new R(3); end; "
                             "end; g(true);")},
                    {"nested closure",
                     program("var g := lambda() => do var k := lambda() => do h.B := new "
                             "R(3); end; k(); end; g();")}},
                   "into the non-`owned` field `B`") +
            notRefused(
                {{"property", program("var g := lambda() => do h.P := new R(3); end; g();")}},
                "cannot be stored through the property `P`"),
        std::string{});
}

BEZEL_TEST(closure_stores_fresh_value_11007,
           record_over_a_temporary_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"new", program("using var z := new R(1); var g := lambda(): int => do var r := "
                             "new Rc(z); r := new Rc(new R(3)); return r.V.N; end; g();")},
             {"with", program("using var z := new R(1); var g := lambda(): int => do var r := "
                              "new Rc(z); r := r with(V := new R(3)); return r.V.N; end; "
                              "g();")}},
            "from a temporary bound to its borrow-carrying field `V`"),
        std::string{});
}
