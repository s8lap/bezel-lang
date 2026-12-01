// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %not %bezelc -c %s 2>&1 | grep -cE "^[^ ]*\.bzl:[0-9]+:[0-9]+: " | FileCheck --check-prefix=ONE %s
// RUN: %not %bezelc -c %s 2>&1 | FileCheck --check-prefix=NOCASCADE --allow-empty %s

// fix #9958 (§19.2, v0.361) — a `return` as a statement-case arm body is
// reported at the FOLLOWING `end`, not at the arm.
//
// THE SHAPE (the issue's literal repro). The last arm's body is a `return`
// statement with no terminating `;`. §19.2: "A single statement (e.g. `=> _x
// := y;`, `=> return;`, `=> throw new ArgumentException("nope");`). Valid in
// statement-position `case` only. The statement's terminating `;` ends the
// arm body, and the arm separator `,` follows."
//
// THE DEFECT. The statement parsers report a missing `;` at the token that
// SHOULD have carried it — the token AFTER the statement. That is the right
// place for a statement in a statement list, but for an arm body it is the
// construct's `end`: the diagnostic landed on line 8 while the mistake was on
// line 7, and the author searched the wrong lines. MEASURED on the base
// (r30-c1): `8:5: expected ';' after return statement` for a mistake at 7:12.
//
// AFTER THE FIX the missing `;` is reported AT THE ARM, and the message names
// the construct and the two sanctioned arm-body shapes (§19.2: "An
// expression", "A single statement", "A `do … end` block").
//
// ⚠ THE ADMISSION SURFACE IS UNCHANGED: the file is still REJECTED, with one
// diagnostic. The ordinary statement form is untouched — a `return` missing
// its `;` in a method body still reads "expected ';' after return statement"
// at the token where the `;` belongs (pinned by the four lit rows that carry
// that needle: `end_label_generic_unclosed_lt_4347.bzl`,
// `extension_polymorphic_unclosed_paren_4257.bzl`,
// `parseinheritance_arglist_unclosed_paren_4343.bzl`,
// `primary_ctor_inherit_arglist_unclosed_paren_4341.bzl`).
//
// The second RUN line is the COUNT: `grep -c` over the diagnostic shape prints
// the number of diagnostic lines and the pattern demands exactly `1`. The
// count is positive by construction (the file is rejected), so `grep -c`
// exits 0 — a zero assertion would fail the pipeline for the wrong reason.
//
// The third RUN line is the NEGATIVE half: the OLD wording (the one that
// named the statement but not the arm) must not appear. It is not vacuous —
// the ONE count above proves the stream holds exactly one diagnostic line.

// Spec §19.2, v0.361 — the arm body is a single statement, and the
// statement's terminating `;` ends the arm body.
module Probe.ReturnArm;

public class Program
  private static method F(n: int): int
    case n of
      1 => Console.WriteLine("one"),
      _ => return 2
      // CHECK: :[[@LINE-1]]:12: expected ';' after the arm-body statement
      // CHECK-SAME: an arm body that is a statement ends with the statement's `;`
      // CHECK-SAME: the other arm-body form is a `do … end` block
      // CHECK-SAME: (§19.2, A.7 ArmBody)
    end;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;

// ============================== THE COUNT ===================================
//
// ONE: 1

// ========================= THE NEGATIVE HALF ================================
//
// NOCASCADE-NOT: expected ';' after return statement
