//! case: s28_3_9_0101
//! doc: spec
//! section: 28.3.9
//! title: a transfer of a value taken out of a field is frozen under a borrow read from that field
//! rule: A binding may not be consumed at a frozen row of the consume table while a live local borrow has a source that begins with that binding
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
    var c := move a.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
