// Regression test for issue #9953 (§19.2 / §19.7, v0.361) — a nested
// STATEMENT-position `case` in a case-statement arm body drew ONE cause and
// 47 diagnostics.
//
// THE SHAPE is the issue's literal repro. The outer construct is the
// statement-position case (A.6 `CaseStmt ::= "case" Expression "of" CaseArm
// ("," CaseArm)* ","? "end" "case"? ";"`); the first arm's body is another
// `case`, which reaches the retired pre-v0.208 `end`-closed expression
// spelling.
//
// THE DEFECT. The retired spelling is rejected with ONE targeted diagnostic
// and the old form is then parsed FOR RECOVERY. The recovery read the arms
// with the EXPRESSION-position arm parser, whose arm body is an expression
// only (§19.2: "in expression position it is a parenthesized, self-delimited
// atom — `(case … of …)`, expression-bodied arms only"). The nested construct
// is the STATEMENT-position case, whose arms carry statement bodies — a
// `do … end` block (§19.2 / A.7 `ArmBody`) — so the recovery stopped at the
// FIRST arm, lost the construct's extent, and every token after it was
// re-read as the enclosing construct's body: 47 diagnostic lines for one
// cause (MEASURED on the base; the ergonomics-study program t34-statemachine
// v2 drew 215).
//
// AFTER THE FIX the retired spelling's recovery reads the arms with the
// STATEMENT-position arm parser, which admits every arm body A.7 lists, so
// the nested construct is consumed whole and the parser resumes at the
// matching `end case` instead of at end of file.
//
// ⚠ THE VERDICT IS UNCHANGED: the file is still REJECTED, with the same one
// diagnostic at the same place. This row pins the CASCADE, not the verdict.
//
// The sibling lit row `tests/lit/case_arm_nested_case_cascade_9953.bzl`
// pins the same property over the compiler's own output; this row pins it
// over the AOT oracle's captured compile output.

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The issue's literal repro (#9953), verbatim.
const char* kNestedCaseInArmBody = R"BZL(module Probe.NestedCase;

choice Ev
  A, B;
end Ev;

public class Program
  private static method F(x: Ev, y: Ev): int
    case x of
      A => case y of
          A => do return 1; end,
          B => do return 2; end
        end case,
      B => do return 3; end
    end case;
  end F;

  public static method Main()
    Console.WriteLine($"{F(Ev.A, Ev.B)}");
  end Main;
end Program;
)BZL";

// The AOT harness reports a compile REJECT as ONE Error diagnostic carrying
// the captured compiler output (aot_support.hpp: "on a compile/link reject …
// one Error diagnostic carrying the driver stderr"). So the COUNT of
// diagnostics is the count of diagnostic LINES in that captured output — the
// compiler prints one line per diagnostic and nothing else.
std::size_t diagnosticLineCount(const std::string& captured) {
    std::size_t lines = 0;
    std::size_t pos = 0;
    while (pos < captured.size()) {
        const std::size_t nl = captured.find('\n', pos);
        const std::string line = captured.substr(
            pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty()) ++lines;
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}

// The cascade's own texts — the follow-ons the issue enumerates. Each is
// absent after the fix; on the base they are what made one cause into 47.
constexpr std::string_view kCascadeTexts[] = {
    "expected top-level declaration",
    "expected member visibility",
    "end label 'do' does not match the construct keyword",
    "expected 'end' to close case statement",
};

}  // namespace

// §19.2 / §19.7, v0.361 — one cause, ONE diagnostic, at the nested `case`.
BEZEL_TEST(parser_case_arm_9953, nested_case_in_arm_body_draws_one_diagnostic) {
    auto r = runAot(kNestedCaseInArmBody);

    // REJECTED, and rejected for the RIGHT reason: the front-end saw a parse
    // error (not an infrastructure failure, which leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "is the retired pre-v0.208 spelling"));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. One diagnostic line for one cause. MEASURED on the base:
    // 47 (the retired-spelling diagnostic, then "expected expression", the
    // `do` end-label mismatch, "expected member visibility …" and about
    // thirty "expected top-level declaration …" lines to end of file).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // The one diagnostic is the targeted retired-spelling one, at the nested
    // `case` (the issue's 10:12).
    BEZEL_EXPECT_TRUE(captured.find("an expression-position `case") !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find("is the retired pre-v0.208 spelling") !=
                      std::string::npos);

    // And the cascade is gone.
    for (std::string_view cascade : kCascadeTexts) {
        BEZEL_EXPECT_TRUE(captured.find(cascade) == std::string::npos);
    }
}
