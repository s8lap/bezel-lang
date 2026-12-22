//! case: s14_2_9739
//! doc: spec
//! section: 14.2
//! title: overloaded virtual generic methods over two Array element types dispatch to their own
//!   overrides
//! rule: A call of one instantiates the declaration the call names, and dispatch then reaches a
//!   body the call site need not see
//! cites: 14.2, 12.1, 22.6
//! expect: run
//! output: 11
//!   12
//! notes: Harvested from the rv-emitter-1 review (probe q_array).
module Conf;

public class B
  public constructor()
  end constructor;
  public virtual method Q<U>(e: U, a: Array<int>): int => 1;
  public virtual method Q<U>(e: U, a: Array<string>): int => 2;
end B;

public class C: B
  public constructor()
  end constructor;
  public override method Q<U>(e: U, a: Array<int>): int => 11;
  public override method Q<U>(e: U, a: Array<string>): int => 12;
end C;

public class Program
  public static method Main(): int
    var b: B := new C();
    var x: Array<int> := [1, 2];
    var y: Array<string> := ["a"];
    Console.WriteLine(b.Q<string>("s", x));
    Console.WriteLine(b.Q<string>("s", y));
    return 0;
  end Main;
end Program;
