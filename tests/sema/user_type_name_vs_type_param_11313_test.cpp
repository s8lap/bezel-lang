// Regression test for issue #11313 (§14.1 / §2.7 rule 1, v0.376).
//
// Bug: with `import System.Serialization;` a program could not declare a
// class named `T` — it was refused with "type parameter `T` reuses the name
// of a type parameter in enclosing scope" (×21) although the program
// declares NO type parameter at all, plus 16 "no member `Deserialize` on type
// `T`" and 2 ownership diagnostics.
//
// THE CAUSE (two defects, both in the name-resolution layer).
//
//  1. `src/sema/TypeResolution_Names.cpp`'s §14.1 method-type-parameter check
//     compared the NAME alone against every scope from the enclosing scope
//     upward. §14.1 says "a generic method's type parameter does not reuse
//     the name of a TYPE PARAMETER in scope at its declaration" — a
//     same-named TYPE (a class, a record, an enum, an interface, a type
//     alias) is not a type parameter. The scope table's null value is the
//     generic-parameter MARKER, so the check now fires only for a marker.
//
//  2. `src/sema/ExprTypecheck.cpp`'s `ExprTC::lookupName` let a module-level
//     TYPE declaration capture an in-scope TYPE PARAMETER at a member-access
//     target. §2.7 rule 1: "The type parameters in scope are among the types
//     this rule finds … A type parameter is found at the link of the
//     declaration that declares it: a method's … in LOCAL SCOPE" — so the
//     method's own `T` outranks the module's `class T`.
//
// WHY THE IMPORT TRIGGERS IT. `src/driver/Driver.cpp` injects the stdlib
// §2.15 `System.Serialization` facades (`Json` / `Binary`) into the unit that
// writes the import, and their methods declare a type parameter `T`. The
// user's module-level names are therefore in scope at the facade methods'
// declarations — which the two rules above must read correctly.
//
// The rows are RED without the fix: the program is refused outright.

#include "support/aot_support.hpp"  // runAot
#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

BEZEL_TEST(user_type_name_vs_type_param_11313,
           class_T_with_serialization_import_compiles_spec_14_1_spec_2_7) {
    auto r = runAot(R"BZ(
module M;
import System;
import System.Serialization;
public class T
end T;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("x\n"));
    BEZEL_EXPECT_FALSE(
        diagnosticMessageContains(r, "reuses the name of a type parameter"));
}

BEZEL_TEST(user_type_name_vs_type_param_11313,
           module_type_T_and_generic_method_T_compile_spec_2_7_spec_14_1) {
    // The same two rules, without the import: a module-level `class T` and a
    // generic method that declares its own `T`. §14.1 forbids the reuse of a
    // TYPE PARAMETER's name, and the module's `class T` is not one; §2.7 rule
    // 1 puts the method's own `T` in local scope, so the body names the
    // parameter and not the module's class.
    auto r = runAot(R"BZ(
module M;
public class T
end T;
public class C
  public method M<T>(x: T): T
    return x;
  end M;
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("x");
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("x\n"));
    BEZEL_EXPECT_FALSE(
        diagnosticMessageContains(r, "reuses the name of a type parameter"));
}
