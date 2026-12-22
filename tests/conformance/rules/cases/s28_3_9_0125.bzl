//! case: s28_3_9_0125
//! doc: spec
//! section: 28.3.9
//! title: a store through a property setter is a transfer, not a store into a field
//! rule: A property setter and a collection slot are not owned fields
//! cites: 28.3.9, 23.3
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

public sealed class V
  private owned _q: Q? := null;
  public property Item: Q?
    get => _q;
    set(owned) => _q := value;
  end Item;
end V;

public class Program
  public static method Main()
    using var a := new R();
    using var v := new V();
    var b := a.f!;
    var c := move a.f;
    v.Item := c;
    Console.WriteLine(b.N);
  end Main;
end Program;
