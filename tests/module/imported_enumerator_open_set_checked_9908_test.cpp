// Regression tests for issue #9908 -- the `IEnumerable<T>` view and the
// `for`-in of a user source whose `GetEnumerator` is dispatched (an OPEN
// candidate set) drove the returned object as a class the compiling module
// listed, with no run-time check, although a DOWNSTREAM module can return an
// instance of a class this module never sees.
//
// WHAT THE DOCUMENTS REQUIRE: stdlib §5 and spec §29.2 / §29.11 (v0.360): a
// terminal or `for`-in drives the `MoveNext` / `Current` of the object
// `GetEnumerator` returned; spec §12.1 / §14.2 (v0.360): a call through a
// base-typed receiver runs the override of the object's own class.
//
// THE DEFECT: the library `XLib` compiles `Tools.Total` over an abstract
// source `ASrc`. Its candidate set holds only the classes `XLib` sees: with an
// abstract `AbsEn` only, the set was empty and the raw source was driven as
// an enumerator (SIGSEGV); with one concrete `LibConc: AbsEn`, every object
// was driven as `LibConc` (the importer's `AppConc` read through
// `LibConc.Current`); with an unrelated `LibEn`, the importer's own `AppEn`
// was driven as `LibEn`. THE FIX: an open set is checked at run time whatever
// its size; an object of no listed class is driven through the root class it
// IS an instance of (`AbsEn`: its own `MoveNext`, the object's own
// `Current` override through the vtable), and an object of none traps with a
// fatal naming #9908 (`narrow #9908`: an unrelated `IEnumerator<T>`
// implementation needs the class-implemented `IEnumerator` dispatch of #8474
// to be driven). Every row is RED on the base (r30-c1 @ 0a04ac3bb, re-proved @ 8f32cd0fb).

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

const char* const kAbsEn =
    "public abstract class AbsEn: IEnumerator<int>\n"
    "  protected _i: int := 0;\n"
    "  public constructor() end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    return _i <= 4;\n"
    "  end MoveNext;\n"
    "  public abstract property Current: int;\n"
    "end AbsEn;\n";

// `Sum Count view-for-in direct-for-in`, over the view and the source itself.
const char* const kSrcAndTools =
    "public abstract class ASrc: IEnumerable<int>\n"
    "  public constructor() end constructor;\n"
    "  public abstract method GetEnumerator(): owned IEnumerator<int>;\n"
    "end ASrc;\n"
    "public class Tools\n"
    "  public static method Total(s: ASrc): string\n"
    "    var d: IEnumerable<int> := s;\n"
    "    var n := 0;\n"
    "    for var x in d do n := n + x; end for;\n"
    "    var m := 0;\n"
    "    for var x in s do m := m + x; end for;\n"
    "    return d.Sum().ToString() + \" \" + d.Count().ToString() + \" \" +\n"
    "           n.ToString() + \" \" + m.ToString();\n"
    "  end Total;\n"
    "end Tools;\n";

// The importer: `AppConc: AbsEn` (a layout `AbsEn`'s subclasses in `XLib`
// do not share) returned by the override of `ASrc.GetEnumerator`, 200 times.
const char* const kAppConc =
    "module XApp;\n"
    "import XLib;\n"
    "public class AppConc: AbsEn\n"
    "  private _pad: string := \"pad\";\n"
    "  private _l: long := 9;\n"
    "  public constructor() end constructor;\n"
    "  public override property Current: int => _i * 100;\n"
    "end AppConc;\n"
    "public class S: ASrc\n"
    "  public constructor() end constructor;\n"
    "  public override method GetEnumerator(): owned IEnumerator<int>\n"
    "    return new AppConc();\n"
    "  end GetEnumerator;\n"
    "end S;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    for var r in 0..<200 do\n"
    "      var l := Tools.Total(new S());\n"
    "      if r = 0 then Console.WriteLine(l); end if;\n"
    "    end for;\n"
    "  end Main;\n"
    "end Program;\n";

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

// The library sees the abstract `AbsEn` only, so its set listed no class.
// Base: SIGSEGV (ASan: SEGV on address 0x0).
BEZEL_TEST(imported_enumerator_open_set_checked_9908, abstract_root_only_downstream_subclass_200x) {
    expectClean(std::string("module XLib;\n") + kAbsEn + kSrcAndTools, kAppConc,
                "1000 4 1000 1000\n");
}

// The issue's one-member set: the library's own `LibConc: AbsEn` was the
// only candidate, and every object was driven as it. Base printed
// `70 4 70 70` (`AppConc` read through `LibConc.Current`, `_i * 7`).
BEZEL_TEST(imported_enumerator_open_set_checked_9908, one_member_set_downstream_subclass_200x) {
    const std::string lib = std::string("module XLib;\n") + kAbsEn +
        "public class LibConc: AbsEn\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * 7;\n"
        "end LibConc;\n" + kSrcAndTools;
    expectClean(lib, kAppConc, "1000 4 1000 1000\n");
}

// An importer's `AppEn` that implements `IEnumerator<int>` afresh: no class
// the library lists or roots can drive it, so the program stops rather than
// running `LibEn`'s members over it. Base: `42 3 42 42` printed, exit 0.
BEZEL_TEST(imported_enumerator_open_set_checked_9908, unrelated_downstream_enumerator_traps) {
    const std::string lib = std::string("module XLib;\n") +
        "public class LibEn: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 7;\n"
        "end LibEn;\n" + kSrcAndTools;
    const std::string app =
        "module XApp;\n"
        "import XLib;\n"
        "public class AppEn: IEnumerator<int>\n"
        "  private _pad: string := \"pad\";\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 100;\n"
        "end AppEn;\n"
        "public class S: ASrc\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new AppEn();\n"
        "  end GetEnumerator;\n"
        "end S;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    Console.WriteLine(Tools.Total(new S()));\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModulesChecked(
        {ModuleSource{"XLib", lib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);  // the #9908 fatal, not an exit
    BEZEL_EXPECT_EQ(r.stdoutText, "");
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "terminated by signal 6"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "IEnumerable<T> view or for-in was not compiled to drive"));
}
