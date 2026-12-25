// fix #11351 (§10.2 / §17.14, v0.377): an enum member's explicit value that
// is a constant expression but NOT a literal is honoured — and it takes the
// value of the constant it NAMES, the value that constant's own readers see.
//
// §10.2: "Values must be compile-time constants (§17.14) of the underlying
// type." §17.14 lists the constant expressions: an integer literal; a
// reference to a constant; a unary or binary operation over constants; and
// the `(if c then a else b)` whose condition and branches are constants.
//
// The value was folded from the untyped AST by a folder that admits integer
// literals and arithmetic over them only, so `(if true then 3 else 4)`,
// `BK.G` all failed to fold and the member silently took the
// §10.2 implicit number.
//
// The EXEC row is the pin: the base compiled this program and printed the
// implicit numbers (0 1 2 6 ...), so a clean-compile check alone would be
// green on the base and pin nothing.
//
// Clean-compile ACCEPT: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s
// RUN: %bezelc -o %t.exe %s
// RUN: %t.exe | FileCheck --check-prefix=EXEC %s

module M;
import System;
public class BK
  public const G: int := 7;
end BK;
public class Base
  public const H: int := 11;
end Base;
public class Derived : Base
end Derived;
public class K
  public const W: int := (if true then 13 else 14);
end K;
public enum E
  A := (if true then 3 else 4),
  B := BK.G,
  C := 17,
  D := 2 * 3 + 1,
  F := K.W,
  G := Derived.H,
  H := 'a',
  I := 5;
end E;
public class P
  public static method Main(): int
    Console.WriteLine($"{int(E.A)} {int(E.B)} {int(E.C)} {int(E.D)} {int(E.F)} {int(E.G)} {int(E.H)} {int(E.I)}");
    return 0;
  end Main;
end P;

// NODIAG-NOT: error
// NODIAG-NOT: §

// EXEC: 3 7 17 7 13 11 97 5
