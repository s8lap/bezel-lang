//! case: s14_1_9979
//! doc: spec
//! section: 14.1
//! title: a clause that swaps two type parameters gives each base field its own type
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.10
//! expect: run
//! output: hi 5000000000 7
//! issue: 3524
//! notes: Trace: B<long, string> extends A<string, long>: x is the string, y the long. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class A<X, Y>
  public x: X; public y: Y; public tail: int := 7;
  public constructor(a: X, b: Y) x := a; y := b; end constructor;
end A;
public class B<X, Y>(a: Y, b: X): A<Y, X>(a, b)
end B;
public class Program
  public static method Main(): int
    using var c := new B<long, string>("h" + "i", 5000000000L);
    Console.WriteLine($"{c.x} {c.y} {c.tail}");
    return 0;
  end Main;
end Program;
