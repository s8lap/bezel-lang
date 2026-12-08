//! case: s14_5_8801
//! doc: spec
//! section: 14.5
//! title: an argument reaching no Array instantiation makes a lone generic
//!   candidate inapplicable
//! rule: an argument whose type reaches no instantiation of `G` makes the
//!   candidate inapplicable
//! cites: 14.5, 22.6
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 8702
//! notes: Harvested from the rev-m12 review (corpus-candidates,
//!   o14_lone_generic_unrelated_arg).
module Conf;
// trace: y: Box reaches no instantiation of Array<T>, so by 14.5 the only candidate is inapplicable and the call, having no other candidate, has no applicable method and is rejected.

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
    var y: Box := new Box("z");
    if Seq.TryFirst(y, out var r) then
      Console.WriteLine("x");
    end if;
  end Main;
end Program;
