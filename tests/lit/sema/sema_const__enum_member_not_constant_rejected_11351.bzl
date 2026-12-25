// fix #11351 (§10.2 / §17.14, v0.376): an enum member's value that is not a
// compile-time constant is a compile error at the declaration.
//
// §10.2: "Values must be compile-time constants (§17.14) of the underlying
// type." The base read such a member's value as the §10.2 auto-increment
// continuation with NO diagnostic, so the member silently took the implicit
// number.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M;
import System;
public enum E
  A := C.Compute(),
  B := 1;
end E;
class C
  public static method Compute(): int => 3;
  public static method Main(): int
    return 0;
  end Main;
end C;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: enum member `A` must be initialized with a compile-time-constant expression — a literal, an operation on constants, or a reference to another const or enum constant (§10.2 / §17.14)
