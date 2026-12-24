// #10933 (§12.1 / §11.6 / §8.1, v0.376): a class cannot override a
// `private` virtual of a base NESTED in it when the base also has a visible
// overload of that name.
//
// THE DEFECT. §11.6: "an enclosing class sees the `private` members of the
// types nested in it", and §12.1: "Visibility, return type, parameter types,
// and parameter modifiers must match the base member exactly" — with the
// `private` virtual of a base nested in the deriving class an override
// TARGET, "where §11.6 makes it visible".
//
// The hiding/override check collected ONE list of override candidates per
// NAME: the base members that BLOCK a name (§12.2's blocked-name set) and —
// only when that list had NO entry for the name — the visible members of a
// base NESTED in the deriving class (§11.6's lexical grant). So an `override`
// of a nested base's `private` virtual was compared against a DIFFERENT
// member of the same NAME — the visible public overload beside it — and
// refused with §12.1's own wording, against a member the override never
// meant:
//
//   "override of `F` does not match the base member's visibility (§12.1)"
//   "override of `F` does not match the base member's parameter types (§12.1)"
//
// The same happened for a legal override of `Object`'s own member beside a
// `private` one of the same name: `Outer.Equals(Object?)` was compared with
// the nested base's `private Equals(int)` and refused, instead of filling
// `Object`'s slot (§8.1 / §12.2).
//
// THE FIX. ONE list of override candidates per name — the blocking base
// members of the name AND the visible members of a base nested in the
// deriving class — and the override is matched against the candidate its
// OWN signature names (§12.1: "An `override` matches exactly one virtual
// member"). A declaration at `Object`'s own signature reaches `Object`'s
// SLOT (§8.1 / §12.2: the trio "block only a declaration at their own
// signature ... which `override` reaches and nothing else does"), and a
// member of a nested base of the same name at ANOTHER signature does not
// compete for that slot.
//
// The rows below are the ADMITTING side, each of them RED without the fix
// (the program is REJECTED on the base). The must-still-admit shapes — a
// nested base with NO visible overload beside the private one, and the
// must-still-refuse shapes — are the lane's corpus candidates, not rows
// here.
#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;

namespace {

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The ADMITTING side of §12.1: the program compiles, RUNS, and prints the
// value the OVERRIDDEN member's own body would produce (2), not the
// nested base's private virtual's (1) and not the visible public overload
// beside it (5) — the dispatch reached the RIGHT slot.
void expectOverrideAdmitted(const JitResult& r, const std::string& stdoutText,
                            int exitCode) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, stdoutText);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
}

}  // namespace

// THE ISSUE'S OWN REPRO (§12.1 / §11.6). The nested base declares a
// `private virtual F(s: string)` and a `public virtual F(x: int)` beside it;
// the enclosing class overrides the PRIVATE one. The call goes through the
// base class (`Inner.Use` calls `this.F("a")`), so the value 2 proves the
// override's own body ran.
//
// 200 rounds x 2 = 400; 400 mod 251 = 149.
BEZEL_TEST(override_nested_base_private_10933,
           nested_private_virtual_with_visible_overload_admitted_spec_12_1) {
    auto r = runAotChecked(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var o: Outer := new Outer();
      total := total + o.Use();
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
public class Outer: Outer.Inner
  public class Inner
    private virtual method F(s: string): int => 1;
    public virtual method F(x: int): int => 5;
    public method Use(): int => this.F("a");
  end Inner;
  private override method F(s: string): int => 2;
end Outer;
)");
    expectOverrideAdmitted(r, "400\n", 149);
    assertNoLeak(r);
}

// THE ISSUE'S SECOND REPRO (§12.1 / §8.1 / §12.2). The nested base declares
// a `private virtual Equals(x: int)`; the enclosing class declares
// `Equals(other: Object?)`, which fills `Object`'s SLOT — the receiver is
// statically an `Object`, so the call reaches the slot and not the nested
// base's `private Equals(int)` (whose body answers `false`).
//
// 200 rounds x 1 = 200; 200 mod 251 = 200.
BEZEL_TEST(override_nested_base_private_10933,
           nested_private_virtual_beside_object_slot_admitted_spec_12_1) {
    auto r = runAotChecked(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var o: Object := new Outer();
      total := total + (if o.Equals(null) then 1 else 0);
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
public class Outer: Outer.Inner
  public class Inner
    private virtual method Equals(x: int): bool => false;
    public method Use(): bool => this.Equals(1);
  end Inner;
  public override method Equals(other: Object?): bool => other = null;
  public override method GetHashCode(): int => 1;
end Outer;
)");
    expectOverrideAdmitted(r, "200\n", 200);
    assertNoLeak(r);
}

// THE GENERIC NESTED BASE, INSTANTIATED AT `string` (§12.1 / §11.6). The
// nested base is `Inner<T>` and the enclosing class derives from
// `Inner<string>`, so the private virtual is `F(s: string)`; the visible
// public overload beside it takes a `bool`, so the two are distinguishable
// at every instantiation.
BEZEL_TEST(override_nested_base_private_10933,
           nested_private_virtual_generic_at_string_admitted_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class Program
  public static method Main(): int
    Console.WriteLine((new Outer().Use()).ToString());
    return 0;
  end Main;
end Program;
public class Outer: Outer.Inner<string>
  public class Inner<T>
    private virtual method F(s: T): int => 1;
    public virtual method F(x: bool): int => 5;
    public method Use(): int => this.F(default(T));
  end Inner;
  private override method F(s: string): int => 2;
end Outer;
)");
    expectOverrideAdmitted(r, "2\n", 0);
}

// THE GENERIC NESTED BASE, INSTANTIATED AT `int` (§12.1 / §11.6). The same
// shape at the other instantiation: the private virtual is `F(s: int)`.
BEZEL_TEST(override_nested_base_private_10933,
           nested_private_virtual_generic_at_int_admitted_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class Program
  public static method Main(): int
    Console.WriteLine((new Outer().Use()).ToString());
    return 0;
  end Main;
end Program;
public class Outer: Outer.Inner<int>
  public class Inner<T>
    private virtual method F(s: T): int => 1;
    public virtual method F(x: bool): int => 5;
    public method Use(): int => this.F(default(T));
  end Inner;
  private override method F(s: int): int => 2;
end Outer;
)");
    expectOverrideAdmitted(r, "2\n", 0);
}

// THE IMPORTED MODULE (§12.1 / §11.6). The library module declares the
// nested base and the enclosing class; the importing module names the
// library's class. The library is compiled as its own root module, so
// §12.1's rule applies to the declaration it carries.
BEZEL_TEST(override_nested_base_private_10933,
           nested_private_virtual_in_imported_module_admitted_spec_12_1) {
    const std::string lib =
        "module Lib;\n"
        "import System;\n"
        "public class Outer: Outer.Inner\n"
        "  public class Inner\n"
        "    private virtual method F(s: string): int => 1;\n"
        "    public virtual method F(x: int): int => 5;\n"
        "    public method Use(): int => this.F(\"a\");\n"
        "  end Inner;\n"
        "  private override method F(s: string): int => 2;\n"
        "end Outer;\n";
    const std::string app =
        "module M;\n"
        "import System;\n"
        "import Lib;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine((new Lib.Outer().Use()).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModules({ModuleSource{"Lib", lib}, ModuleSource{"M", app}},
                           "M");
    expectOverrideAdmitted(r, "2\n", 0);
}
