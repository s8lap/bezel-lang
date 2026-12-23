//! case: s14_1_9982
//! doc: spec
//! section: 14.1
//! title: a generic subclass may pass K? as the type argument of its generic base
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 3.6, 22.10
//! expect: run
//! output: 5 7
//! issue: 3524
//! notes: Trace: x is long? holding 5; tail keeps 7. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class A<T>
  public x: T; public tail: int := 7;
  public constructor(a: T) x := a; end constructor;
end A;
public class B<T>(a: T): A<T>(a)
end B;
public class C<K>: B<K?>
  public constructor(p: K?) base(p); end constructor;
end C;
public class Program
  public static method Main(): int
    using var c := new C<long>(5L);
    Console.WriteLine($"{c.x ?? 0L} {c.tail}");
    return 0;
  end Main;
end Program;
