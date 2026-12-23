//! case: s28_7_0027
//! doc: spec
//! section: 28.7
//! title: an end on only some paths to the use is left to run time
//! rule: every source the borrow has on every path to the use is ended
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
  static method Drop(x: bool)
    using var a := new R();
    var b := a.f!;
    var c := move a.f;
    if x then
      c?.Dispose();
    end;
    Console.WriteLine(b.N);
  end Drop;

  public static method Run()
    Drop(true);
  end Run;
end Program;
