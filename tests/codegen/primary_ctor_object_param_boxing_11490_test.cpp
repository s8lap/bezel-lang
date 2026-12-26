// #11490 (§8.6, §22.10, v0.377): the argument for a primary-constructor
// parameter declared `Object` or an interface is boxed when it is a value.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"         // runAotChecked
#include "test_harness.hpp"

namespace {

// Runs `body` 100 times against `decls`. The program must print `out`, with
// neither a memory error nor a leak.
void expectClean(const std::string& decls, const std::string& body,
                 const std::string& out) {
    auto r = bezel::test::runAotChecked(
        "module M; import System;"
        "public record Pt(X: int, Y: int);"
        "public interface IShape method Area(): int; end IShape;"
        "public record Sq(S: int): IShape"
        "  public method Area(): int => S * S;"
        "end Sq;" + decls +
        "public class Program"
        "  public static method Main(): int"
        "    var total := 0;"
        "    for var i in 0 ..< 100 do " + body + " end for;"
        "    Console.WriteLine(total);"
        "    return 0;"
        "  end Main;"
        "end Program;");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    for (const auto& d : r.diagnostics.diagnostics()) {
        BEZEL_EXPECT_TRUE(d.message.find("LeakSanitizer") == std::string::npos);
        BEZEL_EXPECT_TRUE(d.message.find("AddressSanitizer") ==
                          std::string::npos);
    }
}

const std::string kK =
    "public class K(v: Object)"
    "  public N: int := 1;"
    "  public method Get(): Object => v;"
    "end K;";
const std::string kShape =
    "public class S(v: IShape)"
    "  public method Area(): int => v.Area();"
    "end S;";

}  // namespace

// The program of the issue.
BEZEL_TEST(primary_ctor_object_param_boxing_11490, value_argument_of_new_is_boxed) {
    expectClean(kK,
                "using var k := new K(i);"
                "total := total + ((k.Get() as int) ?? -1000);",
                "4950\n");
}

// §8.6: an interface that the value type implements.
BEZEL_TEST(primary_ctor_object_param_boxing_11490, record_argument_is_boxed_at_an_interface_parameter) {
    expectClean(kShape,
                "using var s := new S(new Sq(i));"
                "total := total + s.Area();",
                "328350\n");
}

// §22.10: no body mentions the parameter; the disposer reads its slot.
BEZEL_TEST(primary_ctor_object_param_boxing_11490, uncaptured_parameter_gets_a_box_too) {
    expectClean("public class U(v: Object)  public N: int := 1; end U;",
                "using var u := new U(new Pt(i, 1));"
                "total := total + u.N;",
                "100\n");
}

// §12.8, §22.10: `base(...)`, `this(...)` and the clause fill the same slot.
BEZEL_TEST(primary_ctor_object_param_boxing_11490, chain_calls_and_inheritance_clause_box) {
    expectClean(kK + "public class B: K"
                "  public constructor(n: int) base(n); end constructor;"
                "end B;"
                "public class C(n: int): K(n) end C;"
                "public class T(v: Object, k: int)"
                "  public constructor(n: int) this(n, 1); end constructor;"
                "  public method Get(): Object => v;"
                "  public method Key(): int => k;"
                "end T;",
                "using var b := new B(i); using var c := new C(i);"
                "using var t := new T(i);"
                "total := total + ((b.Get() as int) ?? -1000)"
                "    + ((c.Get() as int) ?? -1000) + ((t.Get() as int) ?? -1000)"
                "    + t.Key();",
                "14950\n");
}

// §22.5: a default is the argument of a call that omits it.
BEZEL_TEST(primary_ctor_object_param_boxing_11490, default_value_is_boxed) {
    expectClean("public class D(v: Object := 7)"
                "  public method Get(): Object => v;"
                "end D;",
                "using var d := new D();"
                "total := total + ((d.Get() as int) ?? -1000);",
                "700\n");
}
