// Regression test for issue #9898, the IMPORTED shape. The library exports an
// abstract enumerator class (`AbsEn`: inherited `MoveNext`, `abstract property
// Current`), its concrete subclass `ConcEn`, and a source `LSrc` whose
// `virtual` `GetEnumerator` returns a `ConcEn`. The importer declares its OWN
// abstract enumerator `AbsLoc` with a concrete `ConcLoc`, an unrelated
// `LocEn`, and a local source returning a `ConcLoc`. An imported source's
// `GetEnumerator` has no body to read, so its candidate set is OPEN and walks
// the local and the imported classes alike (stdlib §5, spec §29.11, §12.5,
// v0.360). Base (r30-c1 @ 8c5d9d0b9): the set admitted the abstract `AbsLoc`,
// whose `Current` has no getter, dropped itself, and drove both sources'
// enumerators as `LocEn` (ASan heap-buffer-overflow). The fix: an `abstract`
// class is never a candidate, so each object is driven as the concrete class
// it is.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

BEZEL_TEST(imported_abstract_enumerator_class_9898, imported_source_and_abstract_enumerators_local_and_imported) {
    const std::string lib =
        "module XLib;\n"
        "public abstract class AbsEn: IEnumerator<int>\n"
        "  protected _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public abstract readonly property Current: int;\n"
        "end AbsEn;\n"
        "public class ConcEn: AbsEn\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * 100;\n"
        "end ConcEn;\n"
        "public class LSrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new ConcEn();\n"
        "  end GetEnumerator;\n"
        "end LSrc;\n";
    const std::string app =
        "module XApp;\n"
        "import XLib;\n"
        "public class LocEn: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private _pad: string := \"pad\";\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end LocEn;\n"
        "public abstract class AbsLoc: IEnumerator<int>\n"
        "  protected _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public abstract readonly property Current: int;\n"
        "end AbsLoc;\n"
        "public class ConcLoc: AbsLoc\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * 7;\n"
        "end ConcLoc;\n"
        "public class Src: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new ConcLoc();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var d: IEnumerable<int> := new LSrc();\n"
        "    Console.WriteLine(d.Sum());\n"
        "    Console.WriteLine(d.Count());\n"
        "    var n := 0;\n"
        "    for var x in d do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var l: LSrc := new LSrc();\n"
        "    n := 0;\n"
        "    for var x in l do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var e: IEnumerable<int> := new Src();\n"
        "    Console.WriteLine(e.Sum());\n"
        "    Console.WriteLine(e.Count());\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModulesChecked(
        {ModuleSource{"XLib", lib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1000\n4\n1000\n1000\n21\n2\n");
}
