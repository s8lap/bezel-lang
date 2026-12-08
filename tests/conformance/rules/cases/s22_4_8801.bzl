//! case: s22_4_8801
//! doc: spec
//! section: 22.4
//! title: an inline out var at a generic out parameter takes T from the array
//!   argument
//! rule: Its type is inferred from the method's `out` parameter declaration
//! cites: 22.4, 14.5
//! expect: run
//! stdout: ann
//! issue: 8702
//! notes: Harvested from the rev-m12 review (corpus-candidates,
//!   o01_inline_out_var_generic_out_T).
module Conf;
// trace: Phase 1 binds T := Box from xs: Array<Box> against xs: Array<T>; the out var binds nothing and takes its type Box from the out parameter declaration (22.4). TryFirst assigns r := xs[0] and returns true, so the branch runs and prints the first element name, ann.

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
    var xs: Array<Box> := [new Box("ann"), new Box("cho")];
    if Seq.TryFirst(xs, out var r) then
      Console.WriteLine(r.Name);
    end if;
  end Main;
end Program;
