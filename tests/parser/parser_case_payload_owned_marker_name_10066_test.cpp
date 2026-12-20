// Regression test for issue #10066 — the A.3 CASE PAYLOAD FIELD name slot
// (§1.4, Appendix A.3 / B.1, v0.363).
//
// A.3's `CaseField ::= "owned"? Identifier ":" Type SerializedClause?
// EqualityClause?` admits an `owned` PAYLOAD MARKER and then the field's
// NAME. The marker was consumed BEFORE the name slot was read, so
// `Other(owned: int);` — where the author used the reserved word `owned` as
// the field's NAME — left the name slot empty and the ':' was read as the
// name: the generic "expected case payload field name" was reported AT the
// ':' (3:14), naming nothing.
//
// A marker is always followed by the name it marks, so a ':' DIRECTLY behind
// the word means the name slot begins AT the word: the reserved-word path
// reports the word AT its own token (3:9), naming the word and the slot, and
// the ':' and the type that follow still parse — ONE diagnostic, no cascade.
// This is the #10147 rule for A.4's field slot ("a modifier is always
// followed by the name it modifies"), read in the A.3 sibling slot.
//
// The A.4 field slot of the same issue was ALREADY FIXED (#10147, commit
// 56cbcfd39); the A.3 PositionalField slot was already fixed by #9983.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "support/aot_support.hpp"  // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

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

// The reserved-word diagnostic of this slot: the word, the slot, and the
// remedy — the shape #9955 / #9971 / #9983 / #10147 established.
const char* kExpectedOwnedCasePayloadField =
    "`owned` is a reserved word and cannot be a case payload field name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The issue's own program (the A.3 CaseField slot). `owned` is at 3:9 and the
// ':' at 3:14.
const char* kIssueProgram =
    "module M;\n"
    "public choice C\n"
    "  Other(owned: int);\n"
    "end C;\n";

// The same mistake in the SECOND field of the payload: `owned` is at 3:17
// and the ':' at 3:22.
const char* kSecondFieldProgram =
    "module M;\n"
    "public choice C\n"
    "  Other(v: int, owned: int);\n"
    "end C;\n";

// The oracle: the program is REJECTED with EXACTLY ONE diagnostic, AT the
// word, naming the reserved word and the slot — and NONE of the generic
// name-slot text the base reported at the ':'.
void expectOneDiagnosticAtTheWord(const char* program, const char* position) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().empty()) return;

    const std::vector<Diagnostic> diags =
        parseDiagnostics(r.diagnostics.diagnostics().front().message);
    BEZEL_EXPECT_EQ(diags.size(), std::size_t{1});
    if (diags.empty()) return;
    BEZEL_EXPECT_EQ(diags[0].position, std::string(position));
    BEZEL_EXPECT_TRUE(diags[0].message.find(kExpectedOwnedCasePayloadField) !=
                      std::string::npos);
    // The base reported the generic name-slot text AT the ':' instead.
    BEZEL_EXPECT_TRUE(diags[0].message.find("expected case payload field name") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diags[0].message.find("expected ':' after case payload field name") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diags[0].message.find("expected ')' to close choice case payload list") ==
                      std::string::npos);
}

}  // namespace

// §1.4 / A.3 / B.1, v0.363 (#10066) — the `owned` PAYLOAD MARKER used as the
// case payload field's NAME is reported ONCE, AT the word.
BEZEL_TEST(parser_case_payload_owned_marker_name_10066,
           the_owned_payload_marker_used_as_a_case_payload_field_name_is_reported_at_the_word_spec_1_4) {
    expectOneDiagnosticAtTheWord(kIssueProgram, "3:9");
}

// §1.4 / A.3 / B.1, v0.363 (#10066) — the same mistake in a LATER field of
// the payload: the diagnostic is AT that field's own word.
BEZEL_TEST(parser_case_payload_owned_marker_name_10066,
           the_owned_payload_marker_used_as_a_later_case_payload_field_name_is_reported_at_the_word_spec_1_4) {
    expectOneDiagnosticAtTheWord(kSecondFieldProgram, "3:17");
}
