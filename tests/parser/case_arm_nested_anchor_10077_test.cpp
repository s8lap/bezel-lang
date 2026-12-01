// Regression test for issue #10077 (§19.2, v0.361) — a statement-case arm
// body that CONTAINS a nested `case`/`catch` arm LOST the arm anchor, so the
// arm body's own missing `;` was reported at the construct's `end`, not AT THE
// ARM.
//
// THE SHAPE is the issue's literal repro. The outer arm's body is an `if`
// statement whose terminating `;` is missing, and that statement CONTAINS a
// nested `case` with its own statement-bodied arm.
//
// THE DEFECT. #9958 gave the arm body an ANCHOR: §19.2 says "A single
// statement (e.g. `=> _x := y;`, `=> return;`, `=> throw new
// ArgumentException("nope");`). Valid in *statement-position* `case` only.
// The statement's terminating `;` ends the arm body, and the arm separator `,`
// follows", so the missing `;` is a mistake AT THE ARM. The arm parser sets
// that anchor before parsing the arm body's statement — and the NESTED arm
// parse inside that statement sets the anchor for ITSELF, taking the outer
// arm's anchor with it. The outer arm body's own missing `;` then fell back to
// the ORDINARY location — the token after the statement, i.e. the construct's
// `end`.
//
// MEASURED on the base (r30-c1): the issue's literal repro drew
//     10:12: expected ';' after 'end' of case statement
//     11:5: expected ';' after 'end' of 'if'
// for a mistake at 6:12 — the same mistake in the UN-NESTED shape is
// reported AT THE ARM, so the two shapes of one mistake were reported at two
// different places (the wrong-lines symptom #9958 is about).
//
// AFTER THE FIX the outer arm body's missing `;` is reported AT THE ARM
// (6:12), and a NESTED arm's own missing `;` is still reported AT THE NESTED
// ARM — the inner arm keeps its own anchor.
//
// ⚠ THE ADMISSION SURFACE IS UNCHANGED: every program below is still
// REJECTED, with the same diagnostics but for the arm anchor's location. The
// well-formed nested arms are still ADMITTED (they are corpus candidates, not
// rows — see the handback).
//
// The sibling lit row `tests/lit/case_arm_nested_anchor_10077.bzl` pins the
// same property over the compiler's own output; this row pins it over the AOT
// oracle's captured compile output.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// ── The programs ────────────────────────────────────────────────────────────

// The issue's literal repro (#10077), verbatim.
const char* kIssueRepro = R"BZL(module Probe.NestedArm;

public class Program
  private static method F(n: int): int
    case n of
      _ => if n > 0 then
             case n of
               _ => return 1;
             end
           end if
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
)BZL";

// The NESTED CATCH arm variant: the outer arm's body is a `try` statement
// (whose terminating `;` is missing) and the `try` holds a catch arm whose
// body is a statement. The catch arm sets the arm anchor for ITSELF, so it
// takes the outer case arm's anchor with it — the same defect, reached
// through the catch-arm path (§31.2.2: "A catch arm's body uses the same
// shape as a `case` arm body").
const char* kNestedCatchArm = R"BZL(module Probe.NestedCatchArm;

public class Program
  private static method F(n: int): int
    case n of
      _ => try
             return 1;
           catch ArgumentException
             => return 2;
           end try
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
)BZL";

// TWO levels of nesting: the outer arm's body is an `if` (missing its `;`)
// holding a nested `case`, whose own arm's body is ANOTHER `if` (well-formed)
// holding a further nested `case`. The outer arm's anchor must survive BOTH
// nested arm parses.
const char* kTwoLevelNesting = R"BZL(module Probe.TwoLevel;

public class Program
  private static method F(n: int): int
    case n of
      _ => if n > 0 then
             case n of
               _ => if n > 1 then
                      return 1;
                    end if;
             end;
           end if
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
)BZL";

// The NESTED arm's OWN body misses the `;` — and so does the outer arm's.
// Each mistake must be reported AT ITS OWN ARM: the inner one at 8:21, the
// outer one at 6:12. (The base already anchored the INNER arm correctly — the
// defect is that the OUTER arm's anchor did not survive the nested arm's
// parse.)
const char* kNestedArmOwnMissing = R"BZL(module Probe.NestedArmInner;

public class Program
  private static method F(n: int): int
    case n of
      _ => if n > 0 then
             case n of
               _ => return 1
             end;
           end if
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
)BZL";

// The arm-body diagnostic's exact text (#9958's message, which names the
// construct and the two other arm-body shapes §19.2 admits).
constexpr std::string_view kArmBodyText =
    "expected ';' after the arm-body statement — an arm body that is a "
    "statement ends with the statement's `;` (`=> return 2;`); the other "
    "arm-body form is a `do … end` block (§19.2, A.7 ArmBody)";

// ── The oracle helpers ──────────────────────────────────────────────────────

// The compiler prints one diagnostic per line as "<path>:<line>:<col>:
// <text>". The path is the harness's temp file, so a row pins the LOCATION
// and the TEXT — the part after the last "<digits>:<digits>: " prefix on the
// line.
std::string locationAndText(const std::string& line) {
    std::size_t start = 0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if (line[i] != ':' || line[i + 1] < '0' || line[i + 1] > '9') continue;
        std::size_t j = i + 1;
        while (j < line.size() && line[j] >= '0' && line[j] <= '9') ++j;
        if (j >= line.size() || line[j] != ':') continue;
        ++j;
        std::size_t k = j;
        while (k < line.size() && line[k] >= '0' && line[k] <= '9') ++k;
        if (k >= line.size() || line[k] != ':') continue;
        if (k + 1 >= line.size() || line[k + 1] != ' ') continue;
        start = i + 1;  // the LAST match wins
    }
    return line.substr(start);
}

// The captured compiler output, one entry per diagnostic line, each reduced
// to "<line>:<col>: <text>".
std::vector<std::string> diagnosticLines(const std::string& captured) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < captured.size()) {
        const std::size_t nl = captured.find('\n', pos);
        const std::string line = captured.substr(
            pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty()) out.push_back(locationAndText(line));
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return out;
}

// The FULL diagnostic list — count, location and text, in order.
void expectDiagnostics(const JitResult& r,
                       const std::vector<std::string>& expected) {
    // REJECTED, and rejected for the RIGHT reason: the front end saw a parse
    // error (an infrastructure failure leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    const std::vector<std::string> lines = diagnosticLines(captured);
    // THE COUNT — one diagnostic per cause, no cascade.
    BEZEL_EXPECT_EQ(lines.size(), expected.size());
    // THE LIST — each line's location and text, in the compiler's order.
    for (std::size_t i = 0; i < expected.size() && i < lines.size(); ++i) {
        BEZEL_EXPECT_TRUE(lines[i] == expected[i]);
    }
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = r.diagnostics.diagnostics().empty()
                                 ? std::string{}
                                 : r.diagnostics.diagnostics().front().message;
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// §19.2, v0.361 — the issue's literal repro. The outer arm body's missing
// `;` is reported AT THE ARM (6:12); the nested `case` statement's OWN
// missing `;` is still reported at the token that should have carried it
// (10:12) — a nested statement's own missing `;` is not the arm body's.
BEZEL_TEST(parser_case_arm_10077, nested_case_in_arm_body_reports_at_the_arm) {
    auto r = runAot(kIssueRepro);

    expectDiagnostics(r, {
        "10:12: expected ';' after 'end' of case statement",
        std::string("6:12: ") + std::string(kArmBodyText),
    });
}

// §19.2 / §31.2.2, v0.361 — the nested CATCH arm variant: the catch arm
// takes the outer case arm's anchor with it on the base, so the `try`
// statement's missing `;` was reported at the construct's `end` (11:5).
BEZEL_TEST(parser_case_arm_10077, nested_catch_arm_reports_at_the_arm) {
    auto r = runAot(kNestedCatchArm);

    expectDiagnostics(r, {
        std::string("6:12: ") + std::string(kArmBodyText),
    });
}

// §19.2, v0.361 — TWO levels of nesting: the outer arm's anchor must
// survive BOTH nested arm parses.
BEZEL_TEST(parser_case_arm_10077, two_level_nesting_reports_at_the_arm) {
    auto r = runAot(kTwoLevelNesting);

    expectDiagnostics(r, {
        std::string("6:12: ") + std::string(kArmBodyText),
    });
}

// §19.2, v0.361 — a NESTED arm whose OWN body misses the `;`: the inner
// mistake is reported AT THE INNER ARM (8:21) and the outer mistake AT THE
// OUTER ARM (6:12). One mistake, one arm, one diagnostic.
BEZEL_TEST(parser_case_arm_10077, nested_arm_own_missing_semicolon_at_the_inner_arm) {
    auto r = runAot(kNestedArmOwnMissing);

    expectDiagnostics(r, {
        std::string("8:21: ") + std::string(kArmBodyText),
        std::string("6:12: ") + std::string(kArmBodyText),
    });
}

// §19.2, v0.361 — the BOUNDARY CONTROL: the same shape parsed 200 times, so
// a sanitizer-visible leak on the arm-anchor path would show up, and the
// anchor must hold on EVERY iteration (a wrong fix that restores only the
// location, or only the depth, breaks the anchor and fails this row).
//
// The leak half is the neighbouring rows' shape (a LeakSanitizer SUMMARY in
// the captured output is a leak); the load-bearing half is the anchor, which
// is what makes this row RED on the base.
BEZEL_TEST(parser_case_arm_10077, arm_anchor_holds_over_200_iterations) {
    for (int i = 0; i < 200; ++i) {
        auto r = runAot(kIssueRepro);
        expectDiagnostics(r, {
            "10:12: expected ';' after 'end' of case statement",
            std::string("6:12: ") + std::string(kArmBodyText),
        });
        assertNoLeak(r);
        // Stop at the first failure — the row has already failed, and 200
        // copies of the same message help nobody.
        if (bezel::test::currentTestFailed()) break;
    }
}
