//! case: s28_7_0014
//! doc: spec
//! section: 28.7
//! title: a use through an alias of a field borrow after the field is overwritten
//! rule: A use of the borrow ... is a compile error where every source the borrow has on every path to the use is ended
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: reject
//! diagnostic: `d`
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

public class Program
  public static method Main()
    using var a := new R();
    var b := a.f!;
    var d := b;
    a.f := new Q();
    Console.WriteLine(d.N);
  end Main;
end Program;
