// Spec-derived regression test for issue #9884.
//
// SPEC §27.6 (v0.360): "A property reference produces the getter; its type is
// `(Receiver) -> PropertyType` for instance properties". §26.5 rule 2
// (v0.360): "The type-qualified references §27.6 forms over an instance
// property or an extension method (`string.Length`,
// `IEnumerable<int>.Count`) are formations, not such accesses, and are
// unaffected." A constructed generic head (`Box<int>`) names a type to
// receive, so the formation applies to it with the spelled instantiation as
// the receiver.
//
// THE DEFECT: #9811 formed `Box.Size` but not `Box<int>.Size`. The
// constructed head's IdentifierExpr is typed as the instantiated Named
// TypeRef, so resolveMemberAccess reached the property through the
// typed-target path with `receiverIsTypeName` unset, and the reference stayed
// typed as the property's VALUE: `var f: (Box<int>) -> int := Box<int>.Size;`
// was refused (§5.1) and `g(b)` over `var g := Box<int>.Item;` was refused as
// "cannot call a value of type `int` (§27.7)".
//
// Every row is RED on the pre-fix compiler and GREEN with the fix. The rows
// loop 200x under the checked (ASan) oracle, so a getter closure or a string
// result that leaks or is over-released shows up.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kBox =
    "class Box<T>\n"
    "  public property Item: T;\n"
    "  public property Size: int => 7;\n"
    "  public constructor(x: T)\n"
    "    Item := x;\n"
    "  end constructor;\n"
    "end Box;\n";

std::string prog(const std::string& decls, const std::string& body) {
    return "module M;\n" + decls +
           "class C\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

void expectRuns(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// §27.6 (v0.360), the issue's repro: `Box<int>.Size` at a typed target and
// `Box<int>.Item` (declared `T`, so the getter is `(Box<int>) -> int`) in a
// target-less `var`. 200 x (7 + 4) = 2200.
BEZEL_TEST(sema_type_qualified_property_reference_generic_head_9884,
           constructed_head_int_typed_and_inferred_spec_27_6) {
    expectRuns(prog(kBox,
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var f: (Box<int>) -> int := Box<int>.Size;\n"
                    "      var g := Box<int>.Item;\n"
                    "      var b := new Box<int>(4);\n"
                    "      t := t + f(b) + g(b);\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "2200\n");
}

// §27.6 (v0.360): a heap type argument. `Box<string>.Item` forms
// `(Box<string>) -> string`, so the getter's result is a string the caller
// reads; a generic record's positional field (§9.1: "Public read-only
// properties, one per positional field") forms through `Pair<int, string>`.
// Per iteration: "ab" + i is 3, 4 or 5 characters (30 + 360 + 500 = 890 over
// the loop), read through f and g (1780), plus 3 + 3 from the pair (1200).
BEZEL_TEST(sema_type_qualified_property_reference_generic_head_9884,
           constructed_head_string_and_record_field_spec_27_6) {
    expectRuns(prog(std::string(kBox) +
                        "record Pair<A, B>(First: A, Second: B);\n",
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var f: (Box<string>) -> string := Box<string>.Item;\n"
                    "      var g := Box<string>.Item;\n"
                    "      var h := Pair<int, string>.Second;\n"
                    "      var k: (Pair<int, string>) -> int := "
                    "Pair<int, string>.First;\n"
                    "      var b := new Box<string>(\"ab\" + i.ToString());\n"
                    "      var p := new Pair<int, string>(3, \"xyz\");\n"
                    "      t := t + f(b).Length + g(b).Length + h(p).Length + "
                    "k(p);\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "2980\n");
}
