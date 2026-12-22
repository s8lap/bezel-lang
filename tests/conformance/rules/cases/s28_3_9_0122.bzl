//! case: s28_3_9_0122
//! doc: spec
//! section: 28.3.9
//! title: a value stored through a borrow a method returned is frozen under the receiver
//! rule: For a store through a borrow `h`, the new places are the sources a read of `h.f` has by clause 1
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

public sealed class S
  public owned f: Q? := new Q();
  public method Same(): S => this;
end S;

public class Program
  static method W(owned s: S?)
    s?.Dispose();
  end W;

  public static method Main()
    var a := new S();
    using var x := new S();
    var b := x.f!;
    var h := a.Same();
    h.f := move x.f;
    using var t := Domain.Spawn(W, move a);
    Console.WriteLine(b.N);
  end Main;
end Program;
