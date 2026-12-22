//! case: s28_3_9_0106
//! doc: spec
//! section: 28.3.9
//! title: moving the owner of the borrowed value out of its field, then transferring it, is frozen
//! rule: A binding may not be consumed at a frozen row of the consume table while a live local borrow has a source that begins with that binding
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

public sealed class Outer
  public owned g: R? := new R();
end Outer;

public class Program
  static method W(owned r: R?)
    r?.Dispose();
  end W;

  public static method Main()
    using var o := new Outer();
    var b := o.g!.f!;
    var c := move o.g;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
