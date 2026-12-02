//! case: s14_5_9990
//! doc: spec
//! section: 14.5
//! title: a lambda body that contradicts the type bound from an earlier argument is rejected
//! rule: the bindings established so far are substituted into its parameter's function type; if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: lambda
//! issue: 10074
//! notes: Harvested from the rev-c47 (#10074) review (probe a_reject_body). Spec-decided; verdict traced from 14.5 v0.361, not from a compiler run. Accepting twin: s14_5_9993 (same extension, a body that fits T).
module Conf;
// trace: the argument 3 binds T := int in phase 1; the lambda parameter v then takes int, and v.Length has no meaning on int, so the body is an error.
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
    Console.WriteLine("k".Ext(3, lambda(v) => v.Length).ToString());
  end Main;
end Program;
