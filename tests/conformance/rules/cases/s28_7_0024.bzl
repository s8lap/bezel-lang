//! case: s28_7_0024
//! doc: spec
//! section: 28.7
//! title: a borrow is usable while the local that took the value keeps it
//! rule: every source the borrow has on every path to the use is ended
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: run
//! stdout: 1
//!   true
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
    var c := move a.f;
    a.f := new Q();
    Console.WriteLine(d.N);
    Console.WriteLine(c <> null);
  end Main;
end Program;
