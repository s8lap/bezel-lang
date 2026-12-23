//! case: s14_1_9984
//! doc: spec
//! section: 14.1
//! title: a generic subclass may pass Two<K> as the type argument of its generic base
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.10, 12.8
//! expect: run
//! output: 5 6 7
//! issue: 3524
//! notes: Trace: c.x is a Two<long> holding 5 and 6; tail keeps 7. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public record Two<T>(X: T, Y: T);
public class A<T>
  public x: T; public tail: int := 7;
  public constructor(a: T) x := a; end constructor;
end A;
public class B<T>(a: T): A<T>(a)
end B;
public class C<K>: B<Two<K>>
  public constructor(p: K, q: K) base(new Two<K>(p, q)); end constructor;
end C;
public class Program
  public static method Main(): int
    using var c := new C<long>(5L, 6L);
    Console.WriteLine($"{c.x.X} {c.x.Y} {c.tail}");
    return 0;
  end Main;
end Program;
