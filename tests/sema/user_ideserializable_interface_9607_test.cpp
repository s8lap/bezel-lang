// Regression test for issue #9607 (§2.2 / §2.3 / §9.8, v0.376).
//
// Bug: a USER-declared `interface IDeserializable` was read as the BUILT-IN
// `IDeserializable` by the §9.8 serialization-synthesis check, so a class
// that merely implemented the user's own interface was refused with the
// synthesized-factory constructor-selection diagnostic.
//
// THE CAUSE. `src/sema/TypeResolution_Checks.cpp`'s `declaredConformance(td,
// "IDeserializable")` compared the base list's LAST NAME PART with the
// interface name — a TEXT comparison, so the user's interface and the
// built-in were indistinguishable.
//
// THE SPEC. §2.2 (v0.360): "A declaration in the current module shadows any
// same-named import for bare-name purposes" — and §2.3's row for the
// auto-imported `System` says the same of `ISerializable` / `IDeserializable`:
// every always-available name "may be shadowed by local declarations under the
// normal name-resolution rules". So the base-list entry `IDeserializable` in
// the program below names the USER's interface, and §9.8's synthesis (which
// is keyed on the standard library's capability interface, stdlib §2.14) does
// not apply to it.
//
// THE FIX. The check reads the SYMBOL (`sema::declaresBuiltinInterface`, the
// predicate the rest of §9.8 and codegen already read) instead of the text.
//
// The row is RED without the fix: the program is refused with
// "class `K` declares `IDeserializable` (`serialized tree`): no constructor
// has parameter names matching the serialized component set {}".

#include "support/aot_support.hpp"  // runAot
#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

BEZEL_TEST(user_ideserializable_interface_9607,
           user_interface_is_not_the_builtin_spec_2_2_spec_9_8) {
    auto r = runAot(R"BZ(
module M;

public interface IDeserializable
  method Foo(): int;
end IDeserializable;

public class K: IDeserializable
  public method Foo(): int => 5;
end K;

public class Program
  public static method Main()
    using var k := new K();
    Console.WriteLine(k.Foo());
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
    // The §9.8 synthesis must not have fired: no constructor-selection
    // diagnostic, and no eligibility diagnostic either.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "declares `IDeserializable`"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "not serialization-eligible"));
}
