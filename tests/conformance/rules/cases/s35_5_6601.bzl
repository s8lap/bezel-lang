//! case: s35_5_6601
//! doc: spec
//! section: 35.5
//! title: an arm over a closed choice binds the closed instantiation's payload, not the body's type parameter
//! rule: A payload case is matched by a positional destructuring
//!   pattern `CaseName(slot, …)` with the case's exact payload
//!   arity — grammar A.7's existing destructuring production. All
//!   [§19.3](#sec-patterns) slot rules carry over: naked
//!   identifiers bind, `var x` binds explicitly, `_` discards per
//!   slot, per-slot `|` alternatives among binding-free members,
//!   nested patterns recurse.
//! cites: 35.5, 19.3, 35.3, 14.1
//! expect: run
//! stdout: q9
//! issue: 11170
module Conf;
// trace: The arm A(d) is a positional destructuring pattern over the payload case G<int>.A(9), so the naked identifier d binds the payload (9); the body's own parameter z is "q": the program prints q9.

public choice G<T>
  A(X: T),
  None;
end G;

public class F
  public static method Mk<T>(z: T): string
    var c := G<int>.A(9);
    return (case c of A(d) => $"{z}{d}", _ => "n");
  end Mk;
end F;

public class Program
  public static method Main()
    Console.WriteLine(F.Mk<string>("q"));
  end Main;
end Program;
