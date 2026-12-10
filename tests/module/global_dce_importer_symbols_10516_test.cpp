// Issue #10516 cross-module control: object emission runs GlobalDCE (every
// compile, the library `-c` artifact included), and an importer must still
// find everything it relies on in the library's object.
//
// §2.8.4 rule 5 (v0.361): "a process contains exactly one copy of each
// module's code and, for each type — including each generic instantiation —
// exactly one static state and one runtime identity, regardless of link mode
// and regardless of how many compilations emitted code for the type."
//
// The shape: the library's `Counter.Bump` writes the generic instantiation's
// static `Reg<int>.Hits` (a `linkonce_odr` global the library and the
// importer each define, which the linker folds to ONE cell), `Counter.Label`
// calls the library's generic `Fmt.Show<int>`, and nothing in the library
// itself calls `Bump`, `Label` or `Show`: they are reachable only from the
// importer's object. The importer also re-forms `Show` at `int` and `long`.
//
// GREEN ON THE BASE, BY DESIGN: this row is the control for an over-eager
// DCE, not the bug pin (that is codegen's
// global_dce_unreferenced_helpers_10516). It goes red under each plausible
// wrong DCE: one that does not root the externally visible definitions (the
// library's exports vanish and the link fails), one that drops `llvm.used`
// (the library's `.bezel.meta` vanishes and `import DceLib;` cannot be
// resolved), and one that internalizes the `linkonce_odr` instantiation
// state before deleting it (two `Hits` cells: the importer reads 40, not 42).

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;
using bezel::test::runAotModules;

BEZEL_TEST(global_dce_importer_symbols_10516,
           importer_keeps_library_exports_and_one_instantiation_static_spec_2_8_4_rule_5) {
    const std::string lib =
        "module DceLib;\n"
        "public class Reg<T>\n"
        "  public static Hits: int := 0;\n"
        "end Reg;\n"
        "public class Fmt\n"
        "  public static method Show<T>(v: T): string\n"
        "    return $\"[{v}]\";\n"
        "  end Show;\n"
        "end Fmt;\n"
        "public class Counter\n"
        "  public static method Bump()\n"
        "    Reg<int>.Hits := Reg<int>.Hits + 1;\n"
        "  end Bump;\n"
        "  public static method Label(v: int): string\n"
        "    return Fmt.Show<int>(v);\n"
        "  end Label;\n"
        "end Counter;\n";
    const std::string app =
        "module DceApp;\n"
        "import DceLib;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    Counter.Bump();\n"
        "    Counter.Bump();\n"
        "    Reg<int>.Hits := Reg<int>.Hits + 40;\n"
        "    Console.WriteLine(Reg<int>.Hits);\n"
        "    Console.WriteLine(Counter.Label(7));\n"
        "    Console.WriteLine(Fmt.Show<int>(8));\n"
        "    Console.WriteLine(Fmt.Show<long>(9));\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModules(
        {ModuleSource{"DceLib", lib}, ModuleSource{"DceApp", app}}, "DceApp");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 42: both writes through the library and the importer's own write land in
    // the ONE `Reg<int>.Hits` cell (§2.8.4 rule 5).
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n[7]\n[8]\n[9]\n");
}
