//! case: s28_3_9_0124
//! doc: spec
//! section: 28.3.9
//! title: a borrow of a two-way holder survives a take of the field below it
//! rule: Neither changes the sources of `r` itself: the value at `r.f` is not `r` and does not own `r`
//! cites: 28.3.9, 28.3.1
//! expect: run
//! stdout: True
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
  static method Keep(owned q: Q?)
    q?.Dispose();
  end Keep;

  public static method Main()
    var a := new R();
    using var d := new R();
    var r: R := d;
    if a.f!.N = 1 then
      r := a;
    end;
    var c := move r.f;
    Keep(move c);
    Console.WriteLine(r.f = null);
    a.Dispose();
  end Main;
end Program;
