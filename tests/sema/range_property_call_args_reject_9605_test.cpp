// Regression tests for issue #9605 — a call that SUPPLIES AN ARGUMENT to a
// built-in `Range<T>` property was not refused by spec §26.5 rule 1.
//
// stdlib §9.8 (v0.360) declares SIX arity-0 properties on `Range<T>`:
//
//   public readonly property Start: T?;
//   public readonly property End: T?;
//   public readonly property Step: long;
//   public readonly property IsEndInclusive: bool;
//   public pure readonly property IsOpenEnded: bool;
//   public pure readonly property IsEmpty: bool;
//
// §26.5 rule 1 (v0.360) commits the lookup to the instance member the
// receiver's declared type declares, and §22.6 makes the committed lookup's
// failure a compile error: a call with an argument has no candidate.  The
// house wording for it is "The instance member takes no arguments, but this
// call supplies N" (#7597's family).
//
// MEASURED on the base (r30-c1): `r.Start(5)` / `r.End(5)` COMPILED and RAN,
// printing `null` behind two `internal:` warnings; `r.Step(5)`,
// `r.IsEndInclusive(5)`, `r.IsOpenEnded(5)`, `r.IsEmpty(5)` drew codegen's
// misleading #2457 backstop ("produced no value ... a misspelling").
//
// Spec: stdlib §9.8, language spec §26.5 rule 1, §22.6.  Revision v0.360.
// Model: none -- the spec decides the case.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

std::string prog(const std::string& stmt) {
    return "module P; import System;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var r := 1..10 step 2;\n"
           "    " + stmt + "\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

bool rejectedWithArityArm(const std::string& member) {
    auto r = runAot(prog("Console.WriteLine($\"{r." + member + "(5)}\");"));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("produced no value") != std::string::npos) continue;
        if (d.message.find("`" + member + "` on `Range` is an instance member") !=
                std::string::npos &&
            d.message.find("The instance member takes no arguments, but this "
                           "call supplies 1") != std::string::npos)
            return true;
    }
    return false;
}

}  // namespace

BEZEL_TEST(range_property_call_args_reject_9605, start_with_argument_rejected) {
    BEZEL_EXPECT_TRUE(rejectedWithArityArm("Start"));
}
BEZEL_TEST(range_property_call_args_reject_9605, end_with_argument_rejected) {
    BEZEL_EXPECT_TRUE(rejectedWithArityArm("End"));
}
BEZEL_TEST(range_property_call_args_reject_9605, step_with_argument_rejected) {
    BEZEL_EXPECT_TRUE(rejectedWithArityArm("Step"));
}
BEZEL_TEST(range_property_call_args_reject_9605,
           is_end_inclusive_with_argument_rejected) {
    BEZEL_EXPECT_TRUE(rejectedWithArityArm("IsEndInclusive"));
}
BEZEL_TEST(range_property_call_args_reject_9605,
           is_open_ended_with_argument_rejected) {
    BEZEL_EXPECT_TRUE(rejectedWithArityArm("IsOpenEnded"));
}
BEZEL_TEST(range_property_call_args_reject_9605,
           is_empty_with_argument_rejected) {
    BEZEL_EXPECT_TRUE(rejectedWithArityArm("IsEmpty"));
}
