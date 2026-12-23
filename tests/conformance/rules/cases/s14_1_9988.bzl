//! case: s14_1_9988
//! doc: spec
//! section: 14.1
//! title: base() and this() chains into a generic base with a primary constructor keep the argument type
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.10, 12.8
//! expect: run
//! output: a 5 | b 5 | c 9 | a 5
//! issue: 3524
//! notes: Trace: B<T>(p, n) with this(q, 5); C3 passes 9, the others 5. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class B<T>(p: T, n: int)
  public it: T := p; public k: int := n;
  public constructor(q: T) this(q, 5); end constructor;
end B;
public class C1(v: string): B<string>(v) end C1;
public class C2<U>(v: U): B<U>(v) end C2;
public class C3<U>(v: U): B<U>(v, 9) end C3;
public class H<U>: B<U>
  public constructor(v: U) base(v); end constructor;
end H;
public class Program
  public static method Main(): int
    using var a := new C1("a"); using var b := new C2<string>("b"); using var c := new C3<string>("c"); using var d := new H<string>("a");
    Console.WriteLine($"{a.it} {a.k} | {b.it} {b.k} | {c.it} {c.k} | {d.it} {d.k}");
    return 0;
  end Main;
end Program;
