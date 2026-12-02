// Regression test for issue #10101 (§1.4, Appendix A.4, v0.361) — the
// reserved-word recovery's resync scan runs to END OF FILE when the failed
// member's tail leaves a bracket group or a `do` block unclosed, so it
// swallows every later member, the class body's `end` and the declarations
// that follow it.
//
// THE SHAPE is the issue's literal repro. A reserved word stands where a
// member's NAME would (A.4 `FieldDecl ::= Visibility … Identifier ":" Type
// …` admits only an Identifier in the name slot), so #10025's recovery
// reports ONE diagnostic AT the word and skips the rest of the
// declaration — the member's type and initializer.
//
// THE DEFECT (in #10041's fix-forward, commits cb52c82e6 + c04a0615e). The
// recovery has to stop at the NEXT member's start, and it recognises one
// only at bracket depth 0 AND block depth 0 — the depth of the FAILED
// member's own tail. A tail that leaves a bracket group ('(' / '[' / '{')
// or a `do` block OPEN never brings the counters back to 0, so the scan ran
// on to EOF: the members that followed were swallowed with it, the class
// body's `end` was eaten, and the cascade ended with a spurious "expected
// 'end'" at EOF.
//
// AFTER THE FIX a Visibility keyword (public / private / internal /
// protected) is a RESERVED word and opens a member, and NO member can be
// declared inside a field's type or initializer — so it is the next
// member's start at ANY depth, and the scan's depth counters are reset
// there. Every later member is parsed and its own diagnostic is reported,
// and the class body's `end` is no longer eaten.
//
// ⚠ THE VERDICT IS UNCHANGED: every program is still REJECTED, for the same
// reason (the reserved word). These rows pin the CASCADE, not the verdict.
//
// The sibling lit row `tests/lit/parser_reserved_member_name_cascade_10041.bzl`
// pins the same property over the compiler's own output for #10041's own
// shapes; these rows pin the issue's three shapes over the AOT oracle's
// captured compile output, with the exact count and the exact position of
// every diagnostic.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// ── The issue's three shapes ──────────────────────────────────────────────
//
// Each program is the issue's literal repro: a class whose first member's
// NAME slot holds the reserved word `out`, whose TAIL leaves a bracket
// group or a `do` block unclosed, and whose later members owe a
// diagnostic of their own.
//
// The tail is `(1 +` (an unclosed bracket group), `foo(1,` (a call whose
// ')' is missing) and `lambda() => do` (a `do` block with no `end`).
//
// The diagnostics the fix restores — MEASURED on the base (r30-c1, with
// #10041's fix-forward): 2, 2 and 3 diagnostic lines, the last of them the
// spurious "expected 'end'" at EOF (11:1), and the real "expected
// expression" of the `z` member (4:20) missing from all three.
//
// MEASURED with the fix: 3 diagnostic lines each — the reserved word
// (3:10), the `z` member's "expected expression" (4:20) and the `q`
// member's "expected expression" (9:20).
constexpr std::string_view kUnclosedBracketGroup = R"BZL(module M;
public class C
  public out := (1 +;
  public z: int := ;
end C;

public class D
  public w: int;
  public q: int := ;
end D;
)BZL";

constexpr std::string_view kUnclosedCall = R"BZL(module M;
public class C
  public out := foo(1,
  public z: int := ;
end C;

public class D
  public w: int;
  public q: int := ;
end D;
)BZL";

constexpr std::string_view kUnterminatedDoBlock = R"BZL(module M;
public class C
  public out := lambda() => do
  public z: int := ;
end C;

public class D
  public w: int;
  public q: int := ;
end D;
)BZL";

// The reserved-word diagnostic itself — the ONE report the failing member
// owes (issue #10025 / #9983).
constexpr std::string_view kReservedWordDiagnostic =
    "`out` is a reserved word and cannot be a field name";

// The recovery's resync point: the next member's own diagnostic.
constexpr std::string_view kExpectedExpression = "expected expression";

// The cascade the fix removes: the class body's `end` was eaten, so the
// member loop ran to EOF and reported a missing `end` there.
constexpr std::string_view kEndOfFileCascade = "expected 'end'";

// The diagnostics the three shapes must draw, in order: the reserved word
// at 3:10, then the two members that follow the failed one — the `z`
// member of class C at 4:20 and the `q` member of class D at 9:20.
constexpr const char* kExpectedPositions[] = {"3:10", "4:20", "9:20"};

// One diagnostic of the captured compiler output.
struct Diagnostic {
    std::string position;  // "<line>:<col>"
    std::string message;   // the text after the position
};

// The AOT harness reports a compile REJECT as ONE Error diagnostic carrying
// the captured compiler output (aot_support.hpp: "on a compile/link reject …
// one Error diagnostic carrying the driver stderr"). The compiler prints one
// line per diagnostic, each of them "<file>:<line>:<col>: <message>".
std::vector<Diagnostic> parseDiagnostics(const std::string& captured) {
    std::vector<Diagnostic> out;
    std::size_t pos = 0;
    while (pos < captured.size()) {
        const std::size_t nl = captured.find('\n', pos);
        const std::string line = captured.substr(
            pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = (nl == std::string::npos) ? captured.size() : nl + 1;
        if (line.empty()) continue;
        // The position field ends at the ": " that separates it from the
        // message; the file part may itself contain ':' characters.
        const std::size_t sep = line.find(": ");
        if (sep == std::string::npos) {
            out.push_back(Diagnostic{std::string(), line});
            continue;
        }
        const std::string head = line.substr(0, sep);
        // "<file>:<line>:<col>" — the LAST two colon-separated fields are
        // the position.
        const std::size_t colColon = head.rfind(':');
        const std::size_t lineColon =
            (colColon == std::string::npos || colColon == 0)
                ? std::string::npos
                : head.rfind(':', colColon - 1);
        if (lineColon == std::string::npos) {
            out.push_back(Diagnostic{std::string(), line.substr(sep + 2)});
            continue;
        }
        out.push_back(Diagnostic{head.substr(lineColon + 1),
                                 line.substr(sep + 2)});
    }
    return out;
}

// The number of times the first shape is compiled: the recovery runs in the
// forked compiler, so a loop is what turns a one-shot run into a
// determinism and no-crash check (the lane contract's "one-shot" rule).
constexpr int kIterations = 200;

}  // namespace

// §1.4 / Appendix A.4, v0.361 — an unclosed bracket group in the failed
// member's tail: the members that follow keep their own diagnostics, and
// the class body's `end` is not eaten.
BEZEL_TEST(parser_reserved_member_name_unclosed_tail_10101,
           an_unclosed_bracket_group_in_the_tail_keeps_the_later_members) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kUnclosedBracketGroup);

        // REJECTED, and rejected for the RIGHT reason: a front-end parse
        // error (not an infrastructure failure, which leaves hasErrors()
        // false).
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        // The program never ran: nothing on stdout, and the exit code is
        // the harness's default — a CRASH would report -1 here.
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        if (r.diagnostics.diagnostics().empty()) return;

        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);

        // THE COUNT: THREE diagnostics — the reserved word and the two
        // members that follow the failed one. MEASURED on the base: TWO
        // (the reserved word, then the spurious "expected 'end'" at EOF).
        BEZEL_EXPECT_EQ(diags.size(), std::size_t{3});
        if (diags.size() != 3) return;

        // THE POSITIONS: the reserved word at 3:10, the `z` member at
        // 4:20 and the `q` member at 9:20.
        for (std::size_t k = 0; k < 3; ++k) {
            BEZEL_EXPECT_EQ(diags[k].position,
                            std::string(kExpectedPositions[k]));
        }
        BEZEL_EXPECT_TRUE(diags[0].message.find(kReservedWordDiagnostic) !=
                          std::string::npos);
        BEZEL_EXPECT_TRUE(diags[1].message.find(kExpectedExpression) !=
                          std::string::npos);
        BEZEL_EXPECT_TRUE(diags[2].message.find(kExpectedExpression) !=
                          std::string::npos);

        // And the cascade is gone: no "expected 'end'" at EOF.
        for (const Diagnostic& d : diags) {
            BEZEL_EXPECT_TRUE(d.message.find(kEndOfFileCascade) ==
                              std::string::npos);
        }
    }
}

// §1.4 / Appendix A.4, v0.361 — a call whose ')' is missing in the failed
// member's tail: the members that follow keep their own diagnostics.
BEZEL_TEST(parser_reserved_member_name_unclosed_tail_10101,
           an_unclosed_call_in_the_tail_keeps_the_later_members) {
    auto r = runAot(kUnclosedCall);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    if (r.diagnostics.diagnostics().empty()) return;

    const std::vector<Diagnostic> diags =
        parseDiagnostics(r.diagnostics.diagnostics().front().message);

    // MEASURED on the base: TWO (the reserved word and the spurious
    // "expected 'end'" at EOF).
    BEZEL_EXPECT_EQ(diags.size(), std::size_t{3});
    if (diags.size() != 3) return;
    for (std::size_t k = 0; k < 3; ++k) {
        BEZEL_EXPECT_EQ(diags[k].position,
                        std::string(kExpectedPositions[k]));
    }
    BEZEL_EXPECT_TRUE(diags[0].message.find(kReservedWordDiagnostic) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diags[1].message.find(kExpectedExpression) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diags[2].message.find(kExpectedExpression) !=
                      std::string::npos);
    for (const Diagnostic& d : diags) {
        BEZEL_EXPECT_TRUE(d.message.find(kEndOfFileCascade) ==
                          std::string::npos);
    }
}

// §1.4 / Appendix A.4, v0.361 — a `do` block with no `end` in the failed
// member's tail: the members that follow keep their own diagnostics.
BEZEL_TEST(parser_reserved_member_name_unclosed_tail_10101,
           an_unterminated_do_block_in_the_tail_keeps_the_later_members) {
    auto r = runAot(kUnterminatedDoBlock);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    if (r.diagnostics.diagnostics().empty()) return;

    const std::vector<Diagnostic> diags =
        parseDiagnostics(r.diagnostics.diagnostics().front().message);

    // MEASURED on the base: THREE (the reserved word, the `q` member's
    // "expected expression", and the spurious "expected 'end'" at EOF).
    BEZEL_EXPECT_EQ(diags.size(), std::size_t{3});
    if (diags.size() != 3) return;
    for (std::size_t k = 0; k < 3; ++k) {
        BEZEL_EXPECT_EQ(diags[k].position,
                        std::string(kExpectedPositions[k]));
    }
    BEZEL_EXPECT_TRUE(diags[0].message.find(kReservedWordDiagnostic) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diags[1].message.find(kExpectedExpression) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diags[2].message.find(kExpectedExpression) !=
                      std::string::npos);
    for (const Diagnostic& d : diags) {
        BEZEL_EXPECT_TRUE(d.message.find(kEndOfFileCascade) ==
                          std::string::npos);
    }
}
