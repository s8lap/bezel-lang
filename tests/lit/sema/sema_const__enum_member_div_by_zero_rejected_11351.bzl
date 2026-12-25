// fix #11351 (§10.2 / §17.14, v0.376): an enum member's value that is NOT a
// compile-time constant is a compile error at the declaration — never the
// §10.2 implicit number.
//
// §10.2: "Values must be compile-time constants (§17.14) of the underlying
// type." §17.14: an evaluation fault — division or `mod` by zero — "is a
// compile error at the constant expression, never a deferred runtime fault".
//
// The base read such a member's value as the auto-increment continuation
// with NO diagnostic, so `A := 5 / 0` compiled and the member was 0.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M;
import System;
public enum E
  A := 5 / 0,
  B := 1;
end E;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: enum member `A` initializer contains a division or modulo by zero — an evaluation fault is a compile error at the constant expression, never a deferred runtime fault (§17.14)
