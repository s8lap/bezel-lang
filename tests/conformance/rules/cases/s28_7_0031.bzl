//! case: s28_7_0031
//! doc: spec
//! section: 28.7
//! title: a root assigned again leaves the end uncertain
//! rule: At any other end the source becomes unknown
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
    p := q;
    p.f := new Q();
    Console.WriteLine(b.N);
  end Use;

  public static method Run()
    using var a := new R();
    using var e := new R();
    Use(a, e);
  end Run;
end Program;
