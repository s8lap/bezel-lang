//! case: s12_3_9990
//! doc: spec
//! section: 12.3
//! title: a property override in a generic subclass is reached through the generic base
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 12.3, 23.1, 14.1
//! expect: run
//! output: zz 7 k 5 5000000000 5
//! issue: 3524
//! notes: Trace: b.Pp sets v to zz; Q and R<long> keep their own values. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;

public class VB<T>
  public v: T; public tail: int := 7;
  public constructor(x: T) v := x; end constructor;
  public virtual property Pp: T get => v; set => v := value; end Pp;
end VB;
public class E<V>: VB<V>
  public constructor(x: V) base(x); end constructor;
  public override property Pp: V get => v; set => v := value; end Pp;
end E;
public class R<T>
  public pad: byte := 1; public it: T; public t: int := 5;
  public constructor(x: T) it := x; end constructor;
end R;
public class Q(x: string): R<string>(x) end Q;
public class Program
  public static method Main(): int
    using var e := new E<string>("a"); var b: VB<string> := e;
    b.Pp := "zz"; using var q := new Q("k"); using var r := new R<long>(5000000000L);
    Console.WriteLine($"{e.v} {e.tail} {q.it} {q.t} {r.it} {r.t}");
    return 0;
  end Main;
end Program;
