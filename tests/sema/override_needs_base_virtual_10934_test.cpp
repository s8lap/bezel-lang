// Regression tests for issue #10934 -- an `override` on a member that only
// IMPLEMENTS an interface member was accepted.
//
// THE GOVERNING TEXT.
//
//   spec §11.2 (v0.377), Bezel_Language_Spec.md:2043 -- "**`override` on an
//   implementing member.** On a class, a member that implements an interface
//   member is marked `override` only where it also overrides a virtual member
//   of a base class. An interface is not a base class, so the marker on a
//   member that only implements is an `override` that matches no virtual
//   member, a compile error (§12.1)."
//
//   spec §12.1 (v0.377), Bezel_Language_Spec.md:2240 -- "An `override` matches
//   exactly one virtual member (an inherited override and the member it
//   overrides being one)."
//
// THE DEFECT. The check that refuses an `override` matching no virtual member
// (§12.1) carried an escape: a member whose name an ancestor INTERFACE
// declares was admitted. The escape is what §11.2 (v0.377) names as the
// DEFECT -- "an interface is not a base class" -- so a class that listed an
// interface and marked its implementing member `override` compiled clean.
//
// THE ORACLE. A rejection is pinned by the DIAGNOSTIC'S TEXT at a REAL
// LOCATION -- never by "the program did not compile" and never by an exit
// code.
//
// THE CONTROLS. The two shapes that keep the marker must still be admitted:
// the member that overrides a base class's virtual member AND implements an
// interface member (§11.2's "only where it also overrides"), and the
// `Object` slot's own virtual members (§8.1 / §12.2).
//
// Cite: language spec §11.2 / §12.1 / §8.1 / §14.2 (v0.377).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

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

// The program is REFUSED, and the diagnostic carrying the expected TEXT sits
// at a REAL LOCATION.
//
// EVERY needle must be present. The house's needle for this refusal is "matches
// no virtual member" (the wording `tests/sema/override_no_base_member_10838_test.cpp`
// pins); each row adds the MEMBER the refusal names, so a diagnostic about a
// different member cannot satisfy the row.
bool refusedWith(const std::string& program,
                 const std::vector<std::string>& needles) {
    auto r = runAot(program);
    if (!r.diagnostics.hasErrors()) return false;
    for (const std::string& needle : needles)
        if (!hasErrorContaining(r, needle)) return false;
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

}  // namespace

// THE ISSUE'S OWN SHAPE: the class lists an interface and marks the
// implementing member `override`. §11.2 (v0.377): "the marker on a member that
// only implements is an `override` that matches no virtual member, a compile
// error (§12.1)". RED on the base: the program compiled clean.
//
// The needles: the RULE ("matches no virtual member") and the MEMBER the
// refusal names ("no base class declares a member named `Count`").
BEZEL_TEST(override_needs_base_virtual_10934,
           override_on_a_member_that_only_implements_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface ICount
  method Count(): int;
end ICount;
public class Two: ICount
  public override method Count(): int => 2;
end Two;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"matches no virtual member",
                                   "no base class declares a member named `Count`"}));
}

// The same for a PROPERTY-shaped interface member: the kind does not matter
// to §11.2's rule -- "a member that implements an interface member is marked
// `override` only where it also overrides a virtual member of a base class".
BEZEL_TEST(override_needs_base_virtual_10934,
           override_on_a_property_that_only_implements_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface ISized
  readonly property Size: int;
end ISized;
public class Two: ISized
  public override property Size: int => 2;
end Two;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"matches no virtual member",
                                   "no base class declares a member named `Size`"}));
}

// THE CONTROL -- the member overrides a base class's virtual member AND
// implements an interface member: §11.2's "only where it also overrides a
// virtual member of a base class" ADMITS the marker there.
BEZEL_TEST(override_needs_base_virtual_10934,
           override_of_a_base_virtual_that_also_implements_spec_12_1) {
    auto r = runAot(R"(
module Conf;
public interface ICount
  method Count(): int;
end ICount;
public abstract class Base
  public abstract method Count(): int;
end Base;
public class Two: Base, ICount
  public override method Count(): int => 2;
end Two;
public class Program
  public static method Main(): int
    using var t := new Two();
    var c: ICount := t;
    var b: Base := t;
    Console.WriteLine(c.Count().ToString());
    Console.WriteLine(b.Count().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n2\n");
}

// THE CONTROL -- `Object`'s own virtual members (§8.1): `ToString` IS a
// virtual member every class inherits, so `override` on it matches one.
BEZEL_TEST(override_needs_base_virtual_10934,
           override_of_the_object_slot_to_string_spec_8_1) {
    auto r = runAot(R"(
module Conf;
public interface IText
  method ToString(): string;
end IText;
public class Label: IText
  public override method ToString(): string => "label";
end Label;
public class Program
  public static method Main(): int
    using var l := new Label();
    var t: IText := l;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "label\n");
}
