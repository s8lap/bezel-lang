//! case: s28_3_9_0126
//! doc: spec
//! section: 28.3.9
//! title: a store into a collection slot is a transfer, not a store into a field
//! rule: A property setter and a collection slot are not owned fields
//! cites: 28.3.9, 28.11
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
  public static method Main()
    using var a := new R();
    using var xs := new OwningArray<Q>();
    xs.Add(new Q());
    var b := a.f!;
    var c := move a.f!;
    xs[0] := c;
    Console.WriteLine(b.N);
  end Main;
end Program;
