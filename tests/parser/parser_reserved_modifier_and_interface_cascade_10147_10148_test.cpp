// Regression tests for issues #10147 and #10148 (v0.361).
//
// #10147 (§1.4, Appendix A.4 / B.1): the reserved-word member modifiers other
// than `owned` (`static`, `readonly`, `async`, `abstract`, `virtual`,
// `sealed`, `override`, `closed`) were consumed as modifiers BEFORE the field
// name slot was read, so `public static: int;` reported the generic "expected
// field name or member kind keyword" AT the ':'. A ':' behind the word means
// the name slot begins AT the word (#10066's rule for `owned`): ONE
// diagnostic AT the word, naming the reserved word and the slot.
//
// #10148 (§11.8, Appendix A.4): the INTERFACE body's member loop stepped over
// ONE token at a time after a failed member, so `q int;` drew the same "in
// interface body" diagnostic once per token. A malformed member is ONE
// mistake and owes ONE report (the class body's rule, #10089).

#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"         // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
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


}  // namespace

// §1.4 / A.4 / B.1, v0.361 (#10147) — every reserved member modifier word in
// the field-name slot is reported ONCE, AT the word.
BEZEL_TEST(parser_reserved_modifier_name_10147,
           every_reserved_modifier_word_as_field_name_is_reported_at_the_word_spec_1_4) {
    static constexpr const char* kWords[] = {
        "static", "owned", "readonly", "async", "abstract",
        "virtual", "sealed", "override", "closed"};
    for (const char* word : kWords) {
        const std::string program = std::string("module M;\npublic class C\n  public ") +
                                    word + ": int;\nend C;\n";
        auto r = runAot(program);
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        if (r.diagnostics.diagnostics().empty()) return;
        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);
        BEZEL_EXPECT_EQ(diags.size(), std::size_t{1});
        if (diags.empty()) return;
        BEZEL_EXPECT_EQ(diags[0].position, std::string("3:10"));
        const std::string expected = std::string("`") + word +
            "` is a reserved word and cannot be a field name "
            "(\xc2\xa7""1.4, Appendix B.1); rename it";
        BEZEL_EXPECT_TRUE(diags[0].message.find(expected) != std::string::npos);
        BEZEL_EXPECT_TRUE(diags[0].message.find("expected field name or member kind keyword") ==
                          std::string::npos);
    }
}

// §11.8 / A.4, v0.361 (#10148) — a malformed INTERFACE member is ONE report.
BEZEL_TEST(parser_interface_member_cascade_10148,
           a_malformed_interface_member_is_reported_once_spec_11_8) {
    static constexpr std::string_view kBodies[] = {"  q int;", "  x: int;"};
    for (std::string_view body : kBodies) {
        const std::string program =
            std::string("module M;\npublic interface I\n") + std::string(body) +
            "\nend I;\n";
        auto r = runAot(program);
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        if (r.diagnostics.diagnostics().empty()) return;
        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);
        BEZEL_EXPECT_EQ(diags.size(), std::size_t{1});
        if (diags.empty()) return;
        BEZEL_EXPECT_EQ(diags[0].position, std::string("3:3"));
        BEZEL_EXPECT_TRUE(diags[0].message.find("in interface body") !=
                          std::string::npos);
    }
}

// §11.8 / A.4, v0.361 (#10148) — the member behind a malformed interface
// member keeps its own report: the recovery keeps the member boundary.
BEZEL_TEST(parser_interface_member_cascade_10148,
           the_member_after_a_malformed_interface_member_keeps_its_own_report_spec_11_8) {
    auto r = runAot("module M;\npublic interface I\n  q int;\n  z int;\nend I;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "in interface body"));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::vector<Diagnostic> diags =
        parseDiagnostics(r.diagnostics.diagnostics().front().message);
    BEZEL_EXPECT_EQ(diags.size(), std::size_t{2});
    if (diags.size() != 2) return;
    BEZEL_EXPECT_EQ(diags[0].position, std::string("3:3"));
    BEZEL_EXPECT_EQ(diags[1].position, std::string("4:3"));
}

// §11.8 / A.4, v0.361 (#10148, fix-forward) — an UNCLOSED '(' / '[' / '{'
// in a malformed interface member must not swallow the members behind it
// nor the body's `end`: an interface member-kind keyword and the body's
// `end` resync at any bracket depth. The sentinel `zz int;` behind a valid
// `method` keeps its own single report (5:3).
BEZEL_TEST(parser_interface_member_cascade_10148,
           an_unclosed_bracket_in_an_interface_member_keeps_later_members_spec_11_8) {
    static constexpr std::string_view kShapes[] = {
        "  q foo(;", "  q foo(int", "  q {", "  q foo(do x = 1;", "  q (("};
    for (std::string_view shape : kShapes) {
        const std::string program =
            std::string("module M;\npublic interface I\n") + std::string(shape) +
            "\n  method A(): int;\n  zz int;\nend I;\n";
        auto r = runAot(program);
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "in interface body"));
        if (r.diagnostics.diagnostics().empty()) return;
        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);
        BEZEL_EXPECT_EQ(diags.size(), std::size_t{2});
        if (diags.size() != 2) return;
        BEZEL_EXPECT_EQ(diags[0].position, std::string("3:3"));
        BEZEL_EXPECT_EQ(diags[1].position, std::string("5:3"));
    }
}

// The unclosed bracket in the LAST member: the body's `end` stays the
// body's `end`, so the class behind the interface is parsed as a class.
BEZEL_TEST(parser_interface_member_cascade_10148,
           an_unclosed_bracket_in_the_last_interface_member_keeps_the_body_end_spec_11_8) {
    static constexpr std::string_view kShapes[] = {"  q [", "  q foo(", "  q {"};
    for (std::string_view shape : kShapes) {
        const std::string program =
            std::string("module M;\npublic interface I\n  method A(): int;\n") +
            std::string(shape) +
            "\nend I;\npublic class D\n  x: int;\nend D;\n";
        auto r = runAot(program);
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        if (r.diagnostics.diagnostics().empty()) return;
        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);
        BEZEL_EXPECT_TRUE(diags.size() >= 2);
        if (diags.size() < 2) return;
        BEZEL_EXPECT_EQ(diags[0].position, std::string("4:3"));
        // Every later report is D's OWN member error (line 7, the class
        // body's per-token recovery, not this fix's scope): none is an
        // "in interface body" or end-label cascade on D's tokens.
        for (std::size_t i = 1; i < diags.size(); ++i) {
            BEZEL_EXPECT_TRUE(diags[i].position.rfind("7:", 0) == 0);
            BEZEL_EXPECT_TRUE(diags[i].message.find("in interface body") ==
                              std::string::npos);
            BEZEL_EXPECT_TRUE(diags[i].message.find("end label") ==
                              std::string::npos);
        }
    }
}
