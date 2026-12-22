// #10817 (§12.1): a `private override` that matches no base member is a compile
// error. Under v0.363 this row's `private virtual F(string)` was an override
// candidate and the parameter-type check refused it; v0.365 (#10839) rules a
// `private` base member invisible, so it is no override target at all and the
// diagnostic says so.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// The issue's literal repro: `A` declares a `private virtual` `F(x: string)`,
// `B` declares a `private override` `F(x: int)` whose parameter list matches
// no base member. Before the fix this compiled clean and the call through the
// base ran the BASE body (it printed 1, not 2).
BEZEL_TEST(private_override_no_base_match_10817,
           private_override_param_type_mismatch_rejected_spec_12_1_issue_repro) {
    auto r = runAot(R"(
module M;
import System;
public class A
  private virtual method F(x: string): int
    return 1;
  end F;
  public method Use(): int
    return this.F("a");
  end Use;
end A;
public class B: A
  private override method F(x: int): int
    return 2;
  end F;
end B;
public class Program
  public static method Main(): int
    var b := new B();
    Console.WriteLine(b.Use().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "`A`'s `F` is `private`, so it is not visible here and is no "
           "override target"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
