// Regression tests for #10833, the TWO-MODULE twins (§2.8.3 rule 3 and 4,
// v0.363): the ITAB KEY of `IGet<Q?>` and of `IGet<Qn>` (`Qn` a record named
// like the nullable's old mangle) must be two names, and the SAME name in
// every module — the exporting module's class puts the key in its itmap and
// the importing module's dispatch looks it up by address, so a key whose
// spelling depended on the module (or collapsed `Q?` onto `Qn`) dispatches
// to the wrong witness.
//
// per §11.1, §11.2, §2.8.3 rules 3 and 4, v0.363, #10833, #10561

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The library: the interface, the two records, a class listing BOTH
// instantiations, and static dispatchers that call through each view (so a
// library-side dispatch meets an app-side class).
const char* kLib =
    "module XL; import System; "
    "public record Q(V: int); "
    "public record Qn(V: long, S: string, W: long, Z: long); "
    "public interface IGet<T> method Get(x: T): string; end IGet; "
    "public class C: IGet<Q?>, IGet<Qn> "
    "  public constructor() end constructor; "
    "  public method Get(x: Q?): string "
    "    if x is null then return \"Q?-null\"; end if; "
    "    return \"Q?-witness \" + x!.V.ToString(); end Get; "
    "  public method Get(x: Qn): string return \"Qn-witness \" + x.S; end Get; "
    "end C; "
    "public class Via "
    "  public static method CallQn(g: IGet<Qn>): string "
    "    return g.Get(new Qn(7L, \"s\", 2L, 3L)); end CallQn; "
    "  public static method CallQ(g: IGet<Q?>): string "
    "    return g.Get(new Q(5)); end CallQ; "
    "end Via;";

JitResult runApp(const std::string& appBody) {
    return runAotModules(
        {ModuleSource{"XL", kLib},
         ModuleSource{"App", "module App; import System; import XL; " + appBody}},
        "App");
}

void expectRan(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The class and the dispatch are in DIFFERENT modules from the call site's
// point of view: the exporter's class, the importer's `IGet<Qn>` view.
BEZEL_TEST(xmod_generic_interface_nullable_vs_record_itab_key_10833,
           imported_class_called_through_each_view) {
    JitResult r = runApp(
        "public class Program "
        "  public static method Main(): int "
        "    using var c := new C(); "
        "    var b: IGet<Qn> := c; "
        "    Console.WriteLine(b.Get(new Qn(7L, \"s\", 2L, 3L))); "
        "    var a: IGet<Q?> := c; "
        "    Console.WriteLine(a.Get(new Q(5))); "
        "    Console.WriteLine(a.Get(null)); "
        "    return 0; end Main; "
        "end Program;");
    expectRan(r, "Qn-witness s\nQ?-witness 5\nQ?-null\n");
}

// The class is declared in the IMPORTING module, the dispatch runs in the
// LIBRARY: the key the app's itmap carries must be the key the library's
// dispatcher looks up.
BEZEL_TEST(xmod_generic_interface_nullable_vs_record_itab_key_10833,
           app_class_dispatched_by_library_through_each_view) {
    JitResult r = runApp(
        "public class D: IGet<Q?>, IGet<Qn> "
        "  public constructor() end constructor; "
        "  public method Get(x: Q?): string "
        "    if x is null then return \"D Q?-null\"; end if; "
        "    return \"D Q?-witness \" + x!.V.ToString(); end Get; "
        "  public method Get(x: Qn): string "
        "    return \"D Qn-witness \" + x.S; end Get; "
        "end D; "
        "public class Program "
        "  public static method Main(): int "
        "    using var d := new D(); "
        "    Console.WriteLine(Via.CallQn(d)); "
        "    Console.WriteLine(Via.CallQ(d)); "
        "    return 0; end Main; "
        "end Program;");
    expectRan(r, "D Qn-witness s\nD Q?-witness 5\n");
}
