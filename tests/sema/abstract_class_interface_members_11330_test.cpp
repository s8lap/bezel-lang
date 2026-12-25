// Regression tests for issue #11330 -- an `abstract` or `closed` class that
// LISTS an interface did not have to declare that interface's members.
//
// THE GOVERNING TEXT.
//
//   spec §11.2 (v0.377), Bezel_Language_Spec.md:2045 -- "**An abstract class
//   has every member of the interfaces it lists.** An `abstract` or `closed`
//   class that lists an interface has every member that the interface declares
//   or inherits from an interface it extends, as any other class does. A
//   member that the class neither implements nor inherits in a matching form is
//   declared `public abstract` (§12.5), and leaving it out is a compile error
//   at the class"
//
//   spec §11.2 (v0.377), Bezel_Language_Spec.md:2061 -- "A static interface
//   member (§11.8) has no `abstract` form in a class, so the class declares it
//   with a body or inherits one that matches. A member that the compiler
//   supplies, such as `Dispose()` (§37.1) or a synthesized `Serialize` (§9.8),
//   needs no declaration."
//
//   spec §12.5 (v0.377), Bezel_Language_Spec.md:2327 -- "A class containing one
//   or more abstract members must itself be `abstract` (or `closed`, §11.7). An
//   abstract class need not override every abstract member of its base. It has
//   every member of an interface that it lists, at least as an `abstract`
//   declaration (§11.2)."
//
// THE DEFECT. The compiler excused BOTH obligations for an `abstract` / `closed`
// class: the §12.5 obligation (the abstract member the class INHERITS from its
// base -- which the concrete subclass owes) and the §11.2 obligation (the
// member of an interface the class LISTS -- which is the class's OWN). So
//
//     public interface ICount { method Count(): int; end ICount;
//     public abstract class Base: ICount { public method N(): int => 1; end Base; }
//
// compiled clean, and a reader of `Base` could not see what it had left open.
// The concrete twin of the same class was already refused -- "concrete class
// `Base` does not implement inherited abstract member `Count` (§12.5)".
//
// THE ORACLE. A rejection is pinned by the DIAGNOSTIC'S TEXT at a REAL
// LOCATION -- never by "the program did not compile" and never by an exit
// code.
//
// THE CONTROLS. The two shapes that DO discharge the obligation must still be
// admitted: the member declared `public abstract` (§11.2's own spelling), and
// the member INHERITED from a base class (§11.2: "neither implements nor
// inherits in a matching form").
//
// Cite: language spec §11.2 / §12.5 / §11.8 / §14.2 (v0.377).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The program is REFUSED, and the diagnostic carrying the expected TEXT sits
// at a REAL LOCATION.
//
// EVERY needle must be present. A needle that merely repeats a word the
// diagnostic happens to contain ("does not implement") would let a diagnostic
// about a DIFFERENT member satisfy the row, so each needle here names the
// OBLIGATION and the MEMBER (and the interface) the row is about.
bool refusedWith(const std::string& program,
                 const std::vector<std::string>& needles) {
    auto r = runAot(program);
    if (!r.diagnostics.hasErrors()) return false;
    for (const std::string& needle : needles)
        if (!diagnosticMessageContains(r, needle.c_str())) return false;
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

}  // namespace

// THE ISSUE'S OWN SHAPE: an `abstract` class that lists an interface and
// declares NONE of its members. §11.2 (v0.377): the class has every member of
// the interface it lists, "and leaving it out is a compile error at the
// class". RED on the base: the program compiled clean.
//
// The needles: the OBLIGATION ("does not implement interface member `Count`")
// and the INTERFACE it names ("of `ICount`").
BEZEL_TEST(abstract_class_interface_members_11330,
           abstract_class_leaving_out_an_interface_member_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface ICount
  method Count(): int;
end ICount;
public abstract class Base: ICount
  public method Twice(): int => 2;
end Base;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface member `Count`",
                                   "of `ICount`"}));
}

// The `closed` twin: §11.2's rule names "`abstract` or `closed`", and §11.7's
// `closed` subsumes `abstract`.
//
// The needles: the OBLIGATION and the INTERFACE it names.
BEZEL_TEST(abstract_class_interface_members_11330,
           closed_class_leaving_out_an_interface_member_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface ICount
  method Count(): int;
end ICount;
public closed class Base: ICount
  public method Twice(): int => 2;
end Base;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface member `Count`",
                                   "of `ICount`"}));
}

// A member of an interface the listed interface EXTENDS is owed too (§11.2:
// "every member that the interface declares or inherits from an interface it
// extends"; §14.2: "the matching members that rules 1, 2, 4 and 7 ask for are
// I's own, declared and inherited, and no others").
//
// The needles: the OBLIGATION ("does not implement interface member `Id`")
// and the INTERFACE it names ("of `IBase`").
BEZEL_TEST(abstract_class_interface_members_11330,
           abstract_class_leaving_out_an_extended_interface_member_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface IBase
  method Id(): int;
end IBase;
public interface IMore: IBase
  method Name(): string;
end IMore;
public abstract class Base: IMore
  public abstract method Name(): string;
end Base;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface member `Id`",
                                   "of `IBase`"}));
}

// A PROPERTY of a listed interface is owed as much as a method (§11.2: "a
// method matches a method, a property a property").
BEZEL_TEST(abstract_class_interface_members_11330,
           abstract_class_leaving_out_an_interface_property_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface ISized
  readonly property Size: int;
end ISized;
public abstract class Base: ISized
  public method Twice(): int => 2;
end Base;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface property `Size`",
                                   "of `ISized`"}));
}

// The BUILT-IN head: `IEnumerator<T>`'s members are owed the same way (§29.1
// declares `MoveNext` and the `Current` property).
//
// The needles: the OBLIGATION ("does not implement interface property
// `Current`") and the HEAD it names ("of `IEnumerator`").
BEZEL_TEST(abstract_class_interface_members_11330,
           abstract_class_leaving_out_a_builtin_interface_member_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
import System.Collections.Generic;
public abstract class Base: IEnumerator<int>
  public method Twice(): int => 2;
end Base;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface property `Current`",
                                   "of `IEnumerator`"}));
}

// THE CONTROL -- the member declared `public abstract`, which is §11.2's own
// spelling ("is declared `public abstract`"), is admitted and the concrete
// subclass overrides it.
BEZEL_TEST(abstract_class_interface_members_11330,
           abstract_class_declaring_the_member_abstract_spec_11_2) {
    auto r = runAot(R"(
module Conf;
public interface ICount
  method Count(): int;
end ICount;
public abstract class Base: ICount
  public abstract method Count(): int;
  public method Twice(): int => Count() * 2;
end Base;
public class Two: Base
  public override method Count(): int => 2;
end Two;
public class Program
  public static method Main(): int
    using var t := new Two();
    var c: ICount := t;
    Console.WriteLine(c.Count().ToString());
    Console.WriteLine(t.Twice().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n4\n");
}

// THE CONTROL -- the member INHERITED from a base class discharges the
// obligation (§11.2: "neither implements nor inherits in a matching form").
BEZEL_TEST(abstract_class_interface_members_11330,
           abstract_class_inheriting_the_interface_member_spec_11_2) {
    auto r = runAot(R"(
module Conf;
public interface ICount
  method Count(): int;
end ICount;
public class Root
  public method Count(): int => 7;
end Root;
public abstract class Base: Root, ICount
  public abstract method Name(): string;
end Base;
public class Leaf: Base
  public override method Name(): string => "leaf";
end Leaf;
public class Program
  public static method Main(): int
    using var l := new Leaf();
    var c: ICount := l;
    Console.WriteLine(c.Count().ToString());
    Console.WriteLine(l.Name());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\nleaf\n");
}
