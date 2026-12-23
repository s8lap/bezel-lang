//! case: s28_7_0018
//! doc: spec
//! section: 28.7
//! title: a use through an alias of a borrow of this object's field after the field is overwritten
//! rule: An end is certain only where the root the field was read through is `this`, or a stable local
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: reject
//! diagnostic: `d`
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

public sealed class H
  private owned _w: Q := new Q();
  public method Swap()
    var b := _w;
    var d := b;
    _w := new Q();
    Console.WriteLine(d.N);
  end Swap;
end H;

public class Program
  public static method Main()
    using var h := new H();
    h.Swap();
  end Main;
end Program;
