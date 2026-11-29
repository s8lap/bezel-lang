// Spec-derived regression test for issue #9870.
//
// SPEC §26.5 rule 2 (v0.360): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited", the outcome being "the same for every
// member access ... a property or field read or write". "The type-qualified
// references §27.6 forms over an instance property ... are formations, not
// such accesses, and are unaffected." §27.6 (v0.360): "A property reference
// produces the getter ... Whether the property also has a setter is
// irrelevant; setter references are not supported." So a WRITE through a
// type name to an instance property names no static member and is no
// formation: it is a compile error.
//
// THE DEFECT (silent acceptance): `Box.Size := 3`, `Box.Size += 1` and
// `Box.Size++` through a USER type name compiled. The assignment printed
// only the internal "#4045 store dropped" warning and `++` printed nothing;
// the binary ran and the store was lost. The built-in heads already refused
// the same writes (#9541).
//
// Every row is RED on the pre-fix compiler (the program compiled) and GREEN
// with the fix (rejected with the specific diagnostic).
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string prog(const std::string& stmt) {
    return "module M;\n"
           "class Box\n"
           "  public property Size: int;\n"
           "  public static method Bump(ref x: int)\n"
           "    x := x + 1;\n"
           "  end Bump;\n"
           "end Box;\n"
           "class G<T>\n"
           "  public property Size: int;\n"
           "end G;\n"
           "class C\n"
           "  public static method Main(): int\n" +
           stmt +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

void expectRejected(const std::string& src, const char* needle) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "26.5 rule 2"));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "setter references are not supported"));
}

}  // namespace

// §26.5 rule 2 / §27.6 (v0.360), the issue's repro: a plain assignment.
BEZEL_TEST(sema_type_name_instance_property_write_9870,
           plain_assignment_rejected_spec_26_5) {
    expectRejected(prog("    Box.Size := 3;\n"),
                   "cannot write to `Box.Size`: `Size` is an instance property");
}

// §26.5 rule 2 / §27.6 (v0.360), the issue's repro: a compound assignment.
BEZEL_TEST(sema_type_name_instance_property_write_9870,
           compound_assignment_rejected_spec_26_5) {
    expectRejected(prog("    Box.Size += 1;\n"),
                   "cannot write to `Box.Size`: `Size` is an instance property");
}

// §26.5 rule 2 / §27.6 (v0.360), the issue's repro: `++`, which compiled with
// no diagnostic at all.
BEZEL_TEST(sema_type_name_instance_property_write_9870,
           increment_rejected_spec_26_5) {
    expectRejected(prog("    Box.Size++;\n"),
                   "cannot write to `Box.Size`: `Size` is an instance property");
}

// §26.5 rule 2 / §27.6 (v0.360): the other write spellings #9811 names, a
// `ref` argument and a write through a constructed generic head (#9884).
BEZEL_TEST(sema_type_name_instance_property_write_9870,
           ref_argument_and_generic_head_rejected_spec_26_5) {
    expectRejected(prog("    Box.Bump(ref Box.Size);\n"),
                   "cannot write to `Box.Size`: `Size` is an instance property");
    expectRejected(prog("    G<int>.Size := 1;\n"),
                   "cannot write to `G.Size`: `Size` is an instance property");
}
