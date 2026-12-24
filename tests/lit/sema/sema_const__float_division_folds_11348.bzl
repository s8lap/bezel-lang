// fix #11348 (§17.14 / §6.3 / §6.4, v0.376): a const initializer whose
// constant expression DIVIDES is admitted when the division has no fault.
//
// §6.3: "Division by zero produces `±Infinity` or `NaN`. No exception is
// raised" — a binary-float division, so `1.0 / 0.0` is a constant expression
// whose value is `Infinity` and `0.0 / 0.0` is `NaN`.
// §6.4: a `decimal` division by zero raises `DivideByZeroException` — a
// fault, and §17.14 makes an evaluation fault a COMPILE ERROR at the
// constant expression.
//
// The probe that refused these programs was `sema::containsConstDivByZero` —
// an AST-only, INTEGER-only walk, so a `float`/`double`/`decimal` divisor
// (which does not fold as an integer) was read as "the divisor is zero".
//
// Clean-compile ACCEPT: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
import System;
public class K
  public const A: double := 1.0 / 0.0;
  public const B: double := 0.0 / 0.0;
  public const C: double := 1.0 / 3.0;
  public const D: float := 1.0f / 3.0f;
  public const E: decimal := 1m / 3m;
  public const F: decimal := 7m mod 2m;
end K;

// NODIAG-NOT: error
// NODIAG-NOT: §
