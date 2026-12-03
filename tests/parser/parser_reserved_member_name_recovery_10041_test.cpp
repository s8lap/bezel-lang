// Regression test for issue #10041 (§1.4, Appendix A.4 / B.1, v0.361) —
// #10025's skip-to-';' recovery after a reserved word in a member-name slot
// swallowed the NEXT member's own diagnostic, and still cascaded at
// end-of-body when the failing member had no ';' of its own.
//
// THE SHAPE is the issue's literal repro. A reserved word stands where a
// member's NAME would (A.4 `FieldDecl ::= Visibility … Identifier ":" Type
// …` admits only an Identifier in the name slot), and the member is missing
// its ':' — so #10025's recovery reported ONE diagnostic AT the word and
// skipped the rest of the declaration to its ';'.
//
// THE DEFECT (two halves, both from the same recovery).
//
//   F1. The skip-to-';' recovery stops at the NEXT ';'. A member without a
//       ';' of its own therefore has no ';' to stop at, so the skip ran on
//       into the member that FOLLOWED it and consumed that member whole —
//       including the diagnostic that member owed. The program
//
//           public class C
//             public out int
//             public x: ;
//           end C;
//
//       drew only the reserved-word diagnostic; the `x: ;` member's "expected
//       type name" was swallowed with it.
//
//   F2. At end-of-body the skip stops at the body's `end`, but the member
//       loop's own recovery then stepped over that `end` — so the body's
//       closing keyword was eaten and the cascade ran on through the end
//       label to end of file:
//
//           public class C
//             public out := 1
//           end C;
//
//       drew the reserved-word diagnostic plus THREE cascade diagnostics
//       ("expected member visibility …" twice, then "expected 'end'"). The
//       "one diagnostic" guarantee of #10025 held only when the ';' was
//       present.
//
// AFTER THE FIX the recovery stops at the NEXT member's start (a visibility
// / member-kind / modifier keyword) or at the body's `end`, whichever comes
// first, and the member loop keeps that boundary instead of stepping over
// it. So the next member's own diagnostic is reported (F1) and the
// end-of-body cascade is gone (F2).
//
// ⚠ THE VERDICT IS UNCHANGED: both programs are still REJECTED, for the same
// reason (the reserved word). These rows pin the CASCADE, not the verdict.
//
// The sibling lit rows `tests/lit/parser_reserved_member_name_next_member_
// 10041.bzl` and `tests/lit/parser_reserved_member_name_end_of_body_10041.bzl`
// pin the same property over the compiler's own output, with the exact
// positions; these rows pin it over the AOT oracle's captured compile
// output.

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The issue's literal repro, F1 (verbatim): the failing member has no ';' of
// its own, and the member that follows it owes a diagnostic of its own.
const char* kNextMemberDiagnostic = R"BZL(module M;
public class C
  public out int
  public x: ;
end C;
)BZL";

// The issue's literal repro, F2 (verbatim): the failing member is the last
// one, and the body closes with `end` right after it.
const char* kEndOfBodyNoCascade = R"BZL(module M;
public class C
  public out := 1
end C;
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

// The reserved-word diagnostic itself — the ONE report the failing member
// owes (issue #10025 / #9983).
constexpr std::string_view kReservedWordDiagnostic =
    "`out` is a reserved word and cannot be a field name";

// The cascade texts — the follow-ons the issue enumerates. Each is absent
// after the fix; on the base they were what made one cause into four.
constexpr std::string_view kCascadeTexts[] = {
    "expected member visibility",
    "expected 'end'",
};

}  // namespace

// §1.4 / Appendix A.4, v0.361 — the next member's OWN diagnostic is reported.
BEZEL_TEST(parser_reserved_member_name_recovery_10041,
           next_member_after_a_reserved_word_keeps_its_own_diagnostic) {
    auto r = runAot(kNextMemberDiagnostic);

    // REJECTED, and rejected for the RIGHT reason: the front-end saw a parse
    // error (not an infrastructure failure, which leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kReservedWordDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. TWO diagnostic lines: the reserved word at 3:10, and the
    // `x: ;` member's own "expected type name" at 4:13 — the diagnostic the
    // base reported and the skip-to-';' recovery swallowed. MEASURED on the
    // base: ONE line (the reserved word alone).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{2});

    // The reserved word is still reported, at its own token.
    BEZEL_EXPECT_TRUE(captured.find(kReservedWordDiagnostic) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(":3:10:") != std::string::npos);

    // And the next member's own diagnostic is there too.
    BEZEL_EXPECT_TRUE(captured.find("expected type name") != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(":4:13:") != std::string::npos);
}

// §1.4 / Appendix A.4, v0.361 — end-of-body draws ONE diagnostic, no cascade.
BEZEL_TEST(parser_reserved_member_name_recovery_10041,
           end_of_body_after_a_reserved_word_draws_one_diagnostic) {
    auto r = runAot(kEndOfBodyNoCascade);

    // REJECTED, and rejected for the RIGHT reason.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kReservedWordDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. ONE diagnostic line — the reserved word at 3:10. MEASURED on
    // the base: FOUR lines (the reserved word, "expected member visibility …"
    // twice, then "expected 'end'").
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // The reserved word is still reported, at its own token.
    BEZEL_EXPECT_TRUE(captured.find(kReservedWordDiagnostic) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(":3:10:") != std::string::npos);

    // And the cascade is gone.
    for (std::string_view cascade : kCascadeTexts) {
        BEZEL_EXPECT_TRUE(captured.find(cascade) == std::string::npos);
    }
}
