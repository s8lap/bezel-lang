//! case: s14_5_9994
//! doc: spec
//! section: 14.5
//! title: a lambda written first still sees the binding of a later plain argument
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.5, 22.5
//! expect: run
//! output: 4
//!   72.5s
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe row2). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Phase 1 (argument-driven unification of the non-function arguments) runs before phase 2, so the lambda passed first by name still sees T.
module Conf;
// trace: Ext: x := 3 binds T := int in phase 1; the lambda v + 1 is int, so R := int; prints 4. Tri: a := 7L binds A := long, b := 2.5 binds B := double, c := "s" binds C := string; the lambda returns 7.ToString() + 2.5.ToString() + "s" = "7" + "2.5" + "s" = "72.5s".
extension string
  public method Ext<T, R>(x: T, f: (T) -> R): R
    return f(x);
  end Ext;
  public method Tri<A, B, C>(a: A, b: B, c: C, f: (A, B, C) -> string): string
    return f(a, b, c);
  end Tri;
end;

public class Program
  public static method Main()
    Console.WriteLine("k".Ext(f := lambda(v) => v + 1, x := 3).ToString());
    Console.WriteLine("k".Tri(f := lambda(p, q, r) => p.ToString() + q.ToString() + r, c := "s", b := 2.5, a := 7L));
  end Main;
end Program;
