//! case: s28_3_9_0121
//! doc: spec
//! section: 28.3.9
//! title: under the report mode, a transfer of a fresh local beside an unrelated borrow is quiet
//! rule: A pair records that a borrow and an owned local may be one object, or one inside the other, for a reason the paths do not show
//! cites: 28.3.12, 28.3.9
//! expect: quiet
//! flags: --report-trust-admissions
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

  public static method Run()
    using var a := new R();
    var b := a.f!;
    var c: Q? := new Q();
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Run;
end Program;
