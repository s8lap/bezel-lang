//! case: s28_3_9_0107
//! doc: spec
//! section: 28.3.9
//! title: a borrow follows the value into an owned field, and a transfer of the new holder is frozen
//! rule: When an owned value goes from one place to another in the body, every source that begins with the old place begins with the new one instead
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
  static method W(owned r: R?)
    r?.Dispose();
  end W;

  public static method Main()
    using var a := new R();
    var d := new R();
    var b := a.f!;
    var c := move a.f;
    d.f := c;
    using var t := Domain.Spawn(W, move d);
    Console.WriteLine(b.N);
  end Main;
end Program;
