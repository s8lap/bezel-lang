//! case: s28_7_0023
//! doc: spec
//! section: 28.7
//! title: a borrow whose last use precedes the end is admitted
//! rule: The operation that ends the value stays permitted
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
    var c := move a.f;
    Console.WriteLine(b.N);
    c?.Dispose();
  end Main;
end Program;
