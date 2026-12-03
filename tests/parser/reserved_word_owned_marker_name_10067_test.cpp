// Regression tests for issue #10067 — #9955's reserved-word NAME does not
// survive the `owned` TRANSFER-MARKER hook in an expression position: in a
// method whose parameter is named `owned`, `var a := owned;` still cascaded
// "expected expression" behind the parameter's own diagnostic.
//
// §1.4 (v0.361): "Reserved words may not be used as identifiers, except for
// the contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `owned` among the
// unconditionally reserved words. #9955's mechanism REMEMBERS a reserved word
// a name slot reported as a NAME, so a later USE of that word in expression
// position reads the name the declaration introduced instead of cascading
// "expected expression" at every use in the body.
//
// §28.3 / §28.10 (v0.180, #1962) / §22.3 (v0.361): the TRANSFER MARKER —
// `var y := owned x;` / `y := owned x;` / `M(owned x)` — is spelled with the
// `owned` keyword, and it names a BINDING: the ownership pass admits only a
// bare identifier as the marker's source (§28.8). So the `owned` word is the
// MARKER exactly when an Identifier follows it.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0): the marker hook site-parses the
// keyword BEFORE parseExpression, so it swallowed the word the declaration
// introduced, left the initializer empty and the parser reported "expected
// expression" at the ';':
//
//   n01_param_owned_colon_body.bzl:3:19: `owned` is a reserved word and cannot be a parameter name (§1.4, Appendix B.1); rename it
//   n01_param_owned_colon_body.bzl:4:19: expected expression
//
// TWO diagnostics, where the declaration's own is the only real one — the
// cascade #9955's mechanism was built to remove.
//
// Post-fix the same program yields ONE diagnostic, AT the word:
//
//   n01_param_owned_colon_body.bzl:3:19: `owned` is a reserved word and cannot be a parameter name (§1.4, Appendix B.1); rename it
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the word the author wrote) and the ABSENCE of the cascade text — the
// #9955 / #9971 / #9983 / #9994 shape.

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/parse_support.hpp"        // parseAll — the per-diagnostic oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::parseAll;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro, verbatim. The parameter `owned` is on line 3 and
// the word sits at column 19 of that line; the body's use of the name is on
// line 4.
const char* kIssueRepro =
    "module N01;\n"
    "public class Program\n"
    "  public method F(owned: int)\n"
    "    var a := owned;\n"
    "  end F;\n"
    "end Program;\n";

// The same shape in the ASSIGNMENT-RHS position: `y := owned x;` is the
// assignment-position marker (§28.3 / §28.7 / §28.10), so the hook there
// swallows the word the same way. The use is on line 5.
const char* kAssignRepro =
    "module N02;\n"
    "public class Program\n"
    "  public method F(owned: int)\n"
    "    var a := 1;\n"
    "    a := owned;\n"
    "  end F;\n"
    "end Program;\n";

// The same shape in the BINDING-ATOM clause position (A.7's BindClause,
// §17.15): the clause initializer admits the binding-position marker, so the
// hook there swallows the word the same way. The use is on line 4.
const char* kBindAtomRepro =
    "module N03;\n"
    "public class Program\n"
    "  public method F(owned: int)\n"
    "    var a := (var b := owned; b);\n"
    "  end F;\n"
    "end Program;\n";

// The same shape with the word introduced by a LOCAL slot instead of a
// parameter slot: `var owned := 1;` — the local's own diagnostic is #2090's
// Appendix B.1 wording ("a reserved keyword and cannot be used as an
// identifier"), and the use of that name in the body reaches the same hook.
// The use is on line 5.
const char* kLocalSlotRepro =
    "module N06;\n"
    "public class Program\n"
    "  public method F()\n"
    "    var owned := 1;\n"
    "    var a := owned;\n"
    "  end F;\n"
    "end Program;\n";

// The MARKER still wins over the name use: `owned b` names the binding the
// marker transfers, so the marker reading stands even in a scope where
// `owned` is also a reserved-word NAME — and the program's only diagnostic is
// the declaration's. (The BOUNDARY CONTROL: green on the base, RED under a
// fix that declines the marker whenever `owned` is a reserved word name.)
const char* kMarkerWinsRepro =
    "module N04;\n"
    "class C public V: int := 0; end C;\n"
    "public class Program\n"
    "  public method F(owned: int)\n"
    "    var b := new C();\n"
    "    using var a := owned b;\n"
    "  end F;\n"
    "end Program;\n";

// The VALID marker, in a program with no reserved-word `owned` anywhere: the
// binding-position marker transfers the owned binding and the scope-bound
// `using var` disposes it. The loop is the issue's own 200-iteration shape,
// so a leak cannot hide under the sanitizer's noise. (The BOUNDARY CONTROL:
// green on the base — it pins the marker's MOVE semantics, which a corpus
// case cannot express as a leak count.)
const char* kMarkerValidProgram =
    "module N05;\n"
    "class C public V: int := 0; end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      var b := new C();\n"
    "      using var a := owned b;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The diagnostic the declaration must carry, byte for byte — the same one
// #9955 gives for the parameter.
const char* kExpectedOwned =
    "`owned` is a reserved word and cannot be a parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The local slot's own diagnostic (#2090's Appendix B.1 wording).
const char* kExpectedLocal =
    "`owned` is a reserved keyword and cannot be used as an identifier "
    "(Appendix B.1); rename it";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeExpression = "expected expression";
// The number of non-empty lines in the captured compiler stderr. The driver
// renders each diagnostic as "path:line:col: message" and prints NOTHING else
// (Driver.cpp's renderDiagnostic), so this is the diagnostic count.
std::size_t countDiagnosticLines(const std::string& blob) {
    std::size_t count = 0;
    std::size_t pos = 0;
    while (pos < blob.size()) {
        std::size_t eol = blob.find('\n', pos);
        if (eol == std::string::npos) eol = blob.size();
        if (eol > pos) ++count;
        pos = eol + 1;
    }
    return count;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

// §1.4 / Appendix B.1 / §28.3: a USE of the reserved word `owned` in the
// local-declaration initializer position is ONE diagnostic, AT the word.
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced TWO error lines: the declaration's own and the
// hook's cascade ("expected expression" at the ';' behind the use).
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           local_initializer_use_of_reserved_word_owned_is_one_diagnostic_spec_1_4) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOwned));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // ONE diagnostic — the declaration's.
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOwned) != std::string::npos);
    // The cascade is gone: the follow-on error may not appear.
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// §1.4 / Appendix B.1 / §28.3: the same USE in the ASSIGNMENT-RHS position.
//
// Pre-fix this program produced TWO error lines as well.
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           assignment_rhs_use_of_reserved_word_owned_is_one_diagnostic_spec_1_4) {
    auto r = runAot(kAssignRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOwned));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOwned) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// §1.4 / Appendix B.1 / §17.15: the same USE in the BINDING-ATOM clause
// initializer position.
//
// Pre-fix this program produced TWO error lines as well.
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           bind_atom_clause_use_of_reserved_word_owned_is_one_diagnostic_spec_1_4) {
    auto r = runAot(kBindAtomRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOwned));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOwned) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// The per-diagnostic oracle (the neighbouring #9955 / #9994 rows' style): the
// error COUNT, the exact TEXT, and the LOCATION — the word the author wrote.
//
// Pre-fix this program produced two errors, the first at the word (line 3,
// column 19) and the second at the ';' behind the use; post-fix it produces
// one, at the word.
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           reserved_word_owned_use_is_located_at_the_word_spec_1_4) {
    auto r = parseAll(kIssueRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedOwned));
    // Line 3, column 19 — the `owned` token.
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{19});
}

// The same hook, the LOCAL slot: a local variable named `owned` is reported by
// the same mechanism as the parameter (#9983's local slot, and #2090's
// Appendix B.1 wording), and the use of that name in the body reaches the
// same hook.
//
// Pre-fix this program produced TWO error lines: the local's own and the
// hook's cascade ("expected expression" at the ';' behind the use).
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           local_slot_use_of_reserved_word_owned_is_one_diagnostic_spec_1_4) {
    auto r = runAot(kLocalSlotRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedLocal));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedLocal) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// BOUNDARY CONTROL #1: the MARKER reading still wins where the word is ALSO a
// reserved-word name. `owned b` names the binding the marker transfers
// (§28.3 / §28.10), so the marker stands and the program's only diagnostic is
// the declaration's.
//
// GREEN on the base (the base's hook consumes the word as the marker too) and
// RED under the plausible wrong fix this suite names: a discriminator that
// declines the marker whenever `owned` is a reserved word name (dropping the
// "an Identifier follows it" half) leaves the transfer unannounced, and the
// ownership pass then reports the unmarked read as a borrow — a second
// diagnostic this row forbids.
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           marked_transfer_still_wins_over_the_name_use_spec_28_3) {
    auto r = runAot(kMarkerWinsRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOwned));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOwned) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// BOUNDARY CONTROL #2: the VALID marker still MOVES the owned binding — the
// scope-bound `using var` disposes it exactly once, and the 200-iteration
// loop leaks nothing.
//
// GREEN on the base (the marker path is unchanged for a program with no
// reserved-word `owned`) and RED under the plausible wrong fix this suite
// names: a hook that changes what it consumes — the keyword vs. its payload —
// leaves the transferred binding undisposed, and the loop leaks it.
//
// The leak check is the ASAN-leg check the neighbouring leak rows do
// (runAotChecked drives the AddressSanitizer pass over the GENERATED module
// and LeakSanitizer at exit).
BEZEL_TEST(reserved_word_owned_marker_name_10067,
           valid_owned_marker_transfers_without_leaking_spec_28_3) {
    auto r = runAotChecked(kMarkerValidProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string());
    assertNoLeak(r);
}
