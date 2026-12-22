//! case: s28_3_9_0108
//! doc: spec
//! section: 28.3.9
//! title: a move out of the field directly into a transfer is frozen
//! rule: In a transfer's position it is a transfer of a hidden local
//! cites: 28.3.9, 28.3.1, 28.8.1, 30.14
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
  static method W(owned q: Q?)
    Console.WriteLine("w");
    q?.Dispose();
  end W;

  public static method Main()
    using var a := new R();
    var b := a.f!;
    using var t := Domain.Spawn(W, move a.f);
    Console.WriteLine(b.N);
  end Main;
end Program;
