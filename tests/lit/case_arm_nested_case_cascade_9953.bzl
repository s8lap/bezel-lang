// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %not %bezelc -c %s 2>&1 | grep -cE "^[^ ]*\.bzl:[0-9]+:[0-9]+: " | FileCheck --check-prefix=ONE %s
// RUN: %not %bezelc -c %s 2>&1 | FileCheck --check-prefix=NOCASCADE --allow-empty %s

// fix #9953 (§19.2 / §19.7, v0.361) — a nested STATEMENT-position `case` in a
// case-statement arm body drew ONE cause and 47 diagnostics.
//
// THE SHAPE (the issue's literal repro). The outer construct is the
// statement-position case (A.6 `CaseStmt ::= "case" Expression "of" CaseArm
// ("," CaseArm)* ","? "end" "case"? ";"`); the arm body of the first arm is
// another `case`.
//
// THE DEFECT (as #9953 found it). The arm body was read as an EXPRESSION
// unless it began with `do` or a statement-leading keyword, so the nested
// `case` reached the retired pre-v0.208 `end`-closed EXPRESSION spelling —
// which is rejected with ONE targeted diagnostic ("an expression-position
// `case … of … end` is the retired pre-v0.208 spelling") and then parsed FOR
// RECOVERY, so that the front-end sees a well-formed node. The recovery used
// the EXPRESSION-position arm parser, whose arm body is an expression only
// (§19.2: "in expression position it is a parenthesized, self-delimited atom
// — `(case … of …)`, expression-bodied arms only"). The nested construct here
// is the STATEMENT-position case, whose arms carry statement bodies — a
// `do … end` block (§19.2 / A.7 `ArmBody`) — so the recovery stopped at the
// FIRST arm, lost the construct's extent, and every token after it was re-read
// as the enclosing construct's body.
//
// MEASURED on the base (r30-c1): 47 diagnostic lines for this one file — the
// one right diagnostic, then "expected expression", "end label 'do' does not
// match the construct keyword 'case'", "expected member visibility …", and
// about thirty "expected top-level declaration …" lines to end of file. The
// same cause in the ergonomics-study program (t34-statemachine v2, the shape
// `Idle => case e of … end case,`) drew 215 lines.
//
// fix #9970 (§19.2, A.6, A.7 ArmBody, v0.361) — the nested `case` is no
// longer read as an expression at all. A.7's ArmBody is "Expression |
// Statement | "do" Statement* "end"", and A.6's Statement production includes
// `CaseStmt`, so a statement-position `case` IS a legal arm body — and the
// arm-body dispatch now reads it as one (the keyword is unambiguous: the
// EXPRESSION-position `case` is the parenthesized atom `(case … of …)`,
// §19.7, so a BARE `case` in arm-body position can only be the A.6
// statement). The nested construct is therefore consumed whole as a
// statement, and the retired spelling — with its recovery — is no longer
// reached from this shape.
//
// ⚠ SO THIS ROW NOW PINS A DIFFERENT DIAGNOSTIC. The program is still
// REJECTED — this file omits the `;` that A.6 requires after `end case` — but
// the one diagnostic is now the one that names the construct and the missing
// terminator ("expected ';' after 'end' of case statement", reported at the
// token that should have carried the `;`), not the retired-spelling note. The
// row still pins what it was written to pin: ONE cause, ONE diagnostic, and
// NO cascade. The retired spelling's own recovery (the #9953 fix) keeps its
// own coverage — a retired spelling in EXPRESSION position with a
// statement-bodied arm — see the lane's corpus candidates.
//
// WHAT THIS ROW PINS. The second RUN line is the COUNT: `grep -c` over the
// diagnostic shape prints the number of diagnostic lines and the pattern
// demands exactly `1`, so a regression to the cascade drops the count and this
// file goes red. A FileCheck directive alone would not: it matches the FIRST
// occurrence and moves past it. The count is positive by construction (the
// file is rejected), so `grep -c` exits 0 — a zero assertion would fail the
// pipeline for the wrong reason.
//
// The third RUN line is the NEGATIVE half: the cascade's own texts must not
// appear. It is not vacuous — the ONE count above proves the stream holds
// exactly one diagnostic line, so the absence is a real assertion about a
// known-populated stream.
//
// The admission surface is NOT what this row pins: the direct spelling WITH
// its `;` is admitted (fix #9970) and is covered by
// `tests/parser/case_arm_direct_statement_body_9970_test.cpp`.
//
// Spec §19.2 / A.6 / A.7 ArmBody, v0.361 — the nested `case` is an arm-body
// STATEMENT here, and this program omits the `;` A.6 requires after
// `end case`.
module Probe.NestedCase;

choice Ev
  A, B;
end Ev;

public class Program
  private static method F(x: Ev, y: Ev): int
    case x of
      A => case y of
      // CHECK: :[[@LINE+3]]:17: expected ';' after 'end' of case statement
          A => do return 1; end,
          B => do return 2; end
        end case,
      B => do return 3; end
    end case;
  end F;

  public static method Main()
    Console.WriteLine($"{F(Ev.A, Ev.B)}");
  end Main;
end Program;

// ============================== THE COUNT ===================================
//
// ONE: 1

// ========================= THE NEGATIVE HALF ================================
//
// NOCASCADE-NOT: expected top-level declaration
// NOCASCADE-NOT: expected member visibility
// NOCASCADE-NOT: end label 'do' does not match the construct keyword
// NOCASCADE-NOT: expected 'end' to close case statement
