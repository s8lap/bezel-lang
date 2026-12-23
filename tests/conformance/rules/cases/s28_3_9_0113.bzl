//! case: s28_3_9_0113
//! doc: spec
//! section: 28.3.9
//! title: a value put back into the field freezes nothing
//! rule: Two positions are excepted, a `move` into a local that is not a `ref` or `out` parameter (K3.4) and a store into an owned field (K3.1)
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
    a.f := c;
    Console.WriteLine(b.N);
  end Main;
end Program;
