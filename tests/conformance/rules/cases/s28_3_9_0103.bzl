//! case: s28_3_9_0103
//! doc: spec
//! section: 28.3.9
//! title: an alias of the borrow is frozen too
//! rule: Paths go wherever sources go: into a re-borrow
//! cites: 28.3.9, 28.3.1, 28.8.1, 30.14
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
  static method W(owned q: Q?)
    Console.WriteLine("w");
    q?.Dispose();
  end W;

  public static method Main()
    using var a := new R();
    var b := a.f!;
    var d := b;
    var c := move a.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(d.N);
  end Main;
end Program;
