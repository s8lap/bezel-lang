//! case: s22_4_8802
//! doc: spec
//! section: 22.4
//! title: an inline out var placed before the array argument still takes T
//!   from that argument
//! rule: Its type is inferred from the method's `out` parameter declaration
//! cites: 22.4, 14.5
//! expect: run
//! stdout: ann
//! issue: 8702
//! notes: Harvested from the rev-m12 review (corpus-candidates,
//!   o11_out_first_inline_out_var).
module Conf;
// trace: Argument order is irrelevant to unification: xs binds T := Box, the out var contributes nothing and has type Box. TryFirstOut1 assigns r := xs[0] (ann) and returns true.

public class Box
  public Name: string;
  public constructor(n: string)
    this.Name := n;
  end constructor;
end Box;
public static class Seq
  public static method TryFirst<T>(xs: Array<T>, out r: T): bool
    r := xs[0];
    return true;
  end TryFirst;
  public static method TryFirstOut1<T>(out r: T, xs: Array<T>): bool
    r := xs[0];
    return true;
  end TryFirstOut1;
end Seq;
public class Program
  public static method Main()
    var xs: Array<Box> := [new Box("ann")];
    if Seq.TryFirstOut1(out var r, xs) then
      Console.WriteLine(r.Name);
    end if;
  end Main;
end Program;
