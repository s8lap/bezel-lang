// fix #9954 — an unsupported `"""` string literal must draw ONE diagnostic,
// at the real location, naming the construct — and no cascade.
//
// §18.4 / §18.6 / §18.5 (v0.361): Bezel's string forms are `"…"` (§18.4),
// `@"…"` (§18.6), `$"…"` (§18.5) and `$@"…"` (§18.7) — there is NO
// triple-quoted form, and §1.2's token taxonomy is closed (a token is a
// keyword, identifier, literal, operator or punctuation symbol — there is no
// "unknown literal" token).
//
// WHAT THE DEFECT WAS. The lexer had no rule for a `"""` opening, so it read
// one as `""` + `"`: an empty string literal, and the start of another. The
// text the writer meant as ONE literal was therefore lexed as ordinary tokens,
// and the parser reported one `expected ';'` per token of it — FOUR
// diagnostic lines for the repro below, and 17 for the ergonomics study's
// 107-character JSON text (row N011 of
// docs/research/ergonomics-study/r43/data/recheck-frictions.tsv) — none of
// them naming the literal.
//
// WHAT THE ROWS PIN. The program is still REJECTED (the form does not exist),
// but now by exactly ONE diagnostic: the one that names the construct, at the
// opening quote, pointing at the string forms the spec does define. The
// `expected ';'` cascade is gone.
//
// ORACLE. runAot (the real bezelc AOT path), as the neighbouring rejection
// rows do. A rejected program never runs, so there is no leak to loop for and
// no sanitizer leg to assert on: what the row asserts is the DIAGNOSTIC SET,
// which is the whole subject of this issue.

#include <regex>
#include <sstream>
#include <string>

#include "support/aot_result_asserts.hpp"   // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"           // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's repro, verbatim (issue #9954).
const char* kTripleQuoted =
    "module Probe.Triple;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    const text := \"\"\"{\"a\":1}\"\"\";\n"
    "    Console.WriteLine(text);\n"
    "  end Main;\n"
    "end Program;\n";

// The same construct with NO closing `"""` — the shape where the literal's
// extent is open-ended.
const char* kTripleQuotedUnterminated =
    "module Probe.Triple;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    const text := \"\"\"{\"a\":1};\n"
    "    Console.WriteLine(text);\n"
    "  end Main;\n"
    "end Program;\n";

// The interpolated spelling of the same unsupported form: §18.5's `$` prefix
// in front of a triple-quoted opening.
const char* kInterpolatedTripleQuoted =
    "module Probe.Triple;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    const text := $\"\"\"{\"a\":1}\"\"\";\n"
    "    Console.WriteLine(text);\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// HOW MANY DIAGNOSTICS THE PROGRAM DREW.
//
// The AOT path packs the driver's ENTIRE captured stderr into ONE Diagnostic
// entry (aot_support.hpp), so the number of diagnostics is the number of
// `path:line:col: ` lines in that text — NOT the number of Diagnostic entries,
// which is always 1 for a reject and would read 1 for the pre-fix cascade of
// four lines too.
int diagnosticLineCount(const JitResult& r) {
    static const std::regex kDiagLine(R"(:\d+:\d+: )");
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream lines(d.message);
        std::string line;
        while (std::getline(lines, line)) {
            if (std::regex_search(line, kDiagLine)) ++n;
        }
    }
    return n;
}

}  // namespace

// The pinned bug: the issue's own repro draws ONE diagnostic — the one that
// names the construct — and not one `expected ';'` per token of the text.
BEZEL_TEST(lexer_triple_quoted_string_9954,
           spec_18_4_triple_quoted_literal_is_one_diagnostic) {
    auto r = runAot(kTripleQuoted);
    // The program is REJECTED at compile time — and rejected by the compiler,
    // not by a crash, a timeout or a sanitizer report (a bare `!r.ran` cannot
    // tell those apart; see aot_result_asserts.hpp's header).
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The diagnostic names the construct ...
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(
                          "triple-quoted string literal is not a Bezel string "
                          "form") != std::string::npos);
    // ... and points at the forms the spec does define (§18.4 plain, §18.6
    // verbatim, §18.5 interpolated).
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("§18.4") != std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("§18.6") != std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("§18.5") != std::string::npos);
    // ONE diagnostic, at the opening `"""` (line 5, column 19 of the repro).
    BEZEL_EXPECT_EQ(diagnosticLineCount(r), 1);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(":5:19: ") != std::string::npos);
    // The cascade is gone: no `expected ';'` line remains.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("expected ';'") ==
                      std::string::npos);
    // The program never ran, so it printed nothing.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}

// The same construct with no closing `"""`: the lexer still names the
// construct ONCE, and the text of the unterminated literal is still NOT lexed
// into a token stream — so the cascade does not grow with the length of that
// text. (The `expected ';'` that remains is the statement's own `;`, which an
// unterminated literal has swallowed: it has no end, so the `;` that should
// follow it is inside it. That one is the parser's, not the lexer's.)
BEZEL_TEST(lexer_triple_quoted_string_9954,
           spec_18_4_unterminated_triple_quoted_literal_names_the_construct_once) {
    auto r = runAot(kTripleQuotedUnterminated);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(
                          "triple-quoted string literal is not a Bezel string "
                          "form") != std::string::npos);
    // ONE lexer diagnostic — not also an "unterminated string literal".
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("unterminated string literal") ==
                      std::string::npos);
    // The text inside is not a token stream: at most the statement's own
    // missing `;` is reported, not one `expected ';'` per token.
    BEZEL_EXPECT_TRUE(diagnosticMessageCount(r, "expected ';'") <= 1);
}

// The INTERPOLATED spelling of the same unsupported form: `$"""` (§18.5's `$`
// prefix in front of a triple-quoted opening). Before the fix it drew the
// same cascade — one `expected ';'` per token of the text — and never named
// the literal either.
BEZEL_TEST(lexer_triple_quoted_string_9954,
           spec_18_5_interpolated_triple_quoted_literal_is_one_diagnostic) {
    auto r = runAot(kInterpolatedTripleQuoted);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(
                          "triple-quoted string literal is not a Bezel string "
                          "form") != std::string::npos);
    // ONE diagnostic, at the opening `"""` (line 5, column 20 — the quotes
    // themselves, one column in from the `$` at column 19).
    BEZEL_EXPECT_EQ(diagnosticLineCount(r), 1);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(":5:20: ") != std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("expected ';'") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}
