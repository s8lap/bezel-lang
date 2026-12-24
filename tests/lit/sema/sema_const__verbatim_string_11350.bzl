// fix #11350 (§17.14 / §18.6 / §22.12, v0.376): a VERBATIM string is a
// string LITERAL, so it is admitted as a const initializer.
//
// §18.6: the `@` prefix suppresses escape processing — the expression is a
// literal, not a different kind of expression. §17.14 admits "string
// literals" as constant expressions, and §22.12 admits "a literal, an
// operation on constants, or a reference to another const or enum constant"
// as a const initializer.
//
// The check that refused it was `ExprTC::isConstInitExpr` — its literal arm
// listed `ast::StringLiteralExpr` but not `ast::VerbatimStringExpr`.
//
// Clean-compile ACCEPT: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
import System;
public class K
  public const A: string := @"a\b";
  public const B: string := @"x";
  public const C: string := B;
  public static method M(x: string := @"d\e"): int
    return 0;
  end M;
end K;

// NODIAG-NOT: error
// NODIAG-NOT: §
