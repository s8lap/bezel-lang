// Regression test for issue #9829, the IMPORTED shape: a user
// `IEnumerable<string>` whose enumerator's `Current` returns a field, declared
// in a library and drained by §5 terminals in the importing module (stdlib §5,
// §29.11; spec §28.3.11, §28.9, §28.11, v0.360). The snapshot's per-element
// +1 leaked over an interface-typed receiver and was released before the
// element was read over a class-typed one (heap-use-after-free).

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

BEZEL_TEST(imported_enumerable_string_field_current_drain_9829, imported_source_every_terminal) {
    const std::string lib =
        "module XLib;\n"
        "public class SEn: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  private _v: string;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    if _i >= 3 then return false; end;\n"
        "    _i := _i + 1;\n"
        "    return true;\n"
        "  end MoveNext;\n"
        "  public property Current: string => _v;\n"
        "end SEn;\n"
        "public class SGen: IEnumerable<string>\n"
        "  private _v: string;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<string>\n"
        "    return new SEn(_v);\n"
        "  end GetEnumerator;\n"
        "end SGen;\n";
    const std::string app =
        "module XApp;\n"
        "import XLib;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var tag := \"f\" + i.ToString();\n"
        "      var v: SGen := new SGen(tag);\n"
        "      acc := acc + v.First().Length + v.Last().Length + v.Count();\n"
        "      acc := acc + v.ToArray().Count;\n"
        "      var w: IEnumerable<string> := new SGen(tag);\n"
        "      acc := acc + w.Count() + w.Min().Length + w.ToArray().Count;\n"
        "      if w.Contains(\"f\" + i.ToString()) then acc := acc + 1; end;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModulesChecked(
        {ModuleSource{"XLib", lib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // per iteration (len = len("f<i>"), summing to 690 over the loop):
    //   v.First + v.Last         : 2 * len
    //   v.Count + v.ToArray.Count: 3 + 3
    //   w.Count + w.ToArray.Count: 3 + 3
    //   w.Min                    : len
    //   Contains                 : 1
    // => 3 * 690 + 200 * 13 = 2070 + 2600 = 4670
    BEZEL_EXPECT_EQ(r.stdoutText, "4670\n");
}
