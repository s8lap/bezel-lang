// Issue #9269 — `??=` stored a freshly made owned value in a field or through a
// property that does not own it, and in a record; `:=` refused the same store.
//
// §6.6: `x ??= e` assigns `e` where `x` is null, so the store is judged as one by `:=`
// (§37.3, §39.1, §9.7).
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

BEZEL_TEST(coalesce_store_of_fresh_value_9269,
           fresh_value_is_refused_as_at_an_assignment_spec_6_6) {
    BEZEL_EXPECT_EQ(
        notRefused({{"field", program("h.B ??= new R(3);")},
                    {"owned result", program("h.B ??= R.Mk(3);")},
                    {"in a closure",
                     program("var g := lambda() => do h.B ??= new R(3); end; g();")}},
                   "into the non-`owned` field `B`") +
            notRefused({{"property", program("h.P ??= new R(3);")}},
                       "cannot be stored through the property `P`") +
            notRefused({{"auto-property", program("h.A ??= R.Mk(3);")}},
                       "cannot be stored through the property `A`") +
            notRefused({{"record", program("var r: Rc? := null; r ??= new Rc(new R(3)); "
                                           "Console.WriteLine(r!.V.N);")}},
                       "from a temporary bound to its borrow-carrying field `V`"),
        std::string{});
}
