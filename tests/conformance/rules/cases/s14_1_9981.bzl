//! case: s14_1_9981
//! doc: spec
//! section: 14.1
//! title: a generic subclass may pass Array<K> as the type argument of its generic base
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.10
//! expect: run
//! output: 2 7
//! issue: 3524
//! notes: Trace: x borrows xs, which has two items; tail keeps 7. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class A<T>
  public x: T; public tail: int := 7;
  public constructor(a: T) x := a; end constructor;
end A;
public class B<T>(a: T): A<T>(a)
end B;
public class C<K>: B<Array<K>>
  public constructor(p: Array<K>) base(p); end constructor;
end C;
public class Program
  public static method Main(): int
    using var xs := new Array<long>(); xs.Add(1L); xs.Add(2L);
    using var c := new C<long>(xs);
    Console.WriteLine($"{c.x.Count} {c.tail}");
    return 0;
  end Main;
end Program;
