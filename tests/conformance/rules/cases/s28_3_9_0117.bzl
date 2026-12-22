//! case: s28_3_9_0117
//! doc: spec
//! section: 28.3.9
//! title: outside the report mode the same program compiles quietly
//! rule: The report is informative: it changes no verdict and no generated code, and outside the mode it is not emitted
//! cites: 28.3.12, 28.3.9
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
  static method W(owned q: Q?)
    Console.WriteLine("w");
    q?.Dispose();
  end W;

  static method M(p: R, q: R)
    var b := p.f!;
    var c := move q.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end M;

  public static method Run()
    using var a := new R();
    using var d := new R();
    M(a, d);
  end Run;
end Program;
