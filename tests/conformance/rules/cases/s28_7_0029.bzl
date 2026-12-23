//! case: s28_7_0029
//! doc: spec
//! section: 28.7
//! title: a value moved out of a field that may be the same field leaves the end uncertain
//! rule: between the read of the field and the end neither of two things happened: unseen code ran while the borrow was reachable, or the borrow was paired with an owned local
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: quiet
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
  static method Use(p: R, q: R)
    var b := p.f!;
    var c := move q.f;
    p.f := new Q();
    Console.WriteLine(b.N);
    c?.Dispose();
  end Use;

  public static method Run()
    using var a := new R();
    Use(a, a);
  end Run;
end Program;
