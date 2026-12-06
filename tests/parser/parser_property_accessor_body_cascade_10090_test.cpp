// Regression test for issue #10090 (§23.3, Appendix A.4, v0.361) — a
// PROPERTY whose accessor body is malformed drew THREE accessor diagnostics
// for the ONE mistake, and the class body's member loop then added two more.
//
// THE SHAPE is the issue's literal repro. A property's accessor body
// (A.4 `AccessorBody ::= "=>" (Expression | AssignmentStmt | "do" Statement*
// "end") ";" | ";"`) is neither `=> expr` nor `;`:
//
//     public property P: int get 1;
//
// THE DEFECT. The accessor's own recovery reported the missing `=>`/`;` and
// then KEPT GOING — it consumed nothing, so the offending token stayed in
// front of the parser. Three consequences, all measured on the base:
//
//   F1. The property's accessor block never closed, so the property's own
//       `end`/`;` were reported as missing too ("expected 'end' to close
//       property accessor block", "expected ';' after 'end' of property
//       accessor block") — follow-ons of the ONE mistake.
//
//   F2. The member loop then re-parsed the leftovers, drawing the SAME
//       "expected member visibility …" diagnostic once per token it stepped
//       over.
//
//   F3. The class's own `end C;` was eaten by the property (the property
//       consumes the `end` it finds), so the class could not close on it.
//
// MEASURED on the base (the issue's repro): FIVE diagnostics —
//
//     3:30: expected '=>' or ';' in accessor body
//     3:30: expected 'end' to close property accessor block
//     3:30: expected ';' after 'end' of property accessor block
//     3:30: expected member visibility (public, private, internal, or
//           protected) or member-kind keyword (method, constructor,
//           destructor)
//     3:31: expected member visibility (public, private, internal, or
//           protected) or member-kind keyword (method, constructor,
//           destructor)
//
// AFTER THE FIX: ONE diagnostic — the one at the malformed accessor body.
// The accessor RESYNCHRONISES at its own `;` (A.4's AccessorBody is
// ';'-terminated), and the property's block end is recognised as this
// property's only: A.4's block form is `Accessor* "end" Identifier? ";"`
// and the Identifier matches the property's own name, so the class's
// `end C;` is left for the class.
//
// ⚠ THE VERDICT IS UNCHANGED: the program is still REJECTED, for the same
// reason (the malformed accessor body). These rows pin the DIAGNOSTIC
// COUNT, not the verdict.
//
// ⚠ The member loop's own cascade (F2) is issue #10089 and is NOT fixed
// here — the member loop is untouched. It no longer fires for THIS shape
// because the accessor resynchronises, so the member loop is handed a
// member boundary instead of a stray token.
//
// The sibling lit row `tests/lit/parser_property_accessor_body_cascade_
// 10090.bzl` pins the same property over the compiler's own output, with
// the exact position; these rows pin it over the AOT oracle's captured
// compile output.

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

// The issue's literal repro, verbatim: an accessor body that is neither
// `=> expr` nor `;`, and a class whose own `end C;` follows it.
const char* kMalformedAccessorBody = R"BZL(module M;
public class C
  public property P: int get 1;
end C;
)BZL";

// The same malformed accessor, but the property DOES carry its own block
// end (`end P;`, the A.4 spelling) and the class closes after it. MEASURED
// on the base: NINE diagnostics.
const char* kMalformedAccessorBodyWithOwnEnd = R"BZL(module M;
public class C
  public property P: int get 1;
  end P;
end C;
)BZL";

// The same malformed accessor in an INTERFACE property (an interface member
// carries no Visibility, §11.8). MEASURED on the base: FIVE diagnostics.
const char* kMalformedAccessorBodyInInterface = R"BZL(module M;
public interface I
  property P: int get 1;
end I;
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

// The ONE report the malformed accessor owes (issue #10090).
constexpr std::string_view kAccessorBodyDiagnostic =
    "expected '=>' or ';' in accessor body";

// The follow-ons the fix removes — the property's own `end`/`;` reported as
// missing because the accessor never resynchronised.
constexpr std::string_view kFollowOnTexts[] = {
    "expected 'end' to close property accessor block",
    "expected ';' after 'end' of property accessor block",
    "expected member visibility",
};

}  // namespace

// §23.3 / Appendix A.4, v0.361 — ONE diagnostic at the malformed accessor
// body, and the program is still rejected.
BEZEL_TEST(parser_property_accessor_body_cascade_10090,
           malformed_accessor_body_draws_one_diagnostic) {
    auto r = runAot(kMalformedAccessorBody);

    // REJECTED, and rejected at COMPILE time with a real location — not a
    // crash, a hang or a sanitizer report (#3892's discriminator).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kAccessorBodyDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. ONE diagnostic line — the malformed accessor body at
    // 3:30. MEASURED on the base: FIVE lines (the accessor body, the
    // property's missing 'end', the property's missing ';', and the member
    // loop's "expected member visibility …" twice).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // The ONE report is AT the offending token — the `1` that is neither
    // `=> expr` nor `;`.
    BEZEL_EXPECT_TRUE(captured.find(":3:30:") != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find(kAccessorBodyDiagnostic) !=
                      std::string::npos);

    // And the follow-ons are gone: the property's own `end`/`;` are NOT
    // reported as missing, and the member loop is handed a member boundary
    // instead of the leftovers.
    for (std::string_view followOn : kFollowOnTexts) {
        BEZEL_EXPECT_TRUE(captured.find(followOn) == std::string::npos);
    }
}

// §23.3 / Appendix A.4, v0.361 — the property's OWN block end (`end P;`) is
// still consumed as the property's, and still draws no second diagnostic.
BEZEL_TEST(parser_property_accessor_body_cascade_10090,
           malformed_accessor_body_with_the_properties_own_end) {
    auto r = runAot(kMalformedAccessorBodyWithOwnEnd);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kAccessorBodyDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // ONE diagnostic line. MEASURED on the base: NINE lines.
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});
    BEZEL_EXPECT_TRUE(captured.find(":3:30:") != std::string::npos);
    for (std::string_view followOn : kFollowOnTexts) {
        BEZEL_EXPECT_TRUE(captured.find(followOn) == std::string::npos);
    }
}

// §23.3 / Appendix A.4 / §11.8, v0.361 — the same shape in an interface
// property: ONE diagnostic, and the interface's own `end I;` is left for the
// interface.
BEZEL_TEST(parser_property_accessor_body_cascade_10090,
           malformed_accessor_body_in_an_interface_draws_one_diagnostic) {
    auto r = runAot(kMalformedAccessorBodyInInterface);

    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, std::string(kAccessorBodyDiagnostic).c_str()));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // ONE diagnostic line, at the malformed body (3:23). MEASURED on the
    // base: FIVE lines.
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});
    BEZEL_EXPECT_TRUE(captured.find(":3:23:") != std::string::npos);
    for (std::string_view followOn : kFollowOnTexts) {
        BEZEL_EXPECT_TRUE(captured.find(followOn) == std::string::npos);
    }
}
