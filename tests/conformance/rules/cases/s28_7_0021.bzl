//! case: s28_7_0021
//! doc: spec
//! section: 28.7
//! title: an end on both branches of an if is an end on every path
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

public class Program
  static method Drop(x: bool)
    using var a := new R();
    var b := a.f!;
    var c := move a.f;
    if x then
      c?.Dispose();
    else
      _ := c;
    end;
    Console.WriteLine(b.N);
  end Drop;

  public static method Main()
    Drop(true);
  end Main;
end Program;
