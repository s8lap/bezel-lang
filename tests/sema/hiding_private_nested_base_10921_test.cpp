// fix #10921 (spec §12.2 / §11.6, v0.377): a `private` base member blocks
// the name in a class the base class is NESTED IN — the direction the
// blocked-name set used to let through.
//
// THE DEFECT. §12.2 (v0.377) states the blocked-name set: "a `private` base
// member blocks exactly where §11.6 makes it visible at the derived
// declaration site, which is in a derived class nested in the base class and
// in a derived class that the base class is nested in, at any depth."
// §11.6 grants that visibility in BOTH directions — "a nested class sees
// those of every enclosing class", and "the enclosing class similarly has
// full access to all members, `private` included, of every type nested in
// it" — so `class O: O.N` sees `N`'s `private` members and is blocked by
// them.
//
// The compiler implemented only the FIRST direction, so `O`'s own `F` was a
// distinct member and the program compiled and ran. The ruling (issue
// #10921): "Visibility decides, in either direction, so `O.F` is a compile
// error." The §12.2 motive names the same ground: "The rule's recorded
// motivation is shadowing a member the author could see".
//
// ORACLE: `runAot` (the AOT pipeline). Every row here is a REJECTION row:
// the program's verdict is a compile-time error, so the rows assert the
// SPECIFIC §12.2 hiding diagnostic BY TEXT (not the mere presence of an
// error) — a rejection for an unrelated reason cannot pass.
// `failedAtCompileTimeWithRealLocation` asserts the diagnostic carries a
// real source location (not the 0:0 placeholder a synthetic diagnostic
// carries).
//
// The MUST-STILL-ADMIT shapes — the `private override` over a `private
// virtual` of a nested base, the class outside the nesting, the sibling
// nested classes, and the class two levels deep in its base — are green on
// the base too, so they are NOT gtest rows (a green-on-base row pins
// nothing); they live in the lane's corpus-candidates directory with the
// deciding spec sentence.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §12.2 hiding diagnostic. Asserted by TEXT, so a rejection for an
// unrelated reason (an unresolved name, a §5.1 conversion failure) cannot
// pass.
bool hasHidingRejection(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("hides an inherited member of the same name") !=
                std::string::npos &&
            d.message.find("12.2") != std::string::npos)
            return true;
    return false;
}

// THE ISSUE'S LITERAL REPRO (§12.2 / §11.6). `O` derives from `O.N`, and
// `N` — nested in `O` — declares a `private method F()`. `O` sees `N.F`
// (§11.6), so `O` may not declare an `F` of its own.
//
// WITHOUT the fix: the program compiles, runs and prints 1, 2.
const char* kMethodRepro =
    "module M;\n"
    "import System;\n"
    "public class O: O.N\n"
    "  public class N\n"
    "    private method F(): int => 1;\n"
    "    public method Use(): int => this.F();\n"
    "  end N;\n"
    "  public method F(): int => 2;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O();\n"
    "    Console.WriteLine(o.Use());\n"
    "    Console.WriteLine(o.F());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The FIELD shape: §12.2's blocked-name set is about NAMES, not about kinds —
// "Declaring a member in a derived class with the same name as any inherited
// member visible at the derived declaration site is a compile error".
//
// WITHOUT the fix: the program compiles, runs and prints 1, 2.
const char* kFieldRepro =
    "module M;\n"
    "import System;\n"
    "public class O: O.N\n"
    "  public class N\n"
    "    private _n: int := 1;\n"
    "    public method Use(): int => _n;\n"
    "  end N;\n"
    "  private _n: int := 2;\n"
    "  public method Mine(): int => _n;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O();\n"
    "    Console.WriteLine(o.Use());\n"
    "    Console.WriteLine(o.Mine());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The STATIC shape: §12.2 "is not limited to instance members. A static
// member's name is likewise unavailable for redeclaration in a derived class
// — static members cannot be virtual (§12.1), so no `override` escape exists
// for them."
//
// WITHOUT the fix: the program compiles, runs and prints 2.
const char* kStaticRepro =
    "module M;\n"
    "import System;\n"
    "public class O: O.N\n"
    "  public class N\n"
    "    private static method F(): int => 1;\n"
    "  end N;\n"
    "  public static method F(): int => 2;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(O.F());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The issue's literal repro: the class that derives from a type nested in it
// is blocked by that type's `private` method.
//
// WITHOUT the fix: the program compiles, runs and prints 1, 2 — the row fails
// on "no §12.2 hiding diagnostic".
BEZEL_TEST(hiding_private_nested_base_10921,
           nested_base_private_method_blocks_the_name_spec_12_2) {
    JitResult r = runAot(kMethodRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasHidingRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The FIELD twin of the same rule.
//
// WITHOUT the fix: the program compiles, runs and prints 1, 2.
BEZEL_TEST(hiding_private_nested_base_10921,
           nested_base_private_field_blocks_the_name_spec_12_2) {
    JitResult r = runAot(kFieldRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasHidingRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The STATIC twin: §12.2's static clause.
//
// WITHOUT the fix: the program compiles, runs and prints 2.
BEZEL_TEST(hiding_private_nested_base_10921,
           nested_base_private_static_method_blocks_the_name_spec_12_2) {
    JitResult r = runAot(kStaticRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasHidingRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
