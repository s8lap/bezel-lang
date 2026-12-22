//! case: s28_3_9_0109
//! doc: spec
//! section: 28.3.9
//! title: a same-domain owned argument is a transfer
//! rule: A binding may not be consumed at a frozen row of the consume table while a live local borrow has a source that begins with that binding
//! cites: 28.3.9, 28.3.1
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
  static method Keep(owned q: Q?)
    q?.Dispose();
  end Keep;

  public static method Main()
    using var a := new R();
    var b := a.f!;
    var c := move a.f;
    Keep(move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
