//! case: s14_2_9738
//! doc: spec
//! section: 14.2
//! title: overloaded virtual generic methods over two function types dispatch to their own
//!   overrides
//! rule: A call of one instantiates the declaration the call names, and dispatch then reaches a
//!   body the call site need not see
//! cites: 14.2, 12.1, 22.6
//! expect: run
//! output: 11
//!   12
//! notes: Harvested from the rv-emitter-1 review (probe q_fn).
module Conf;

public class B
  public constructor()
  end constructor;
  public virtual method Q<U>(e: U, a: (int) -> int): int => 1;
  public virtual method Q<U>(e: U, a: (string) -> int): int => 2;
end B;

public class C: B
  public constructor()
  end constructor;
  public override method Q<U>(e: U, a: (int) -> int): int => 11;
  public override method Q<U>(e: U, a: (string) -> int): int => 12;
end C;

public class Program
  public static method Main(): int
    var b: B := new C();
    var x: (int) -> int := lambda(n) => n;
    var y: (string) -> int := lambda(n) => 7;
    Console.WriteLine(b.Q<string>("s", x));
    Console.WriteLine(b.Q<string>("s", y));
    return 0;
  end Main;
end Program;
