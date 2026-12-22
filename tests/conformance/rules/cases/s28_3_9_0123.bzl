//! case: s28_3_9_0123
//! doc: spec
//! section: 28.3.9
//! title: a value taken through a borrow with two holders is frozen under a borrow of either field
//! rule: A `move` out of such a place adds the new source beside the old ones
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

public class Program
  static method W(owned q: Q?)
    Console.WriteLine("w");
    q?.Dispose();
  end W;

  public static method Main()
    var a := new R();
    using var d := new R();
    var r: R := d;
    if a.f!.N = 1 then
      r := a;
    end;
    var b := a.f!;
    var c := move r.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
    a.Dispose();
  end Main;
end Program;
