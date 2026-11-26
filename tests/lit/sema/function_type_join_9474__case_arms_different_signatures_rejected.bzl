// Regression row for #9474 — PIN row (ACCEPTED pre-fix, REJECTED post-fix).
//
// The `case` spelling of the §20 common-type join: two arms whose FUNCTION
// types have DIFFERENT signatures.
//
// §20 (v0.360): "the common type of branch types A and B is whichever of the
// two the other implicitly converts into"; §19 *Expression-position type*
// (v0.360) applies that rule to a `case` expression's arm-body types. §5.1
// (v0.360) routes a function-typed value through §27.1.1's narrow variance
// rule, and §27.1.1 (v0.360) makes a PRIMITIVE parameter slot invariant —
// so `(int) -> int` and `(string) -> int` do not convert into one another and
// the arms have no common type.
//
// Pre-fix, `ExprTC::commonTypeOf` treated any two function types as
// convertible ("conservatively treat same-kind as compatible"), so the join
// took the FIRST arm's type and a call through the joined value
// type-checked against the WRONG signature.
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
    var a := (case k of 0 => h.F, 1 => h.H, _ => null);
    if a <> null then Console.WriteLine(a(1)); end if;
    return 0;
  end Main;
end Program;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: the arms of a `case` expression have no common type
// CHECK-SAME: neither function type converts into the other
// CHECK-SAME: (§20, §27.1.1)
