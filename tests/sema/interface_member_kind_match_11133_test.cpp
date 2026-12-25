// Regression tests for issue #11133 -- a member of the WRONG KIND did not
// implement an interface member.
//
// THE GOVERNING TEXT.
//
//   spec §11.2 (v0.377), Bezel_Language_Spec.md:2063 -- "A member matches an
//   interface member when it is declared `public`, has the same name, the same
//   arity (parameter count), the same number of type parameters of its own
//   (*Generic members* below), the same parameter modifiers (`ref`, `out`,
//   `owned`, `scoped`), parameter types that are exactly equal under the
//   interface's substitution, and a return type that is exactly equal under
//   the interface's substitution -- and, for a generic method, a constraint set
//   equivalent to the interface method's (§14.2 *Constraints on overrides*).
//   The two members are also of the same kind: a method matches a method, a
//   property a property, and an indexer an indexer. So `public method Val():
//   int` does not implement `readonly property Val: int;`, and a method
//   `Current()` does not implement the `Current` of `IEnumerator<T>`
//   (§29.1 *The protocol*)."
//
//   spec §29.1 (v0.377), Bezel_Language_Spec.md:6860 -- the enumerator
//   protocol's own declaration:
//
//       interface IEnumerator<out T>: IDisposable
//         method MoveNext(): bool;
//         readonly property Current: T;
//       end IEnumerator;
//
// THE DEFECT. The BUILT-IN interface path read the class's member set by NAME
// alone and accepted EITHER spelling: a `public method Current(): int`
// discharged `IEnumerator<T>`'s `Current` PROPERTY obligation. So a class
// listing `IEnumerator<T>` and declaring the method form compiled clean,
// while §11.2 (v0.377) refuses it -- and the call through the head then
// dispatched a member of the wrong kind.
//
// The USER-interface path was already right: a `public method Val(): int`
// against a `readonly property Val: int;` obligation was refused there. This
// file pins BOTH paths, and the built-in one is the RED one.
//
// THE ORACLE. A rejection is pinned by the DIAGNOSTIC'S TEXT at a REAL
// LOCATION -- never by "the program did not compile" and never by an exit
// code.
//
// THE CONTROLS. The property spelling of `Current` must still be admitted and
// must still read the element (§29.1); a method of the same name on a class
// that lists NO interface is still an ordinary method (§12.2's rule is about
// the INHERITED surface, and a plain class has none).
//
// Cite: language spec §11.2 / §29.1 / §23.4 (v0.377); stdlib §4.12 for the
// built-in enumerator's declaration.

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
// diagnostic happens to contain ("does not implement", "override") would let
// a diagnostic about a DIFFERENT member satisfy the row, so each needle here
// names the RULE or the MEMBER the row is about.
bool refusedWith(const std::string& program,
                 const std::vector<std::string>& needles) {
    auto r = runAot(program);
    if (!r.diagnostics.hasErrors()) return false;
    for (const std::string& needle : needles)
        if (!diagnosticMessageContains(r, needle.c_str())) return false;
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

}  // namespace

// THE ISSUE'S OWN SHAPE, on the BUILT-IN head: `IEnumerator<T>` declares
// `readonly property Current: T` (§29.1), and the class declares the METHOD
// spelling of the same name. §11.2 (v0.377): "a method `Current()` does not
// implement the `Current` of `IEnumerator<T>`". RED on the base: the program
// compiled clean.
//
// The needles: the OBLIGATION the class did not meet ("does not implement
// interface property `Current`") and the RULE that decides it ("a method does
// not implement a property").
BEZEL_TEST(interface_member_kind_match_11133,
           method_current_does_not_implement_the_enumerator_property_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
import System.Collections.Generic;
public class Three: IEnumerator<int>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public method Current(): int => _i;
end Three;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface property `Current`",
                                   "a method does not implement a property"}));
}

// The USER-interface twin: the interface declares a PROPERTY and the class
// declares a METHOD of the same name. §11.2 (v0.377): "So `public method
// Val(): int` does not implement `readonly property Val: int;`".
//
// The needles: the OBLIGATION ("does not implement interface property `Val`")
// and the MEMBER it names.
BEZEL_TEST(interface_member_kind_match_11133,
           method_val_does_not_implement_the_interface_property_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface IValue
  readonly property Val: int;
end IValue;
public class Three: IValue
  public method Val(): int => 3;
end Three;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement interface property `Val`"}));
}

// The other direction: the interface declares a METHOD and the class declares
// a PROPERTY of the same name. §11.2 (v0.377): "a method matches a method, a
// property a property".
//
// The needles: the OBLIGATION ("does not implement inherited abstract member
// `Val`") and the MEMBER it names.
BEZEL_TEST(interface_member_kind_match_11133,
           property_val_does_not_implement_the_interface_method_spec_11_2) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module Conf;
public interface IValue
  method Val(): int;
end IValue;
public class Three: IValue
  public property Val: int => 3;
end Three;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)",
                                  {"does not implement inherited abstract member `Val`"}));
}

// THE CONTROL -- the PROPERTY spelling of `Current` is the one §29.1
// declares, and it must still be admitted and must still read the element.
BEZEL_TEST(interface_member_kind_match_11133,
           property_current_implements_the_enumerator_property_spec_29_1) {
    auto r = runAot(R"(
module Conf;
import System.Collections.Generic;
public class Three: IEnumerator<int>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end Three;
public class Program
  public static method Main(): int
    using var e := new Three();
    while e.MoveNext() do
      Console.WriteLine(e.Current.ToString());
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n2\n3\n");
}

// THE CONTROL -- a method of the same name on a class that lists NO
// interface is an ordinary method: §11.2's rule is about the INTERFACE
// obligations, and a plain class has none.
BEZEL_TEST(interface_member_kind_match_11133,
           a_plain_method_named_current_is_still_admitted_spec_11_2) {
    auto r = runAot(R"(
module Conf;
public class Three
  public method Current(): int => 3;
end Three;
public class Program
  public static method Main(): int
    using var t := new Three();
    Console.WriteLine(t.Current().ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\n");
}
