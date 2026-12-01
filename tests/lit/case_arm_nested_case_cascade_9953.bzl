// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %not %bezelc -c %s 2>&1 | grep -cE "^[^ ]*\.bzl:[0-9]+:[0-9]+: " | FileCheck --check-prefix=ONE %s
// RUN: %not %bezelc -c %s 2>&1 | FileCheck --check-prefix=NOCASCADE --allow-empty %s

// fix #9953 (§19.2 / §19.7, v0.361) — a nested STATEMENT-position `case` in a
// case-statement arm body drew ONE cause and 47 diagnostics.
//
// THE SHAPE (the issue's literal repro). The outer construct is the
// statement-position case (A.6 `CaseStmt ::= "case" Expression "of" CaseArm
// ("," CaseArm)* ","? "end" "case"? ";"`); the arm body of the first arm is
// another `case` — the retired pre-v0.208 `end`-closed spelling reached
// expression position, because the arm body is read as an expression unless it
// begins with `do` or a statement-leading keyword.
//
// THE DEFECT. The retired spelling is rejected with ONE targeted diagnostic —
// "an expression-position `case … of … end` is the retired pre-v0.208 spelling"
// — and the old form is then parsed FOR RECOVERY, so that the front-end sees a
// well-formed node. The recovery used the EXPRESSION-position arm parser,
// whose arm body is an expression only (§19.2: "in expression position it is a
// parenthesized, self-delimited atom — `(case … of …)`, expression-bodied arms
// only"). The nested construct here is the STATEMENT-position case, whose arms
// carry statement bodies — a `do … end` block (§19.2 / A.7 `ArmBody`) — so the
// recovery stopped at the FIRST arm, lost the construct's extent, and every
// token after it was re-read as the enclosing construct's body.
//
// MEASURED on the base (r30-c1): 47 diagnostic lines for this one file — the
// one right diagnostic, then "expected expression", "end label 'do' does not
// match the construct keyword 'case'", "expected member visibility …", and
// about thirty "expected top-level declaration …" lines to end of file. The
// same cause in the ergonomics-study program (t34-statemachine v2, the shape
// `Idle => case e of … end case,`) drew 215 lines.
//
// AFTER THE FIX: the retired spelling's recovery reads the arms with the
// STATEMENT-position arm parser, which admits every arm body A.7 lists, so the
// nested construct is consumed whole and the parser resumes at the matching
// `end case` instead of at end of file. ONE diagnostic, at the nested `case`.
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
// ⚠ THE ADMISSION SURFACE IS UNCHANGED. The file is still REJECTED, with the
// same one diagnostic at the same place: this row pins the CASCADE, not the
// verdict. The nested statement-position case as a DIRECT arm body is a
// separate question (A.7 `ArmBody ::= Statement` admits it; the statement
// position's `;` is what the issue's repro omits) and is NOT decided here.

// Spec §19.2 / §19.7, v0.361 — the arm body of the statement-position case is
// read as an expression here, so the nested `case` reaches the retired
// pre-v0.208 expression spelling.
module Probe.NestedCase;

choice Ev
  A, B;
end Ev;

public class Program
  private static method F(x: Ev, y: Ev): int
    case x of
      A => case y of
      // CHECK: :[[@LINE-1]]:{{[0-9]+}}: an expression-position
      // CHECK-SAME: is the retired pre-v0.208 spelling
      // CHECK-SAME: (§19.1/§19.7, v0.208)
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
