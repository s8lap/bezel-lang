//! case: s14_1_9983
//! doc: spec
//! section: 14.1
//! title: type arguments follow a two-step generic chain that reorders them
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 12.8, 22.10
//! expect: run
//! output: 5 5000000000 7
//! issue: 3524
//! notes: Trace: C<int, long> reaches A<int, long>: x=5, y=5000000000, tail 7. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class A<X, Y>
  public x: X; public y: Y; public tail: int := 7;
  public constructor(a: X, b: Y) x := a; y := b; end constructor;
end A;
public class B<Y, X>(a: Y, b: X): A<Y, X>(a, b)
end B;
public class C<X, Y>: B<X, Y>
  public constructor(p: X, q: Y) base(p, q); end constructor;
end C;
public class Program
  public static method Main(): int
    using var c := new C<int, long>(5, 5000000000L);
    Console.WriteLine($"{c.x} {c.y} {c.tail}");
    return 0;
  end Main;
end Program;
