// #2615: an `owned` field of a collection interface type.
//
// Language spec v0.387, §36.7: "Interface-typed owned fields are admitted because
// runtime dispatch resolves disposal to the underlying class's `Dispose()`". The
// field's holder releases the collection it currently holds, and §38.3 releases the
// one that an assignment displaces.
//
// Every row runs with AddressSanitizer and LeakSanitizer (runAotChecked) and loops.
// `Cell.Live` counts the elements an owning collection still holds.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

JitResult holders(const std::string& types, const std::string& body) {
    return runAotChecked(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Cell\n"
        "  public static Live: int := 0;\n"
        "  public constructor() Cell.Live := Cell.Live + 1; end constructor;\n"
        "  destructor Cell.Live := Cell.Live - 1; end destructor;\n"
        "end Cell;\n" +
        types +
        "public class Program\n"
        "  public static method Keys(i: int): owned Set<string>\n"
        "    var s := new Set<string>(); s.Add($\"key{i}\"); return s;\n"
        "  end Keys;\n"
        "  public static method Cells(): owned OwningArray<Cell>\n"
        "    var a := new OwningArray<Cell>(); a.Add(new Cell()); return a;\n"
        "  end Cells;\n"
        "  static method Go(i: int)\n" + body +
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<50 do Go(i); end;\n"
        "    Console.WriteLine(Cell.Live);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

void expectClean(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n");
}

}  // namespace

BEZEL_TEST(owned_collection_interface_field, spec_36_7_holder_releases_the_collection) {
    expectClean(holders(
        "public class H\n"
        "  private owned _a: ICollection<int> := new Array<int>();\n"
        "  private owned _b: IReadOnlyCollection<int> := new Stack<int>();\n"
        "  private owned _c: ICollection<string> := Program.Keys(1);\n"
        "  private owned _d: IOwningCollection<Cell>;\n"
        "  public constructor(owned d: IOwningCollection<Cell>)\n"
        "    _d := d;\n"
        "  end constructor;\n"
        "end H;\n",
        "    using var h := new H(Program.Cells());\n"));
}

BEZEL_TEST(owned_collection_interface_field, spec_38_3_assignment_releases_the_old_one) {
    expectClean(holders(
        "public class H\n"
        "  public owned F: ICollection<string>? := null;\n"
        "  public owned G: IOwningCollection<Cell>? := null;\n"
        "end H;\n",
        "    using var h := new H();\n"
        "    h.F := Program.Keys(i); h.F := new LinkedList<string>();\n"
        "    h.G := Program.Cells(); h.G := Program.Cells();\n"
        "    if i mod 2 = 0 then h.F := null; h.G := null; end;\n"));
}
