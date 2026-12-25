// #10838 (§12.1, v0.363): an `override` must override an INHERITED member —
// "An `override` matches exactly one virtual member" (§12.1). A declaration
// whose base classes declare NO member of that name overrides nothing, and
// was ACCEPTED: the "no user ancestor declares this name" path in
// `checkHidingAndOverride` has no `override` check for a general name.
//
// The hole is the same one #10817 fixed one level up (for the `private`
// spelling): the base-member collection is keyed by NAME, and a name no
// ancestor declares at all never reaches the override-matching check.
//
// This file pins the PUBLIC and the PRIVATE spellings of the same shape —
// both are refused, with the SAME diagnostic (the "matches no virtual
// member" wording the Object-slot path already uses).
//
// The shapes that must stay ADMITTED are corpus candidates, not gtest rows
// (they are green on the base, so a gtest row would pin nothing):
//   * a generic base's member (`class BoxI: Box<int>` overriding
//     `Box<T>'s `private virtual Take`);
//   * `Object`'s own members (`override ToString`, `override Equals`,
// `override GetHashCode` in a class with no user base).
//
// NOT an admitted shape any more: an interface-implementing class
// (`class Square: IShape` whose `override method Area` implements `IShape`'s
// member). §11.2 (v0.377) says: "On a class, a member that implements an
// interface member is marked `override` only where it also overrides a virtual
// member of a base class. An interface is not a base class, so the marker on a
// member that only implements is an `override` that matches no virtual member,
// a compile error (§12.1)." So that shape is REFUSED now (fix #10934); the
// implementing member is declared `public`, without the marker, and it
// discharges the interface's obligation (§11.2). The refusal is pinned by
// `tests/sema/override_needs_base_virtual_10934_test.cpp`.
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

// The issue's literal repro, PUBLIC spelling: `A` declares only `G`, so no
// ancestor of `B` declares a member named `F` at all, and `B`'s
// `public override method F(x: int)` overrides nothing. Before the fix this
// compiled clean and the call ran the derived body (it printed 2).
BEZEL_TEST(override_no_base_member_10838,
           public_override_no_base_member_rejected_spec_12_1_issue_repro) {
    auto r = runAot(R"(
module M;
import System;
public class A
  public method G(): int
    return 1;
  end G;
end A;
public class B: A
  public override method F(x: int): int
    return 2;
  end F;
end B;
public class Program
  public static method Main(): int
    var b := new B();
    Console.WriteLine(b.F(3).ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(
        hasErrorContaining(r, "matches no virtual member"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "no base class declares a member named `F`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// The PRIVATE spelling of the same shape — the one #10817's review named as
// the residual (its probe P19). It reaches the SAME check and reports the
// SAME diagnostic as the public spelling.
BEZEL_TEST(override_no_base_member_10838,
           private_override_no_base_member_rejected_spec_12_1_issue_repro) {
    auto r = runAot(R"(
module M;
import System;
public class A
  public method G(): int
    return 1;
  end G;
end A;
public class B: A
  private override method F(x: int): int
    return 2;
  end F;
  public method Call(): int
    return this.F(3);
  end Call;
end B;
public class Program
  public static method Main(): int
    var b := new B();
    Console.WriteLine(b.Call().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(
        hasErrorContaining(r, "matches no virtual member"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "no base class declares a member named `F`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
