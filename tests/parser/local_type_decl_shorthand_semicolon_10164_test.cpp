// fix #10164 — a record SHORTHAND in an EXPRESSION position whose terminating
// `;` is ALSO the enclosing statement's `;` drew TWO diagnostics.
//
// THE SPEC. A.3's `RecordDecl ::= … ( ";" | RecordBody )` gives the record
// SHORTHAND form — `record Foo(...) ;` — no body, so its `;` ends the
// declaration. A.6 (v0.361):
//
//     Statement     ::= LocalDecl | LocalConstDecl | AssignmentStmt | ExpressionStmt
//                      | DiscardStmt | IfStmt | WhileStmt | ForStmt | DoEndBlock
//                      | CaseStmt | ReturnStmt | ThrowStmt | BreakStmt | ContinueStmt
//                      | TryStmt | YieldStmt | IncrementStmt | LocalTypeDecl
//     LocalTypeDecl ::= RecordDecl | EnumDecl
//
// and §21.10 (v0.361) admits the local type declaration "wherever a
// `Statement` is", so a position that admits no statement admits no local
// type declaration either: the program IS rejected, and ONE mistake should
// draw ONE diagnostic naming the rule.
//
// THE DEFECT (a follow-up to #10144, whose recovery is
// `Parser::rejectLocalTypeDeclInExpressionPosition()`, src/parser/
// Parser_Stmts.cpp). #10144 makes that position draw ONE diagnostic, AT the
// declaration's first word — but only when the declaration's own extent
// leaves the enclosing statement its `;`. When the SHORTHAND's terminator IS
// the enclosing statement's terminator (the issue's shape — ONE `;`, TWO
// claimants), the recovery consumed that `;` as the declaration's, so the
// statement then reported a SECOND "expected ';'" — and it landed on the
// NEXT line, away from the mistake.
//
// MEASURED on the base (r30-c1, with #10144's c68337303):
//
//     var z := record R(x: int);        2 diagnostic lines (5:14 and 6:5)
//     return record R(x: int);           2 diagnostic lines (5:12 and 6:3)
//     1 + record R(x: int);              2 diagnostic lines (5:9 and 6:5)
//
// AFTER THE FIX each of them draws ONE diagnostic, AT the declaration's first
// word: the `;` the recovery consumed is CLAIMED by the statement it closes.
//
// THE ORACLE is `runAot` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). These programs are
// REJECTED at compile time (the spec admits no local type declaration in an
// expression position), so they never execute: the row pins the DIAGNOSTIC
// COUNT and its POSITION, which is what the issue is about. (The sibling
// #10144 and #9953 rows are the same shape of row for the same shape of fix.)

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// ── ROW 1's PROGRAM — the ISSUE'S SHAPE, in a LOCAL DECLARATION ───────────
//
// A local `record` declaration written where an EXPRESSION is expected: the
// initializer of a `var` declaration. A.6 admits a local type declaration only
// where a STATEMENT is admitted, and an initializer admits no statement.
//
// The declaration is written in the SHORTHAND spelling of A.3's
// `RecordDecl ::= … ( ";" | RecordBody )` — `record R(x: int)` — and the ONE
// `;` on the line is the SHORTHAND's terminator AND the statement's: the
// statement is `var z := <expression>;` and the expression is the declaration.
//
// MEASURED on the base: 2 diagnostic lines — "a local type may not be
// declared here" (at 5:14, the `record`) and "expected ';' after local
// declaration" (at 6:5, the NEXT line).
const char* kVarLocalRecordShorthand = R"BZL(module Probe.VarLocalRecordShorthand;

public class Program
  public static method Main(): int
    var z := record R(x: int);
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 2's PROGRAM — the ISSUE'S SHAPE, in a RETURN's value ───────────────
//
// A.6's `ReturnStmt ::= "return" Expression? ";"` — the return's value
// expression admits no statement, so the local type declaration is rejected
// there too, and the ONE `;` is the return's.
//
// MEASURED on the base: 2 diagnostic lines — at 5:12 (the `record`) and 6:3
// ("expected ';' after return statement", the NEXT line).
const char* kReturnLocalRecordShorthand = R"BZL(module Probe.ReturnLocalRecordShorthand;

public class Program
  public static method Main(): int
    return record R(x: int);
  end Main;
end Program;
)BZL";

// ── ROW 3's PROGRAM — the ISSUE'S SHAPE, in an EXPRESSION STATEMENT ────────
//
// A.6's `ExpressionStmt ::= Expression ";"` — the statement's expression
// admits no statement either. The `1 +` makes the expression a BINARY one, so
// the statement is a real statement (the plain `record R(x: int);` form would
// leave the statement list with no statement at all).
//
// MEASURED on the base: 2 diagnostic lines — at 5:9 (the `record`) and 6:5
// ("expected ';' after expression statement", the NEXT line).
const char* kExprStmtLocalRecordShorthand = R"BZL(module Probe.ExprStmtLocalRecordShorthand;

public class Program
  public static method Main(): int
    1 + record R(x: int);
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

// The follow-ons the base drew — the SECOND diagnostic of the one mistake, and
// the generic texts of the #10144 cascade. Each is absent after the fix.
constexpr std::string_view kCascadeTexts[] = {
    "expected ';' after local declaration",
    "expected ';' after return statement",
    "expected ';' after expression statement",
    "expected expression",
    "expected ')' to close call argument list",
    "expected member visibility",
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
    // 2 (row 1), 2 (row 2) and 2 (row 3).
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // THE POSITION — the declaration's first word.
    const std::string at = std::string("prog.bzl:") + lineCol + ":";
    BEZEL_EXPECT_TRUE(captured.find(at) != std::string::npos);

    // And the message names the rule.
    BEZEL_EXPECT_TRUE(captured.find("a local type may not be declared here") !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find("§21.10") != std::string::npos);

    // And the follow-on diagnostic is gone.
    for (std::string_view cascade : kCascadeTexts) {
        BEZEL_EXPECT_TRUE(captured.find(cascade) == std::string::npos);
    }
}

}  // namespace

// ── ROW 1 ───────────────────────────────────────────────────────────────────
//
// §21.10 (v0.361) / A.6: a local type declaration is admitted "wherever a
// `Statement` is" — and an initializer admits no statement.
//
// RED on the base: the program drew 2 diagnostic lines (the second at the
// NEXT line).
BEZEL_TEST(parser_local_type_decl_shorthand_10164,
           var_decl_local_record_shorthand_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kVarLocalRecordShorthand);
    expectOneDiagnosticAt(r, "5:14");
}

// ── ROW 2 ───────────────────────────────────────────────────────────────────
//
// A.6's `ReturnStmt ::= "return" Expression? ";"` — the same shape in the
// return's value.
//
// RED on the base: the program drew 2 diagnostic lines.
BEZEL_TEST(parser_local_type_decl_shorthand_10164,
           return_local_record_shorthand_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kReturnLocalRecordShorthand);
    expectOneDiagnosticAt(r, "5:12");
}

// ── ROW 3 ───────────────────────────────────────────────────────────────────
//
// A.6's `ExpressionStmt ::= Expression ";"` — the same shape in a statement's
// expression.
//
// RED on the base: the program drew 2 diagnostic lines.
BEZEL_TEST(parser_local_type_decl_shorthand_10164,
           expr_stmt_local_record_shorthand_draws_one_diagnostic_at_the_keyword) {
    const JitResult r = runAot(kExprStmtLocalRecordShorthand);
    expectOneDiagnosticAt(r, "5:9");
}
