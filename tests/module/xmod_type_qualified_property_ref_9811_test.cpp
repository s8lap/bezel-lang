// Gate-2 fix-forward for #9811 (spec §27.6 / §26.5 rule 2 / §2.8.2, v0.361):
// a type-qualified INSTANCE-property reference (`string.Length`,
// `DateTime.Year`) inside an IMPORTED generic body.
//
// §27.6 (v0.361): "A property reference produces the getter; its type is
// `(Receiver) -> PropertyType` for instance properties". §2.8.2 clause 2
// (v0.361): "An external instantiation behaves identically to a same-module
// instantiation of the same generic at the same arguments."
//
// #9811 forms the reference as a synthesized getter lambda and records it in
// a NEW AST-keyed SemaContext table, `typeQualifiedPropertyRefs_`, which
// codegen reads to lower the reference. ModuleLoader re-parses an imported
// generic body into a FRESH SemaContext and carries that context's AST-keyed
// tables into the importer's (semacontext_ast_side_table_snapshot); a table it
// does not carry is invisible to the importer's codegen. The row compiles the
// SAME program as one module and as two, and asserts both print the same
// thing. MEASURED on bd4e894a7 (the table not carried): the two-module
// program printed 99 for `100 + f(s)` where one module prints 105, a
// `DateTime.Year` getter local degraded to zero with the internal #2434
// warning, and the `Select(string.Length)` sum printed garbage. The `bump` term (100 per iteration) is computed without the getter,
// so a dropped getter is distinguishable from a body that was never
// reconstructed (#2839's vacuity guard); `Holder<T>` carries its `T` field
// first so an un-reconstructed instance call is refused by #2821's layout
// gate rather than silently running the exporter's code.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

// The library half: a generic class whose method body forms the receiver
// shapes a reconstructed body can reach — the `string` keyword (stdlib §9.6
// `Length: int`) and a non-generic built-in head (stdlib §2.5 `DateTime.Year:
// int`) — as a typed local, a target-less local and a LINQ selector (the
// Calls3 fresh-closure sites). A USER head is not exercised: a body naming a
// sibling user type (`Box.Size`, `Pt.X`) is not reconstructed at all on this
// tree (the #2821 layout gate refuses the call, with or without a getter in
// the body), so it cannot reach the table. The selector's source is a
// PARAMETER, not a collection-literal local: a literal local inside a generic
// method body leaks on its own, with no getter involved (#4874 / #8799).
const char* kLibDecls9811 =
    "public class Holder<T>\n"
    "  public v: T?;\n"
    "  public method Measure(s: string, names: Array<string>): int\n"
    "    var f: (string) -> int := string.Length;\n"
    "    var g := string.Length;\n"
    "    var y: (DateTime) -> int := DateTime.Year;\n"
    "    var n := 0;\n"
    "    for var k in names.Select(string.Length) do\n"
    "      n := n + k;\n"
    "    end;\n"
    "    return 100 + f(s) + g(s) + y(new DateTime(2000, 1, 1)) - 2000 + n;\n"
    "  end Measure;\n"
    "end Holder;\n";

const char* kMainBody9811 =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 100 do\n"
    "      using var h := new Holder<string>();\n"
    "      h.v := \"x\";\n"
    "      var names: Array<string> := [\"ab\", \"cde\"];\n"
    "      t := t + h.Measure(\"hello\", names);\n"
    "    end;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The one-module program is the reference (§2.8.2 clause 2: the external
// instantiation "behaves identically"); the two-module program must match it.
// (100 + 5 + 5 + 0 + 5) * 100 = 11500.
BEZEL_TEST(xmod_type_qualified_property_ref_9811,
           imported_generic_body_forms_getter_like_one_module_spec_27_6) {
    const std::string one =
        std::string("module XOne;\n") + kLibDecls9811 + kMainBody9811;
    JitResult r1 = runAotChecked(one);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r1));
    BEZEL_EXPECT_FALSE(r1.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r1.ran);
    BEZEL_EXPECT_EQ(r1.exitCode, 0);
    BEZEL_EXPECT_EQ(r1.stdoutText, "11500\n");

    const std::string lib = std::string("module XLib;\n") + kLibDecls9811;
    const std::string app =
        std::string("module XApp;\nimport XLib;\n") + kMainBody9811;
    JitResult r2 = runAotModulesChecked(
        {ModuleSource{"XLib", lib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r2));
    BEZEL_EXPECT_FALSE(r2.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r2.ran);
    BEZEL_EXPECT_EQ(r2.exitCode, 0);
    BEZEL_EXPECT_EQ(r2.stdoutText, "11500\n");
}
