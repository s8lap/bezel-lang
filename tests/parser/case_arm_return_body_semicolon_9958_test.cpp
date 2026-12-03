// Regression test for issue #9958 (§19.2, v0.361) — a `return` as a
// statement-case arm body was reported at the FOLLOWING `end`, not at the arm.
//
// THE SHAPE is the issue's literal repro. The last arm's body is a `return`
// statement with no terminating `;`. §19.2: "A single statement (e.g. `=> _x
// := y;`, `=> return;`, `=> throw new ArgumentException("nope");`). Valid in
// statement-position `case` only. The statement's terminating `;` ends the
// arm body, and the arm separator `,` follows."
//
// THE DEFECT. The statement parsers report a missing `;` at the token that
// SHOULD have carried it — the token AFTER the statement. That is the right
// place for a statement in a statement list, but for an arm body it is the
// construct's `end`: MEASURED on the base (r30-c1) the diagnostic read
// `8:5: expected ';' after return statement` for a mistake at 7:12, and the
// author searched the wrong lines.
//
// AFTER THE FIX the missing `;` is reported AT THE ARM, and the message names
// the construct and the two sanctioned arm-body shapes (§19.2: "An
// expression", "A single statement", "A `do … end` block").
//
// ⚠ THE ADMISSION SURFACE IS UNCHANGED: the file is still REJECTED, with one
// diagnostic. The ordinary statement form is untouched — a `return` missing
// its `;` in a method body still reads "expected ';' after return statement"
// at the token where the `;` belongs (pinned by four lit rows carrying that
// needle).
//
// The sibling lit row `tests/lit/case_arm_return_body_semicolon_9958.bzl`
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

// The issue's literal repro (#9958), verbatim.
const char* kReturnArmBody = R"BZL(module Probe.ReturnArm;

public class Program
  private static method F(n: int): int
    case n of
      1 => Console.WriteLine("one"),
      _ => return 2
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
)BZL";

// The RESIDUAL shape of the same defect (#9958): a VALUELESS `return` as the
// arm body, with its terminating `;` missing. §19.2 lists `=> return;` as an
// ADMITTED arm body — "A single statement (e.g. `=> _x := y;`, `=> return;`,
// `=> throw new ArgumentException("nope");`). Valid in *statement-position*
// `case` only. The statement's terminating `;` ends the arm body, and the arm
// separator `,` follows." — so the return carries NO value expression and the
// ONE mistake is the missing `;`.
const char* kValueLessReturnArmBody = R"BZL(module Probe.ReturnArmValueLess;

public class Program
  public static method Main()
    case 1 of
      _ => return
    end;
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

}  // namespace

// §19.2, v0.361 — the missing `;` is reported AT THE ARM, naming the
// construct.
BEZEL_TEST(parser_case_arm_9958, return_arm_body_reports_at_the_arm) {
    auto r = runAot(kReturnArmBody);

    // REJECTED, and rejected for the RIGHT reason: the front-end saw a parse
    // error (not an infrastructure failure, which leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "expected ';' after the arm-body statement"));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. One diagnostic line for one cause (the base also drew one,
    // but at the wrong place — see the LOCATION below).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // The one diagnostic names the ARM-BODY construct and the remedy.
    BEZEL_EXPECT_TRUE(
        captured.find("expected ';' after the arm-body statement") !=
        std::string::npos);
    BEZEL_EXPECT_TRUE(
        captured.find("the other arm-body form is a `do … end` block") !=
        std::string::npos);

    // THE LOCATION — the issue's point. The diagnostic is anchored at the ARM
    // (the `return` on line 7, column 12 of the program above); the base put
    // it on the following `end` (line 8, column 5).
    BEZEL_EXPECT_TRUE(
        captured.find(":7:12: expected ';' after the arm-body statement") !=
        std::string::npos);

    // And the OLD wording — the one that named the statement but not the arm
    // — is gone. (It still stands in the ordinary statement-list context,
    // where the `;` belongs at the token that follows the statement; four lit
    // rows pin that.)
    BEZEL_EXPECT_TRUE(captured.find("expected ';' after return statement") ==
                      std::string::npos);
}

// §19.2, v0.361 — a VALUELESS `return` as the arm body (§19.2's own
// arm-body example, `=> return;`) whose terminating `;` is missing is ONE
// diagnostic AT THE ARM.
//
// The base drew TWO for that one cause: the arm body's own "expected ';'"
// AT THE `return`, plus a FALSE "expected expression" at the arm SEPARATOR —
// because the parser, not seeing the `;`, went looking for the return's value
// expression and found the arm separator instead. That second line is a
// cascade artefact of the ONE missing `;`, and it sat on the line AFTER the
// mistake (MEASURED on r30-c1: `7:5: expected expression` for a mistake at
// 6:12) — the same wrong-lines symptom the issue reports.
BEZEL_TEST(parser_case_arm_9958,
           value_less_return_arm_body_is_one_diagnostic_at_the_arm) {
    auto r = runAot(kValueLessReturnArmBody);

    // REJECTED (the arm body's `;` is missing), and rejected by the FRONT
    // END (an infrastructure failure leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "expected ';' after the arm-body statement"));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. Exactly ONE diagnostic line for the ONE cause — the missing
    // `;`. (The base drew two: the arm body's own, and the false "expected
    // expression" at the arm separator.)
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // THE LOCATION — AT THE ARM: the `return` on line 6, column 12 of the
    // program above. The base put the extra diagnostic on the arm separator
    // (line 7, column 5) — the line after the mistake.
    BEZEL_EXPECT_TRUE(
        captured.find(":6:12: expected ';' after the arm-body statement") !=
        std::string::npos);

    // The arm body's own message, naming the two shapes §19.2 admits.
    BEZEL_EXPECT_TRUE(
        captured.find("the other arm-body form is a `do … end` block") !=
        std::string::npos);

    // AND the false "expected expression" — the cascade artefact — is gone.
    BEZEL_EXPECT_TRUE(captured.find("expected expression") == std::string::npos);
}
