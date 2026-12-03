// Regression test for issue #10111 (§1.4, Appendix A.4, Appendix A.6,
// §21.10, v0.361) — the reserved-word recovery's resync scan counts the
// nested `end`-terminated constructs of the failed member's tail with ONE
// counter, so a LOCAL TYPE DECLARATION's `end` closes the block that holds
// it, the block's own `end` is left at depth 0 (where the scan reads it as
// the BODY's `end`), the class body's `end` is eaten and the cascade runs on
// to the end of the file.
//
// THE SHAPE is the issue's literal repro. A reserved word stands where a
// member's NAME would (A.4 `FieldDecl ::= Visibility … Identifier ":" Type
// …` admits only an Identifier in the name slot), so #10025's recovery
// reports ONE diagnostic AT the word and skips the rest of the declaration —
// the member's type and initializer.
//
// THE DEFECT. A.6 `LocalTypeDecl ::= RecordDecl | EnumDecl` (§21.10) is a
// STATEMENT, so it can occur inside the failed declaration's tail — inside
// the `do` block of a lambda body — and it carries an `end` of its OWN
// (`end R;`, A.3 `RecordBody ::= Member* "end" Identifier? ";"`). The
// recovery's scan counted the block and the local type with one counter, so
// the local type's `end` closed the `do` block, and the `do` block's own
// `end` was left at depth 0.
//
// A nested type member inside the local type (A.4 `NestedTypeDecl`; §11.6
// and §21.10, "a local record's own body may itself contain §11.6 nested
// member types") carries an `end` too, so the `end`-terminated constructs
// have to be kept on a STACK: an `end` closes the INNERMOST open one.
//
// AFTER THE FIX the scan's resync point is the tail's own `end`, the class
// body's `end` is no longer eaten, and the ONE report the failing member
// owes — the reserved word — is the whole diagnostic set.
//
// ⚠ THE VERDICT IS UNCHANGED: every program is still REJECTED, for the same
// reason (the reserved word). These rows pin the CASCADE, not the verdict.

#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"         // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// ── The issue's literal repro ─────────────────────────────────────────────
//
// A class whose first member's NAME slot holds the reserved word `out`,
// whose TAIL holds a `do` block with a local type declaration inside it, and
// whose later members owe a diagnostic of their own.
//
// The diagnostics the fix restores — MEASURED on the base (r30-c1, with
// #10041's fix-forward and #10101's fix): EIGHT diagnostic lines — the
// reserved word at 3:10 and SEVEN "expected top-level declaration" follow-ons
// (8:10, 8:11, 8:13, 8:16, 9:1, 9:5, 9:6), because the class body's
// `end C;` was eaten and `public z: int;` was read as a top-level
// declaration.
//
// MEASURED with the fix: ONE diagnostic line — the reserved word at 3:10.
constexpr std::string_view kLocalTypeInTail = R"BZL(module M;
public class C
  public out := lambda() => do
    record R
      public x: int;
    end R;
  end;
  public z: int;
end C;
)BZL";

// The same shape with a NESTED MEMBER TYPE inside the local type (A.4
// `NestedTypeDecl`): the nested type's body carries an `end` of its own, so
// the scan's type scopes have to be a stack and not a counter.
//
// MEASURED on the base: the same EIGHT-line cascade. With the fix: ONE line.
constexpr std::string_view kLocalTypeWithNestedMemberType = R"BZL(module M;
public class C
  public out := lambda() => do
    record R
      public class Inner
        public x: int;
      end Inner;
    end R;
  end;
  public z: int;
end C;
)BZL";

// The reserved-word diagnostic itself — the ONE report the failing member
// owes (issue #10025 / #9983).
constexpr std::string_view kReservedWordDiagnostic =
    "`out` is a reserved word and cannot be a field name";

// The cascade the fix removes: the class body's `end` was eaten, so the
// members after the failed one were read as top-level declarations.
constexpr std::string_view kTopLevelCascade = "expected top-level declaration";

// The position of the reserved word: line 3, column 10.
constexpr const char* kReservedWordPosition = "3:10";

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

// The number of times the issue's shape is compiled: the recovery runs in
// the forked compiler, so a loop is what turns a one-shot run into a
// determinism and no-leak check (the lane contract's "one-shot" rule).
constexpr int kIterations = 200;

// The ONE diagnostic the shape owes, checked on a captured compile.
void expectOnlyTheReservedWord(const std::vector<Diagnostic>& diags) {
    // THE COUNT: ONE diagnostic line — the reserved word. MEASURED on the
    // base: EIGHT (the reserved word and seven "expected top-level
    // declaration" follow-ons).
    BEZEL_EXPECT_EQ(diags.size(), std::size_t{1});
    if (diags.size() != 1) return;

    // THE POSITION: the reserved word at 3:10.
    BEZEL_EXPECT_EQ(diags[0].position, std::string(kReservedWordPosition));
    BEZEL_EXPECT_TRUE(diags[0].message.find(kReservedWordDiagnostic) !=
                      std::string::npos);

    // And the cascade is gone.
    for (const Diagnostic& d : diags) {
        BEZEL_EXPECT_TRUE(d.message.find(kTopLevelCascade) ==
                          std::string::npos);
    }
}

}  // namespace

// §1.4 / Appendix A.4 / Appendix A.6 / §21.10, v0.361 — a LOCAL TYPE
// DECLARATION in the failed member's tail: the scan's resync point is the
// tail's own `end`, so the class body's `end` is not eaten and the reserved
// word is the ONLY diagnostic.
BEZEL_TEST(parser_reserved_member_name_local_type_end_10111,
           a_local_type_declaration_in_the_tail_keeps_the_body_end) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kLocalTypeInTail);

        // REJECTED, and rejected for the RIGHT reason: a front-end parse
        // error (not an infrastructure failure, which leaves hasErrors()
        // false).
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(
            r, std::string(kReservedWordDiagnostic).c_str()));
        // The program never ran: nothing on stdout, and the exit code is
        // the harness's default — a CRASH would report -1 here.
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        if (r.diagnostics.diagnostics().empty()) return;

        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);
        expectOnlyTheReservedWord(diags);
        assertNoLeak(r);
    }
}

// §1.4 / Appendix A.4 / Appendix A.6 / §21.10, v0.361 — a NESTED MEMBER
// TYPE inside the local type (A.4 `NestedTypeDecl`): the nested type's body
// carries an `end` of its own, so the type scopes have to be a stack.
BEZEL_TEST(parser_reserved_member_name_local_type_end_10111,
           a_nested_member_type_in_the_local_type_keeps_the_body_end) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kLocalTypeWithNestedMemberType);

        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(
            r, std::string(kReservedWordDiagnostic).c_str()));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        if (r.diagnostics.diagnostics().empty()) return;

        const std::vector<Diagnostic> diags =
            parseDiagnostics(r.diagnostics.diagnostics().front().message);
        expectOnlyTheReservedWord(diags);
        assertNoLeak(r);
    }
}
