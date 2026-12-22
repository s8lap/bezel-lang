// #10839 (§12.1 / §12.2 / §12.5, v0.365): "An override matches a base member it
// can see. A base member that is invisible at the derived class's declaration
// site is no override target"; "The spelling for a hook that derived classes
// supply and callers do not see is `protected virtual`." A `private override`
// of another class's `private` member used to compile and take the base's
// vtable slot. §12.5: "A class that inherits an abstract member it cannot see
// (§12.1) cannot override it, so it must itself be `abstract`".
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

void expectRejected(const JitResult& r, const std::string& needle) {
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, needle));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// The issue's shape. The base accepted it and printed 2.
BEZEL_TEST(override_invisible_base_member_10839,
           private_override_of_private_virtual_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A
  private virtual method F(): int => 1;
  public method Use(): int => this.F();
end A;
public class B: A
  private override method F(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine(new B().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "`A`'s `F` is `private`, so it is not visible here and is no override target; a member for derived classes to override is declared `protected virtual`");
}

// §11.6: two types nested in one class hold no private access to each other.
BEZEL_TEST(override_invisible_base_member_10839,
           private_override_between_sibling_nested_classes_rejected_spec_11_6) {
    auto r = runAot(R"(
module M;
import System;
public class O
  public class A
    private virtual method F(): int => 1;
    public method Use(): int => this.F();
  end A;
  public class B: O.A
    private override method F(): int => 2;
  end B;
end O;
public class Program
  public static method Main(): int
    Console.WriteLine(new O.B().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "`A`'s `F` is `private`, so it is not visible here");
}

// The property spelling.
BEZEL_TEST(override_invisible_base_member_10839,
           private_property_override_of_private_virtual_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A
  private virtual property X: int => 1;
  public method Use(): int => this.X;
end A;
public class B: A
  private override property X: int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine(new B().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "`override X` matches no virtual member: `A`'s `X` is `private`");
}

// The generic-base spelling.
BEZEL_TEST(override_invisible_base_member_10839,
           private_override_of_generic_base_private_virtual_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A<T>
  private virtual method F(x: T): int => 1;
  public method Use(x: T): int => this.F(x);
end A;
public class B: A<int>
  private override method F(x: int): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine(new B().Use(1).ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "`A`'s `F` is `private`, so it is not visible here");
}

// A same-named member of the derived class is a distinct member (§12.2), so it
// implements nothing. The base accepted it and the program segfaulted.
BEZEL_TEST(override_invisible_base_member_10839,
           distinct_member_does_not_implement_private_abstract_spec_12_5) {
    auto r = runAot(R"(
module M;
import System;
public abstract class A
  private abstract method F(): int;
  public method Use(): int => this.F();
end A;
public abstract class Mid: A
end Mid;
public class B: Mid
  public method F(): int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine(new B().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "concrete class `B` does not implement inherited abstract member `F` (§12.5): `A`'s `F` is `private`, so `B` cannot see it or override it and must be `abstract`");
}

// The property spelling of the same rule.
BEZEL_TEST(override_invisible_base_member_10839,
           distinct_property_does_not_implement_private_abstract_spec_12_5) {
    auto r = runAot(R"(
module M;
import System;
public abstract class A
  private abstract readonly property X: int;
  public method Use(): int => this.X;
end A;
public class B: A
  public property X: int => 2;
end B;
public class Program
  public static method Main(): int
    Console.WriteLine(new B().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "concrete class `B` does not implement inherited abstract member `X` (§12.5): `A`'s `X` is `private`");
}

// The override is of `Object.Equals`, which is visible everywhere (§8.1); the
// base's `private virtual Equals(int)` is not a counterpart. The base of the
// fix rejected this program.
BEZEL_TEST(override_invisible_base_member_10839,
           private_virtual_named_equals_leaves_object_equals_overridable_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class A
  private virtual method Equals(x: int): bool => true;
  public method Use(): bool => this.Equals(1);
end A;
public class B: A
  public override method Equals(other: Object?): bool => other = null;
  public override method GetHashCode(): int => 1;
end B;
public class Program
  public static method Main(): int
    var o: Object := new B();
    Console.WriteLine(o.Equals(null).ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n");
}

// Boundary control: §11.6 access runs "in both directions", so a class may
// derive from a type it encloses and override that type's private member. Red
// under a fix that reads only §12.2's "nested inside the base class".
BEZEL_TEST(override_invisible_base_member_10839,
           enclosing_class_overrides_private_member_of_its_nested_base_spec_11_6) {
    auto r = runAot(R"(
module M;
import System;
public class Outer: Outer.Inner
  public class Inner
    private virtual method F(): int => 1;
    public method Use(): int => this.F();
  end Inner;
  private override method F(): int => 2;
end Outer;
public class Program
  public static method Main(): int
    Console.WriteLine(new Outer().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// Boundary control: `C` cannot see `A.F`, but it inherits `A.N`'s override of
// it, so no abstract member is left. Red under a fix that refuses every concrete
// class that cannot see an inherited abstract declaration.
BEZEL_TEST(override_invisible_base_member_10839,
           subclass_outside_nesting_inherits_a_nested_override_of_private_abstract_spec_12_5) {
    auto r = runAot(R"(
module M;
import System;
public abstract class A
  private abstract method F(): int;
  public method Use(): int => this.F();
  public class N: A
    private override method F(): int => 2;
  end N;
end A;
public class C: A.N
end C;
public class Program
  public static method Main(): int
    Console.WriteLine(new C().Use().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}
