//! case: s28_7_0026
//! doc: spec
//! section: 28.7
//! title: a field read again after the end gives a live borrow
//! rule: so is a new assignment to the borrow
//! cites: 28.7, 28.3.9, 28.3.12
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
    a.f := new Q();
    b := a.f!;
    Console.WriteLine(b.N);
  end Main;
end Program;
