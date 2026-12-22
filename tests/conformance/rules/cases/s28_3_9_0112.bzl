//! case: s28_3_9_0112
//! doc: spec
//! section: 28.3.9
//! title: the borrow stays usable while the taker keeps the value
//! rule: Two rows are excepted, a `move` into a local (K3.4) and a store into an owned field (K3.1): the value stays in the body's view, and the borrow follows it
//! cites: 28.3.9, 28.3.1
//! expect: run
//! stdout: 1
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
    var c := move a.f;
    var d := move c;
    Console.WriteLine(b.N);
    d?.Dispose();
  end Main;
end Program;
