//! case: s28_7_0020
//! doc: spec
//! section: 28.7
//! title: a use of a borrow read through two owned fields after the inner field is overwritten
//! rule: A use of the borrow ... is a compile error where every source the borrow has on every path to the use is ended
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: reject
//! diagnostic: `b`
//! issue: 7434
module Conf;

public sealed class Q
  public N: int := 1;
end Q;

public sealed class R
  public owned f: Q? := new Q();
  public property F: Q => f!;
  public method Take(): owned Q? => move f;
end R;

public sealed class Outer
  public owned g: R? := new R();
end Outer;

public class Program
  public static method Main()
    using var o := new Outer();
    var b := o.g!.f!;
    o.g!.f := new Q();
    Console.WriteLine(b.N);
  end Main;
end Program;
