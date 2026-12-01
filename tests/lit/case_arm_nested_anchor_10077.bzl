// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %not %bezelc -c %s 2>&1 | grep -cE "^[^ ]*\.bzl:[0-9]+:[0-9]+: " | FileCheck --check-prefix=ONE %s

// fix #10077 (§19.2, v0.361) — a statement-case arm body that CONTAINS a
// nested `case`/`catch` arm loses the arm anchor, so the arm body's own
// missing `;` is reported at the construct's `end`, not AT THE ARM.
//
// THE SHAPE (the issue's literal repro). The outer arm's body is an `if`
// statement whose terminating `;` is missing, and that statement CONTAINS a
// nested `case` with its own statement-bodied arm.
//
// THE DEFECT. #9958 gave the arm body an ANCHOR — §19.2: "A single
// statement (e.g. `=> _x := y;`, `=> return;`, `=> throw new
// ArgumentException("nope");`). Valid in *statement-position* `case` only.
// The statement's terminating `;` ends the arm body, and the arm separator `,`
// follows", so the missing `;` is a mistake AT THE ARM. The arm parser sets
// that anchor before parsing the arm body's statement — and the NESTED arm
// parse inside that statement set the anchor for ITSELF, taking the outer
// arm's anchor with it. The outer arm body's own missing `;` then fell back
// to the ORDINARY location — the token after the statement, i.e. the
// construct's `end`. MEASURED on the base (r30-c1): this repro drew
//   10:12: expected ';' after 'end' of case statement
//   11:5: expected ';' after 'end' of 'if'
// for a mistake at 6:12 — the same mistake in the UN-NESTED shape is
// reported AT THE ARM, so one mistake was reported in two different places.
//
// AFTER THE FIX the outer arm body's missing `;` is reported AT THE ARM
// (6:12). The nested `case` statement's OWN missing `;` is unchanged at
// 10:12: a NESTED statement's own missing `;` is not the arm body's.
//
// ⚠ THE ADMISSION SURFACE IS UNCHANGED: the file is still REJECTED, with two
// diagnostics — one per cause.
//
// The second RUN line is the COUNT: `grep -c` over the diagnostic shape
// prints the number of diagnostic lines and the pattern demands exactly `2`.
//
// The CHECK lines carry ABSOLUTE line numbers, not `[[@LINE-N]]`: the two
// diagnostics are reported in the COMPILER'S order (the nested statement's
// first, then the outer arm's), which is not the source order, so an
// `@LINE`-relative directive could not name both.

module Probe.NestedArm;

public class Program
  private static method F(n: int): int
    case n of
      _ => if n > 0 then
             case n of
               _ => return 1;
             end
           end if
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;

// ============================== THE COUNT ===================================
//
// ONE: 2

// ============================ THE DIAGNOSTICS ===============================
//
// CHECK: :51:12: expected ';' after 'end' of case statement
// CHECK: :47:12: expected ';' after the arm-body statement
// CHECK-SAME: an arm body that is a statement ends with the statement's `;`
// CHECK-SAME: the other arm-body form is a `do … end` block
// CHECK-SAME: (§19.2, A.7 ArmBody)
