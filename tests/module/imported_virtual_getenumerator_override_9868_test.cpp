// Regression tests for issue #9868, the IMPORTED shapes: a library declares a
// source with a `virtual` (or `abstract`) `GetEnumerator`, and the importer
// holds an instance of an overriding subclass (imported or its own) in a
// BASE-typed local converted to `IEnumerable<int>`. Spec §12.1 (v0.360): the
// call runs the runtime class's override; stdlib §5, §29.11: a terminal or
// `for`-in drives the enumerator it returns.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

void expectClean(const std::string& lib, const std::string& app,
                 const std::string& out) {
    auto r = runAotModulesChecked(
        {ModuleSource{"XLib", lib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// An imported subclass (`LDerived`) and a local one (`AppSrc`) of an imported
// `virtual` source. Base (r30-c1 @ 573ffa9e3) printed 6 3 6 6 6: every read
// through the `IEnumerable<int>` view ran `LBase.GetEnumerator`.
BEZEL_TEST(imported_virtual_getenumerator_override_9868, imported_and_local_subclass_of_imported_virtual_source) {
    const std::string lib =
        "module XLib;\n"
        "public class LEnA: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end LEnA;\n"
        "public class LEnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "end LEnB;\n"
        "public class LBase: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new LEnA();\n"
        "  end GetEnumerator;\n"
        "end LBase;\n"
        "public class LDerived: LBase\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new LEnB();\n"
        "  end GetEnumerator;\n"
        "end LDerived;\n";
    const std::string app =
        "module XApp;\n"
        "import XLib;\n"
        "public class AppEn: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 100;\n"
        "end AppEn;\n"
        "public class AppSrc: LBase\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new AppEn();\n"
        "  end GetEnumerator;\n"
        "end AppSrc;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: LBase := new LDerived();\n"
        "    var da: IEnumerable<int> := a;\n"
        "    Console.WriteLine(da.Sum());\n"
        "    Console.WriteLine(da.Count());\n"
        "    var b: LBase := new AppSrc();\n"
        "    var db: IEnumerable<int> := b;\n"
        "    Console.WriteLine(db.Sum());\n"
        "    var n := 0;\n"
        "    for var x in db do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var e: IEnumerable<int> := new LBase();\n"
        "    Console.WriteLine(e.Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(lib, app, "30\n2\n1000\n1000\n6\n");
}

// An imported `abstract` `GetEnumerator`, overridden by the importer. Base:
// the wrapper called the imported abstract method's symbol directly, which
// does not exist (link error: undefined symbol
// `bz$XLib.LAbs$GetEnumerator`).
BEZEL_TEST(imported_virtual_getenumerator_override_9868, imported_abstract_source_overridden_by_importer) {
    const std::string lib =
        "module XLib;\n"
        "public class LEnA: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end LEnA;\n"
        "public class LEnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "end LEnB;\n"
        "public class LBase: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new LEnA();\n"
        "  end GetEnumerator;\n"
        "end LBase;\n"
        "public class LDerived: LBase\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new LEnB();\n"
        "  end GetEnumerator;\n"
        "end LDerived;\n"
        "public abstract class LAbs: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public abstract method GetEnumerator(): owned IEnumerator<int>;\n"
        "end LAbs;\n";
    const std::string app =
        "module XApp;\n"
        "import XLib;\n"
        "public class AppEn: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 100;\n"
        "end AppEn;\n"
        "public class AppSrc: LBase\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new AppEn();\n"
        "  end GetEnumerator;\n"
        "end AppSrc;\n"
        "public class AppAbs: LAbs\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new AppEn();\n"
        "  end GetEnumerator;\n"
        "end AppAbs;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: LBase := new LDerived();\n"
        "    var da: IEnumerable<int> := a;\n"
        "    Console.WriteLine(da.Sum());\n"
        "    Console.WriteLine(da.Count());\n"
        "    var b: LBase := new AppSrc();\n"
        "    var db: IEnumerable<int> := b;\n"
        "    Console.WriteLine(db.Sum());\n"
        "    var n := 0;\n"
        "    for var x in db do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var c: LAbs := new AppAbs();\n"
        "    var dc: IEnumerable<int> := c;\n"
        "    Console.WriteLine(dc.Sum());\n"
        "    var e: IEnumerable<int> := new LBase();\n"
        "    Console.WriteLine(e.Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(lib, app, "30\n2\n1000\n1000\n1000\n6\n");
}
