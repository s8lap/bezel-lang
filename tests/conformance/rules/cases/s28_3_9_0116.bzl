//! case: s28_3_9_0116
//! doc: spec
//! section: 28.3.9
//! title: under the report mode, a transfer out of a parameter that may be the borrowed one reports
//! rule: is reported while a live local borrow, or a pending task's or a stored value's (§28.3.9), may be the transferred value or lie
//!   inside it and only the caller, or code the body does not show, decides which
//! cites: 28.3.12, 28.3.9
//! expect: warn
//! flags: --report-trust-admissions
//! diagnostic: trust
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

  public static method Main()
    using var a := new R();
    using var d := new R();
    M(a, d);
  end Main;
end Program;
