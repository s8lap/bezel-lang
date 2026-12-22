//! case: s28_3_9_0111
//! doc: spec
//! section: 28.3.9
//! title: a borrow read from the field after the move is a borrow of the replacement
//! rule: or to read the field again after the `move`
//! cites: 28.3.9, 28.3.1, 28.8.1, 30.14
//! expect: run
//! stdout: w
//!   1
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
  static method W(owned q: Q?)
    Console.WriteLine("w");
    q?.Dispose();
  end W;

  public static method Main()
    using var a := new R();
    var c := move a.f;
    a.f := new Q();
    var b := a.f!;
    using var t := Domain.Spawn(W, move c);
    t.Wait();
    Console.WriteLine(b.N);
  end Main;
end Program;
