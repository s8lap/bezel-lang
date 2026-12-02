// fix #10144 — a LOCAL `record` / `enum` DECLARATION in a position that
// admits no STATEMENT is diagnosed with a MULTI-LINE CASCADE: the parser
// reads the type's OWN body as the enclosing construct's members.
//
// THE SPEC. A.6 (v0.361):
//
//     Statement     ::= LocalDecl | LocalConstDecl | AssignmentStmt | ExpressionStmt
//                      | DiscardStmt | IfStmt | WhileStmt | ForStmt | DoEndBlock
//                      | CaseStmt | ReturnStmt | ThrowStmt | BreakStmt | ContinueStmt
//                      | TryStmt | YieldStmt | IncrementStmt | LocalTypeDecl
//     LocalTypeDecl ::= RecordDecl | EnumDecl
//
// and §21.10 (v0.361) admits the local type declaration "wherever a
// `Statement` is":
//
//     "`record` and `enum` are reserved (§1.4, Appendix B.1) and begin no other
//      statement, so the statement reading commits at the first token and no
//      existing program changes meaning. […] `LocalTypeDecl` is admitted
//      wherever a `Statement` is: method, constructor, destructor, and accessor
//      bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//      STATEMENT-POSITION ARM BODIES."
//
// A position that admits no statement therefore admits no local type
// declaration either: the program IS rejected, and ONE mistake should draw ONE
// diagnostic naming the rule.
//
// THE DEFECT. `record` and `enum` are RESERVED words and begin no
// expression, so the expression path could not read them: it reported the
// generic "expected expression" and left the token UNCONSUMED. The statement
// loop then re-read the same token and took A.6's LocalTypeDecl branch, where
// the type's OWN body was read as the enclosing construct's members — so the
// lines after the first landed all over the rest of the file.
//
// MEASURED on the base (add42bf2a, #10121):
//
//     Console.WriteLine(record R(x: int));        10 diagnostic lines
//     var y := (case x of _ => record R(z: int)); 15 diagnostic lines
//
// AFTER THE FIX each of them draws ONE diagnostic, AT the declaration's first
// word, and the declaration is skipped whole — so the enclosing construct's
// own tokens are read as themselves.
//
// THE ORACLE is `runAot` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). These programs are
// REJECTED at compile time (the spec admits no local type declaration in an
// expression position), so they never execute: the row pins the DIAGNOSTIC
// COUNT and its POSITION, which is what the issue is about. (The sibling
// #9953 cascade row is the same shape of row for the same shape of fix.)
//
// THE ADMITTING TWINS — the same local type declaration in the positions
// §21.10 already admits (a method body, a statement-position arm body) — were
// admitted before the fix, so they are NOT gtest rows (a row that is green on
// the base pins nothing): they are in the lane's `corpus-candidates/`
// directory with the spec sentence that decides them.

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// ── ROW 1's PROGRAM — the ISSUE'S SHAPE, in a CALL-ARGUMENT position ───────
//
// A local `record` declaration written where an EXPRESSION is expected: the
// argument of a call. A.6 admits a local type declaration only where a
// STATEMENT is admitted, and an argument list admits no statement.
//
// The declaration is written in the SHORTHAND spelling of A.3's
// `RecordDecl ::= … ( ";" | RecordBody )` — `record R(x: int)` with the `;`
// that would close it belonging to the STATEMENT, not to the declaration, so
// the declaration is unterminated as well as misplaced.
//
// MEASURED on the base: 10 diagnostic lines — "expected expression", "expected
// ')' to close call argument list" and "expected ';' after expression
// statement" (all at 5:23, the `record`), then seven lines landing on the
// rest of the file.
const char* kCallArgLocalRecord = R"BZL(module Probe.CallArgLocalRecord;

public class Program
  public static method Main(): int
    Console.WriteLine(record R(x: int));
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 2's PROGRAM — the ISSUE'S SHAPE, in an EXPRESSION-position `case` ──
//
// The LIVE `(case … of …)` atom (§19.7) in EXPRESSION position, whose arm
// body is an expression. A.7's `ArmBody ::= Expression | Statement | "do"
// Statement* "end"` admits a STATEMENT alternative "valid only in a CaseStmt
// (A.6) or in a catch arm", and §19.2 says the same — so the EXPRESSION-
// position atom's arm body admits no statement and no local type
// declaration.
//
// MEASURED on the base: 15 diagnostic lines — "expected expression", "expected
// ')' to close the `(case …)` expression atom", "expected ';' after local
// declaration" (all at 6:30, the `record`), then the type's own body read as
// the enclosing construct's members.
const char* kExprCaseArmLocalRecord = R"BZL(module Probe.ExprCaseArmLocalRecord;

public class Program
  public static method Main(): int
    var x := 1;
    var y := (case x of _ => record R(z: int));
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 3's PROGRAM — the local `enum` ─────────────────────────────────────
//
// A.6's `LocalTypeDecl ::= RecordDecl | EnumDecl` names both kinds, so the
// `enum` is misplaced exactly where the `record` is.
//
// MEASURED on the base: 8 diagnostic lines.
const char* kCallArgLocalEnum = R"BZL(module Probe.CallArgLocalEnum;

public class Program
  public static method Main(): int
    Console.WriteLine(enum K A, B; end K;);
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 4's PROGRAM — the declaration in its FULL spelling ─────────────────
//
// The OTHER reading of the declaration: A.3's `RecordBody ::= Member* "end"
// Identifier? ";"` alternative, so the declaration carries its OWN `end R;`.
// The declaration is still in an expression position, so it is still rejected
// — and it is still ONE diagnostic, at the declaration's first word.
//
// MEASURED on the base: 10 diagnostic lines.
const char* kCallArgLocalRecordFullBody = R"BZL(module Probe.CallArgLocalRecordFull;

public class Program
  public static method Main(): int
    Console.WriteLine(record R(x: int) end R;);
    return 0;
  end Main;
end Program;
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

// The cascade's own texts — the follow-ons the base drew. Each is absent
// after the fix; on the base they are what made ONE mistake into 8 to 15
// diagnostic lines landing over the rest of the file.
constexpr std::string_view kCascadeTexts[] = {
    "expected expression",
    "expected ')' to close call argument list",
    "expected ';' after expression statement",
    "expected ';' after local declaration",
    "expected ')' to close the `(case",
    "expected member visibility",
    "end label does not match",
    "expected 'end'",
};

// The ONE diagnostic, AT the declaration's first word. `line:col` is the
// declaration's keyword position in the program above; the driver prints the
// source file's name, so the captured line starts with "prog.bzl:LINE:COL:".
void expectOneDiagnosticAt(const JitResult& r, const char* lineCol) {
    // REJECTED, and rejected for the RIGHT reason: the front-end saw a parse
    // error (not an infrastructure failure, which leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program never ran, so it produced no output.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // THE COUNT. One diagnostic line for one mistake. MEASURED on the base:
    // 10 (row 1), 15 (row 2), 8 (row 3) and 10 (row 4).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // THE POSITION — the declaration's first word.
    const std::string at = std::string("prog.bzl:") + lineCol + ":";
    BEZEL_EXPECT_TRUE(captured.find(at) != std::string::npos);

    // And the message names the rule.
    BEZEL_EXPECT_TRUE(captured.find("a local type may not be declared here") !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find("§21.10") != std::string::npos);

    // And the cascade is gone.
    for (std::string_view cascade : kCascadeTexts) {
        BEZEL_EXPECT_TRUE(captured.find(cascade) == std::string::npos);
    }
}

}  // namespace

// ── ROW 1 ───────────────────────────────────────────────────────────────────
//
// §21.10 (v0.361): a local type declaration is admitted "wherever a
// `Statement` is" — and a call-argument list admits no statement.
//
// RED on add42bf2a: the program drew 10 diagnostic lines.
BEZEL_TEST(parser_local_type_decl_10144,
           call_argument_local_record_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kCallArgLocalRecord);
    expectOneDiagnosticAt(r, "5:23");
}

// ── ROW 2 ───────────────────────────────────────────────────────────────────
//
// §19.2 / §19.7 / A.7: the EXPRESSION-position `(case … of …)` atom's arm
// body is an expression; A.7's Statement alternative is "valid only in a
// CaseStmt (A.6) or in a catch arm".
//
// RED on add42bf2a: the program drew 15 diagnostic lines.
BEZEL_TEST(parser_local_type_decl_10144,
           expr_case_atom_arm_local_record_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kExprCaseArmLocalRecord);
    expectOneDiagnosticAt(r, "6:30");
}

// ── ROW 3 ───────────────────────────────────────────────────────────────────
//
// A.6's `LocalTypeDecl ::= RecordDecl | EnumDecl` — the `enum` kind.
//
// RED on add42bf2a: the program drew 8 diagnostic lines.
BEZEL_TEST(parser_local_type_decl_10144,
           call_argument_local_enum_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kCallArgLocalEnum);
    expectOneDiagnosticAt(r, "5:23");
}

// ── ROW 4 ───────────────────────────────────────────────────────────────────
//
// A.3's `RecordBody` alternative — the declaration carries its own `end R;`.
// The declaration is still in an expression position, so it is still rejected,
// and it is still ONE diagnostic at the declaration's first word.
//
// RED on add42bf2a: the program drew 10 diagnostic lines.
BEZEL_TEST(parser_local_type_decl_10144,
           call_argument_local_record_with_body_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kCallArgLocalRecordFullBody);
    expectOneDiagnosticAt(r, "5:23");
}
