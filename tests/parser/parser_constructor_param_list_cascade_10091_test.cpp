// Regression test for issue #10091 (§22.7, Appendix A.4, v0.361) — a
// CONSTRUCTOR whose parameter list is malformed drew FOUR diagnostics for
// the ONE mistake, and the class body's member loop then added two more:
// SIX diagnostics for one cause.
//
// §22.7 (v0.361) and Appendix A.4's
// `ConstructorDecl ::= Visibility "pure"? "constructor" "(" ParamList? ")" …`
// admit exactly one shape for the parameter list: a '(' followed by the
// (possibly empty) parameter list. A constructor name written where the
// parameter list belongs is ONE mistake, and it owes ONE report.
//
// THE DEFECT. The constructor's recovery reported the missing '(' and then
// parsed what followed as a parameter list anyway, so the parameter list's
// own diagnostics followed ("expected ':' after parameter name"), then the
// missing ')' and the missing ';' after `end` — and the class body's member
// loop then re-parsed the leftovers (two more).
//
// AFTER THE FIX the malformed parameter list's report is the whole
// diagnostic set: the constructor's own `end` and `;` are not reported as
// missing because of it, and the member loop is handed a member boundary
// instead of the leftovers.
//
// ⚠ THE VERDICT IS UNCHANGED: the program is still REJECTED, for the same
// reason (the malformed parameter list). These rows pin the CASCADE, not the
// verdict.
//
// These rows are a PARSE-level check: the program is rejected at parse time,
// so it never runs — there is no stdout, no exit code and no allocation to
// loop over. The neighbouring rows of the same family (the #10090 accessor
// cascade) pin the diagnostic set the same way.

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// ── The issue's literal repro ─────────────────────────────────────────────
//
// A constructor whose parameter list is missing its '(' — the `New` sits at
// line 3, column 22 of that line.
//
// MEASURED on the base: SIX diagnostic lines — "expected '(' to begin
// constructor parameter list" (3:22), "expected ':' after parameter name"
// (3:25), "expected ')' to close constructor parameter list" (4:3),
// "expected ';' after 'end' of constructor" (4:7) and two "expected member
// visibility …" (4:7, 4:10). With the fix: ONE line, at 3:22.
constexpr std::string_view kMalformedParamList = R"BZL(module M;
public class C
  public constructor New()
  end New;
end C;
)BZL";

// The same shape with the constructor's own `end` spelled the way A.4 spells
// it (`end "constructor"? ";"`): the malformed parameter list is still the
// ONE thing that is wrong, so it is still the ONE report.
//
// MEASURED on the base: THREE diagnostic lines — "expected '(' to begin
// constructor parameter list" (3:22), "expected ':' after parameter name"
// (3:25) and "expected ')' to close constructor parameter list" (4:3). The
// `end constructor;` is spelled the way A.4 spells it, so the constructor's
// own `end` / `;` are NOT reported as missing even on the base — what the
// base gets wrong here is that the parameter list's own diagnostics follow
// the first one. With the fix: ONE line, at 3:22.
constexpr std::string_view kMalformedParamListKeywordEnd = R"BZL(module M;
public class C
  public constructor New()
  end constructor;
end C;
)BZL";

// The same malformed parameter list with a body, and a LATER member after
// it. The later member's own diagnostic — "expected ':' after field name" —
// is the sentinel: it is reported only when the member loop is handed a
// member boundary instead of the constructor's leftovers.
//
// MEASURED on the base: SIX diagnostic lines (the parameter list's three, the
// constructor's missing ';', and the member loop's two "expected member
// visibility …"). With the fix: TWO lines — the malformed parameter list at
// 3:22 and the later member's own.
constexpr std::string_view kMalformedParamListWithBody = R"BZL(module M;
public class C
  public constructor New()
    var a: int := 1;
  end constructor;
  public q int;
end C;
)BZL";

// The same malformed parameter list with a body that holds a `while` whose
// body holds a call whose argument is a lambda with a `do … end` body: the
// constructor's own `end` is the one that closes the CONSTRUCTOR, not the
// lambda's and not the `while`'s.
//
// MEASURED on the base: FIVE diagnostic lines. With the fix: TWO lines — the
// malformed parameter list at 3:22 and the later member's own.
constexpr std::string_view kMalformedParamListWithLambdaBody = R"BZL(module M;
public class C
  public constructor New()
    var i: int := 0;
    while i < 3 do
      Run(lambda () => do
        i := i + 1;
      end);
    end while;
  end constructor;
  public q int;
end C;
)BZL";

// The ONE report the malformed parameter list owes.
constexpr std::string_view kParamListDiagnostic =
    "expected '(' to begin constructor parameter list";

// The follow-ons the fix removes: the parameter list's own diagnostics and
// the constructor's `end` / `;` are not reported as missing because of it,
// and the member loop does not re-parse the leftovers.
constexpr std::string_view kCascadeParamColon =
    "expected ':' after parameter name";
constexpr std::string_view kCascadeParamCloser =
    "expected ')' to close constructor parameter list";
constexpr std::string_view kCascadeCtorSemicolon =
    "expected ';' after 'end' of constructor";
constexpr std::string_view kCascadeMemberVisibility =
    "expected member visibility";

// The position of the malformed parameter list: line 3, column 22.
constexpr std::string_view kParamListPosition = ":3:22:";

// The later member's own diagnostic — the sentinel. It is reported only when
// the member loop is handed a member boundary.
constexpr std::string_view kLaterMemberDiagnostic =
    "expected ':' after field name";

// The AOT harness reports a compile REJECT as ONE Error diagnostic carrying
// the captured compiler output (aot_support.hpp: "on a compile/link reject …
// one Error diagnostic carrying the driver stderr"). The compiler prints one
// line per diagnostic, each of them "<file>:<line>:<col>: <message>".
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

// §22.7 / Appendix A.4, v0.361 — ONE diagnostic at the malformed parameter
// list, and the program is still rejected.
BEZEL_TEST(parser_constructor_param_list_cascade_10091,
           malformed_constructor_param_list_draws_one_diagnostic) {
    auto r = runAot(kMalformedParamList);

    // REJECTED, and rejected at COMPILE time with a real location — not a
    // crash, a hang or a sanitizer report (#3892's discriminator).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kParamListDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. ONE diagnostic line — the malformed parameter list at
    // 3:22. MEASURED on the base: SIX lines (the parameter list, the ':'
    // after the name, the ')' , the constructor's ';', and the member loop's
    // "expected member visibility …" twice).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});
    BEZEL_EXPECT_TRUE(captured.find(kParamListPosition) != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kParamListDiagnostic) != std::string::npos);

    // And the follow-ons are gone: the parameter list's own diagnostics and
    // the constructor's `end` / `;` are NOT reported as missing because of
    // it, and the member loop is handed a member boundary instead of the
    // leftovers.
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamCloser) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeCtorSemicolon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeMemberVisibility) ==
                      std::string::npos);
}

// §22.7 / Appendix A.4, v0.361 — the same malformed parameter list with the
// constructor's own `end` spelled the way A.4 spells it: ONE diagnostic.
BEZEL_TEST(parser_constructor_param_list_cascade_10091,
           malformed_constructor_param_list_with_a_keyword_end) {
    auto r = runAot(kMalformedParamListKeywordEnd);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kParamListDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // ONE diagnostic line. MEASURED on the base: THREE lines (the parameter
    // list's two follow-ons followed the first report).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});
    BEZEL_EXPECT_TRUE(captured.find(kParamListPosition) != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamCloser) == std::string::npos);
}

// §22.7 / Appendix A.4, v0.361 — a malformed parameter list with a body:
// ONE diagnostic at the malformed parameter list, and the LATER member keeps
// its own diagnostic (the member loop is handed a member boundary).
BEZEL_TEST(parser_constructor_param_list_cascade_10091,
           malformed_constructor_param_list_keeps_the_later_member) {
    auto r = runAot(kMalformedParamListWithBody);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kParamListDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // TWO diagnostic lines: the malformed parameter list at 3:22, and the
    // later member's own. MEASURED on the base: SIX lines — the later
    // member's own diagnostic was among them, but five of the six were the
    // malformed parameter list's follow-ons.
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{2});
    BEZEL_EXPECT_TRUE(captured.find(kParamListPosition) != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kLaterMemberDiagnostic) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamCloser) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeCtorSemicolon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeMemberVisibility) ==
                      std::string::npos);
}

// §22.7 / Appendix A.4 / §21.10, v0.361 — the same malformed parameter list
// with a body that holds a `while` whose body holds a call whose argument is
// a lambda with a `do … end` body: the constructor's own `end` is the one
// that closes the CONSTRUCTOR, and the later member keeps its own
// diagnostic.
BEZEL_TEST(parser_constructor_param_list_cascade_10091,
           malformed_constructor_param_list_with_a_lambda_body) {
    auto r = runAot(kMalformedParamListWithLambdaBody);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kParamListDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // TWO diagnostic lines: the malformed parameter list at 3:22, and the
    // later member's own. MEASURED on the base: FIVE lines.
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{2});
    BEZEL_EXPECT_TRUE(captured.find(kParamListPosition) != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kLaterMemberDiagnostic) !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeParamCloser) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeCtorSemicolon) == std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kCascadeMemberVisibility) ==
                      std::string::npos);
}
