//! case: s14_5_9993
//! doc: spec
//! section: 14.5
//! title: a lambda parameter takes the type bound from an earlier argument
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.5, 27.4
//! expect: run
//! output: 4
//!   2
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe row1). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Rejecting twin: s14_5_9990.
module Conf;
// trace: line 1: 3 binds T := int, v is int, v + 1 is int so R := int, f(3) = 4. line 2: "hi" binds T := string, v.Length is int, R := int, f("hi") = 2. Prints 4 then 2.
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
    Console.WriteLine("k".Ext(3, lambda(v) => v + 1).ToString());
    Console.WriteLine("k".Ext("hi", lambda(v) => v.Length).ToString());
  end Main;
end Program;
