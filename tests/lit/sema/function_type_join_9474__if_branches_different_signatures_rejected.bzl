// Regression row for #9474 — PIN row (ACCEPTED pre-fix, REJECTED post-fix).
//
// The `if` spelling of the §20 common-type join: two branches whose FUNCTION
// types have DIFFERENT signatures. This is the issue's own repro.
//
// §20 (v0.360): "Both branches must have a common type. **The common type:**
// the common type of branch types A and B is whichever of the two the other
// implicitly converts into ... If neither converts into the other, the
// expression is a compile error directing to an explicit conversion or
// upcast"; §5.1 (v0.360) routes a function-typed value through §27.1.1's
// narrow variance rule, and §27.1.1 (v0.360) makes a PRIMITIVE parameter
// slot invariant — so `(int) -> int` and `(string) -> int` do not convert into
// one another.
//
// Pre-fix, `ExprTC::commonTypeOf` treated any two function types as
// convertible ("conservatively treat same-kind as compatible"), so the join
// took the FIRST branch's type and `a(1)` — an `int` — was dispatched to the
// `(string) -> int` closure (the program printed `7`).
//
// The diagnostic names the rule that decides the join (§27.1.1) alongside the
// §20 rule that asks for it.

// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M;
public class Holder
  public F: (int) -> int;
  public H: (string) -> int;
  public constructor()
    F := lambda(x: int): int => x + 100;
    H := lambda(s: string): int => 7;
  end constructor;
end Holder;
public class Program
  public static method Main(): int
    var k := 1;
    var h := new Holder();
    var a := (if k = 0 then h.F else h.H);
    Console.WriteLine(a(1));
    return 0;
  end Main;
end Program;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: the two branches of an `if` expression have no common type
// CHECK-SAME: neither function type converts into the other
// CHECK-SAME: (§20, §27.1.1)
