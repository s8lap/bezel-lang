// Spec-derived regression test for the #9811 follow-up (review
// r43-rev-c271-9811, Finding B): equality of type-qualified property
// references.
//
// SPEC §27.7.1 (v0.360): "A reference that captures no receiver (a static
// method reference, or an unbound extension reference) equals every other
// such reference to `M`", "property references follow the method-reference
// rule (the getter is the method)", and "a lambda never equals a method
// reference". A type-qualified reference over an instance property (§27.6,
// `Box.Size`, `string.Length`) captures no receiver: it is the getter
// `(Receiver) -> P` with the receiver as its parameter.
//
// THE DEFECT: each formation lowered its own getter lambda as a fresh
// identity-compared closure, so two evaluations of `Box.Size` compared
// UNEQUAL (`False`) and hashed apart, as two lambdas would.
//
// Every row below is RED on the #9811 formation commit without this
// follow-up (it printed the `False` counts) and GREEN with it. The rows loop
// 200x under the checked (ASan) oracle.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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

// §27.7.1: two evaluations of the user reference `Box.Size` (typed and
// inferred) are equal and hash alike; a reference to ANOTHER property, and a
// lambda reading the same property, are not equal to it.
BEZEL_TEST(sema_type_qualified_property_reference_equality_9811,
           user_property_references_equal_spec_27_7_1) {
    expectRuns(prog("class Box\n"
                    "  public property Size: int => 7;\n"
                    "  public property Width: int => 3;\n"
                    "end Box;\n",
                    "    var same := 0;\n"
                    "    var hashSame := 0;\n"
                    "    var differ := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var f := Box.Size;\n"
                    "      var g: (Box) -> int := Box.Size;\n"
                    "      var w: (Box) -> int := Box.Width;\n"
                    "      var l: (Box) -> int := lambda(b: Box) => b.Size;\n"
                    "      if f = g then same := same + 1; end;\n"
                    "      if f.GetHashCode() = g.GetHashCode() then\n"
                    "        hashSame := hashSame + 1;\n"
                    "      end;\n"
                    "      if f <> w and f <> l then differ := differ + 1; end;\n"
                    "    end;\n"
                    "    Console.WriteLine(same);\n"
                    "    Console.WriteLine(hashSame);\n"
                    "    Console.WriteLine(differ);\n"),
               "200\n200\n200\n");
}

// §27.7.1 over the `string` keyword (stdlib §9.6 `Length`) and a built-in
// head (stdlib §2.5 `DateTime.Year`): the reviewer's probe p37,
// `string.Length = string.Length`.
BEZEL_TEST(sema_type_qualified_property_reference_equality_9811,
           builtin_property_references_equal_spec_27_7_1) {
    expectRuns(prog("",
                    "    var same := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      if string.Length = string.Length then\n"
                    "        same := same + 1;\n"
                    "      end;\n"
                    "      var y1 := DateTime.Year;\n"
                    "      var y2: (DateTime) -> int := DateTime.Year;\n"
                    "      if y1 = y2 then same := same + 1; end;\n"
                    "    end;\n"
                    "    Console.WriteLine(same);\n"),
               "400\n");
}
