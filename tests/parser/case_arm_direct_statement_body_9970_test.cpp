// Regression rows for issue #9970 (§19.2 / A.6 / A.7 ArmBody, v0.361) — a
// statement-position `case` used as a DIRECT case-arm body was REJECTED,
// while the SAME statement inside a `do … end` block was admitted.
//
// THE GRAMMAR. A.7 (v0.361):
//
//     ArmBody ::= Expression
//               | Statement      /* valid only in a CaseStmt (A.6)
//                                or in a catch arm; reads as a single
//                                statement whose terminating `;` ends the
//                                arm body, the same as `do Statement end` */
//               | "do" Statement* "end"
//
// and A.6's Statement production is
//
//     Statement ::= LocalDecl | LocalConstDecl | AssignmentStmt | ExpressionStmt
//                 | DiscardStmt
//                 | IfStmt | WhileStmt | ForStmt | DoEndBlock
//                 | CaseStmt                      ← a statement-position `case`
//                 | ReturnStmt | ThrowStmt | BreakStmt | ContinueStmt
//                 | TryStmt | YieldStmt
//                 | IncrementStmt
//                 | LocalTypeDecl
//
// So a statement-position `case` IS a legal arm body: A.7's Statement
// alternative is ANY statement, and §19.2 says the same in prose — "A single
// statement … Valid in *statement-position* `case` only. The statement's
// terminating `;` ends the arm body, and the arm separator `,` follows."
// A.6's CaseStmt comment says it outright: "here ArmBody additionally admits
// its Statement and `do … end` alternatives."
//
// THE DEFECT. The arm-body dispatch read a KEYWORD SUBSET of statements
// (`return`, `var`, `const`, `using`, `for`, `while`, `if`, `break`,
// `continue`, `try`, `yield`, `await`, `record`, `enum`) and sent everything
// else down the EXPRESSION path. `case` was in neither list, so a nested
// `case` fell to `parseCaseExpr(parenAtom=false)` — the retired pre-v0.208
// `end`-closed EXPRESSION spelling — and the author got a diagnostic naming
// a spelling they had not written.
//
// THE FIX is one word in the parser's arm-body dispatch
// (`src/parser/Parser.cpp::atArmBodyStatementStart`): `case` joins the
// statement-leading set. The keyword is unambiguous there — the
// EXPRESSION-position `case` is the parenthesized ATOM `(case … of …)`
// (§19.7, v0.208), which starts with `(`, so a BARE `case` in arm-body
// position can only be the A.6 statement.
//
// THE ADMITTING TWINS (not gtest rows — they are green on the base as well
// as on the fix, so they pin nothing as rows): the expression-position
// `(case … of …)` atom's arms are Expression-bodied only (A.7 CaseExpr:
// "arms are Expression-bodied only (ArmBody's Statement and do-block
// alternatives belong to the A.6 CaseStmt)"), and the bare `case` in
// expression position is still the retired spelling. Both stay REJECTED; they
// are in the lane's `corpus-candidates/` directory with the spec sentence
// that decides them.
//
// The ORACLE is `runAot` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). Rows 1 and 2 assert the
// program's own stdout, so a row whose program silently did the wrong thing
// fails rather than passing on "it ran".

#include <cstddef>
#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// ── ROW 1's PROGRAM — the DIRECT spelling, with the `;` A.6 requires ───────
//
// The issue's literal repro, admitted. The nested `case` is the FIRST arm's
// body — a single statement whose terminating `;` ends the arm body, and the
// arm separator `,` follows (A.7 ArmBody, §19.2).
const char* kDirectCaseArmBody = R"BZL(module Probe.NestedCaseDirect;

choice Ev
  A, B;
end Ev;

public class Program
  private static method F(x: Ev, y: Ev): int
    case x of
      A => case y of
          A => do return 1; end,
          B => do return 2; end
        end case;,
      B => do return 3; end
    end case;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(Ev.A, Ev.A)} {F(Ev.A, Ev.B)} {F(Ev.B, Ev.A)}");
  end Main;
end Program;
)BZL";

// ── ROW 2's PROGRAM — the CATCH arm's direct `case` body ──────────────────
//
// §31.2.2: "A catch arm's body uses the same shape as a `case` arm body
// (§19.2)" — and A.7's ArmBody alternative is "valid only in a CaseStmt (A.6)
// or in a catch arm". So the catch arm admits the same direct statement body.
const char* kCatchArmCaseBody = R"BZL(module Probe.CatchArmCaseBody;

public class Program
  private static method F(n: int): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => case n of
          0 => do return 1; end,
          _ => do return 2; end
        end case;
    end try;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(0)} {F(5)}");
  end Main;
end Program;
)BZL";

// ── ROW 3's PROGRAM — the direct spelling WITHOUT its `;` ───────────────────
//
// The same shape with the `;` after `end case` omitted. A.6 requires it
// (`CaseStmt ::= "case" Expression "of" CaseArm ("," CaseArm)* ","? "end"
// "case"? ";"`), so the program is REJECTED — but the diagnostic must name
// the CONSTRUCT and the missing terminator, not the retired expression
// spelling (which does not apply to a statement-position `case` in arm-body
// position).
const char* kDirectCaseArmBodyNoSemicolon = R"BZL(module Probe.NestedCaseDirectNoSemi;

choice Ev
  A, B;
end Ev;

public class Program
  private static method F(x: Ev, y: Ev): int
    case x of
      A => case y of
          A => do return 1; end,
          B => do return 2; end
        end case,
      B => do return 3; end
    end case;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(Ev.A, Ev.B)}");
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

}  // namespace

// ── ROW 1 ───────────────────────────────────────────────────────────────────
//
// The DIRECT spelling is ADMITTED and the program RUNS: the nested `case` is
// the first arm's body, and each call takes the arm it selects — so the
// three calls print "1 2 3" only if the nested case really ran.
//
// RED on the base (r30-c1): the program drew the retired-spelling diagnostic
// and never compiled.
// // per §19.2 (A.7 ArmBody, A.6 Statement)
BEZEL_TEST(parser_case_arm_body_direct_9970,
           direct_case_arm_body_is_admitted_and_runs_spec_19_2_a_7) {
    const auto r = runAot(kDirectCaseArmBody);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1 2 3\n"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ── ROW 2 ───────────────────────────────────────────────────────────────────
//
// The CATCH arm's direct `case` body — §31.2.2's "the same shape as a `case`
// arm body", and A.7's ArmBody alternative "valid only in a CaseStmt (A.6) or
// in a catch arm". The catch arm IS taken at runtime (the `try` body throws),
// so the two calls print "1 2" only if the catch arm's `case` body really
// ran.
//
// RED on the base: the program drew the retired-spelling diagnostic.
// // per §31.2.2 (A.7 ArmBody)
BEZEL_TEST(parser_case_arm_body_direct_9970,
           catch_arm_direct_case_body_is_admitted_and_runs_spec_31_2_2) {
    const auto r = runAot(kCatchArmCaseBody);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1 2\n"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ── ROW 3 ───────────────────────────────────────────────────────────────────
//
// The direct spelling WITHOUT the `;` A.6 requires is REJECTED — and the
// diagnostic names the CONSTRUCT and the missing terminator. The retired
// expression spelling does NOT apply to a statement-position `case` in
// arm-body position, so it must not appear.
//
// RED on the base: the one diagnostic was the retired-spelling note.
// // per A.6 (CaseStmt), §19.2 (A.7 ArmBody)
BEZEL_TEST(parser_case_arm_body_direct_9970,
           missing_semicolon_names_the_construct_not_the_retired_spelling) {
    const auto r = runAot(kDirectCaseArmBodyNoSemicolon);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // ONE diagnostic for the ONE cause — no cascade.
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});
    BEZEL_EXPECT_TRUE(
        captured.find("expected ';' after 'end' of case statement") !=
        std::string::npos);
    // The retired expression spelling must NOT be named.
    BEZEL_EXPECT_TRUE(captured.find("is the retired pre-v0.208 spelling") ==
                       std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "case statement"));
}
