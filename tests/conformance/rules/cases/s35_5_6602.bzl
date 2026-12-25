//! case: s35_5_6602
//! doc: spec
//! section: 35.5
//! title: an arm over a closed choice binds the closed instantiation's payload, three type parameters in scope
//! rule: A payload case is matched by a positional destructuring
//!   pattern `CaseName(slot, …)` with the case's exact payload
//!   arity — grammar A.7's existing destructuring production. All
//!   [§19.3](#sec-patterns) slot rules carry over: naked
//!   identifiers bind, `var x` binds explicitly, `_` discards per
//!   slot, per-slot `|` alternatives among binding-free members,
//!   nested patterns recurse.
//! cites: 35.5, 19.3, 35.3, 14.1
//! expect: run
//! stdout: 91q
//! issue: 11170
module Conf;
// trace: The arm A(x) is a positional destructuring pattern over the payload case G<int>.A(1), so the naked identifier x binds the payload (1); the method's own parameter z is 9 and the class's field F1 is "q": the program prints 91q.

public choice G<T>
  A(X: T),
  None;
end G;

public class Cq<T>
  public F1: T;
  public constructor(v: T) F1 := v; end constructor;
  public method Cm<U>(z: U, c: G<int>): string => (case c of A(x) => $"{z}{x}{F1}", _ => "n");
end Cq;

public class Program
  public static method Main()
    using var q := new Cq<string>("q");
    Console.WriteLine(q.Cm<int>(9, G<int>.A(1)));
  end Main;
end Program;
