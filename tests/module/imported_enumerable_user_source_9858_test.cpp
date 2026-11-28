// Regression test for issue #9858, the IMPORTED shape: a user
// `IEnumerable<int>` source declared in a library, consumed by a module that
// declares its OWN enumerator classes (one an `IEnumerator<string>` decoy).
// The importer's wrapper and `for`-in guessed a local enumerator class instead
// of driving the imported source's `LEn` (stdlib §5, §29.11; spec §14.2,
// v0.360). Base (r30-c1 @ 54fdae2e5) printed 30 30 30; the fix prints 6 30 6.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

BEZEL_TEST(imported_enumerable_user_source_9858, imported_source_with_local_decoy_enumerators) {
    const std::string lib =
        "module XLib;\n"
        "public class LEn: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end LEn;\n"
        "public class LSrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new LEn();\n"
        "  end GetEnumerator;\n"
        "end LSrc;\n";
    const std::string app =
        "module XApp;\n"
        "import XLib;\n"
        "public class DecS: IEnumerator<string>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: string => \"\";\n"
        "end DecS;\n"
        "public class LocEn: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "end LocEn;\n"
        "public class LocSrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new LocEn();\n"
        "  end GetEnumerator;\n"
        "end LocSrc;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: IEnumerable<int> := new LSrc();\n"
        "    Console.WriteLine(a.Sum());\n"
        "    var b: IEnumerable<int> := new LocSrc();\n"
        "    Console.WriteLine(b.Sum());\n"
        "    var n := 0;\n"
        "    for var x in a do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModulesChecked(
        {ModuleSource{"XLib", lib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n30\n6\n");
}
