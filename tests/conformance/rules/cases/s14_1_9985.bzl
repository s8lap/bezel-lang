//! case: s14_1_9985
//! doc: spec
//! section: 14.1
//! title: field initializers of a generic base follow the clause type argument
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.8
//! expect: run
//! output: 0 0 nil 0 long nil 0 string
//! issue: 3524
//! notes: Trace: q is null (T?), arr is empty and xs is 0 at both instantiations. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class B<T>
  public q: T? := null; public xs: int := 0; public owned arr: Array<T> := new Array<T>();
  public it: T;
  public constructor(v: T) it := v; end constructor;
end B;
public class C1(v: long): B<long>(v) end C1;
public class C2<U>(v: U): B<U>(v) end C2;
public class Program
  public static method Main(): int
    using var a := new C1(5L); using var b := new C2<string>("s");
    Console.WriteLine($"{a.q ?? 0L} {a.arr.Count} nil {a.xs} long {b.q ?? "nil"} {b.arr.Count} string");
    return 0;
  end Main;
end Program;
