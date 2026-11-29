// Spec-derived regression test for issue #9916.
//
// SPEC §27.7.1 (v0.360): "A reference that captures no receiver ... equals
// every other such reference to `M`", and "property references follow the
// method-reference rule (the getter is the method)". §27.6 (v0.360): a
// type-qualified instance-property reference forms the getter. §14.1: an
// inherited member of `Box<int>` through `IntBox : Box<int>` is the same
// member `M` as `Box<int>.Size`.
//
// THE DEFECT: `IntBox.Size` compared UNEQUAL to `Box<int>.Size` because the
// getter table (`canonicalizeTypeQualifiedGetter`) keyed a generic declaring
// type on the receiver as spelled (#9885 handled only non-generic ones).
// Rows loop 200x under ASan. Different instantiations stay unequal and read
// their own values.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {
void expectRuns(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}
const char* kDecls =
    "module M;\n"
    "class Box<T>\n"
    "  public property Size: int => 7;\n"
    "end Box;\n"
    "class IntBox : Box<int>\n"
    "end IntBox;\n"
    "class StrBox : Box<string>\n"
    "end StrBox;\n"
    "class IntBox2 : IntBox\n"
    "end IntBox2;\n";
}  // namespace

// §27.7.1: derived spelling equals the generic instantiation's, hash alike,
// formed derived-first and declaring-first, and through a two-level chain.
BEZEL_TEST(codegen_type_qualified_getter_generic_base_9916,
           derived_equals_generic_instantiation_spec_27_7_1) {
    expectRuns(
        std::string(kDecls) +
        "class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var a: (IntBox) -> int := IntBox.Size;\n"
        "      var b: (IntBox) -> int := Box<int>.Size;\n"
        "      if a = b then t := t + 1; end if;\n"
        "      if a.GetHashCode() = b.GetHashCode() then t := t + 1000; end if;\n"
        "      var c: (IntBox2) -> int := Box<int>.Size;\n"
        "      var d: (IntBox2) -> int := IntBox2.Size;\n"
        "      if c = d then t := t + 1000000; end if;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "200200200\n");
}

// Control: different instantiations stay unequal, each reads its own value.
BEZEL_TEST(codegen_type_qualified_getter_generic_base_9916,
           distinct_instantiations_stay_unequal_control) {
    expectRuns(
        std::string(kDecls) +
        "class C\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var a: (IntBox) -> int := IntBox.Size;\n"
        "      var b: (StrBox) -> int := StrBox.Size;\n"
        "      var o1: Object := Box<int>.Size;\n"
        "      var o2: Object := Box<string>.Size;\n"
        "      if o1 <> o2 then t := t + 1; end if;\n"
        "      t := t + a(new IntBox()) + b(new StrBox());\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "3000\n");
}
