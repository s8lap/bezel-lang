// #10849 (§12.1, v0.363): the residual of `narrow #10838` (f9de1fb28), whose
// fix-forward f6a1936ab exempted every base-less class.
//
// §12.1 (v0.363): "An `override` matches exactly one virtual member". A class
// that declares NO base at all has no ancestor, so it inherits no virtual
// member: a `public override method F(x: int)` in such a class overrides
// nothing, and the declaration is a compile error.
//
// f9de1fb28 refused it. Its fix-forward f6a1936ab had to keep the importer's
// re-parse of an imported class's RECONSTRUCTION admitted — the reconstruction
// drops the class's base clause (§2.8.2) but keeps each member's `override`
// modifier, so a reconstructed class is base-less even when the class it
// reconstructs has ancestors — and it did that by gating the whole refusal on
// `!t->baseTypes.empty()`, which re-admitted every base-less SOURCE class.
//
// This file pins the source-side shape again: a class with NO base that
// declares `override` is refused, with the SAME diagnostic the base-that-
// declares-no-such-member shape uses (tests/sema/override_no_base_member_10838_test.cpp).
//
// The shapes that must stay ADMITTED are corpus candidates, not gtest rows
// (they are green on the base, so a gtest row would pin nothing):
//   * the `private` spelling of the same base-less shape (the same
//     `hasMod(ms, "override")` arm);
//   * a base-less class with a `virtual` member (not an `override`);
//   * a base-less class that overrides `Object`'s own members (`ToString`,
//     `Equals`, `GetHashCode` — §8.1 / §12.2);
//   * a class WITH a base that declares the overridden name (§12.1's matching
//     rule, unchanged).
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

// The issue's literal repro: `A` declares NO base at all, so no ancestor of
// `A` declares a member named `F`, and `A`'s `public override method F(x: int)`
// matches no virtual member (§12.1). Before the fix this compiled clean and
// the body ran (it printed 2).
BEZEL_TEST(override_no_base_class_10849,
           public_override_in_base_less_class_rejected_spec_12_1_issue_repro) {
    auto r = runAot(R"(
module M;
import System;
public class A
  public override method F(x: int): int
    return 2;
  end F;
end A;
public class Program
  public static method Main(): int
    var a := new A();
    Console.WriteLine(a.F(3).ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(
        hasErrorContaining(r, "matches no virtual member"));
    BEZEL_EXPECT_TRUE(
        hasErrorContaining(r, "no base class declares a member named `F`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
