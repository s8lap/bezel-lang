//! case: s28_7_0022
//! doc: spec
//! section: 28.7
//! title: a call that cannot reach the value leaves the end certain
//! rule: between the read of the field and the end neither of two things happened: unseen code ran while the borrow was reachable, or the borrow was paired with an owned local
//! cites: 28.7, 28.3.9, 28.3.12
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
  static method Say()
    Console.WriteLine("s");
  end Say;

  public static method Main()
    using var a := new R();
    var b := a.f!;
    var c := move a.f;
    Say();
    c?.Dispose();
    Console.WriteLine(b.N);
  end Main;
end Program;
