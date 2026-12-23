//! case: s14_1_9987
//! doc: spec
//! section: 14.1
//! title: a recursive constructor of a generic base runs at the clause argument type
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 22.10
//! expect: run
//! output: 3 x 2
//! issue: 3524
//! notes: Trace: D builds depth 3, H<string> depth 2; next holds the same string x. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class B<T>
  public it: T; public owned next: B<T>?; public depth: int;
  public constructor(v: T, k: int) it := v; depth := k; if k > 0 then next := new B<T>(v, k - 1); else next := null; end if; end constructor;
end B;
public class D(v: string): B<string>(v, 3) end D;
public class H<U>: B<U>
  public constructor(v: U) base(v, 2); end constructor;
end H;
public class Program
  public static method Main(): int
    using var a := new D("x"); using var b := new H<string>("y");
    var n := a.next; if n <> null then Console.WriteLine($"{a.depth} {n.it} {b.depth}"); end if;
    return 0;
  end Main;
end Program;
