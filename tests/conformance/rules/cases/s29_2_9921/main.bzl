//! case: s29_2_9921
//! doc: spec
//! section: 29.2
//! title: an enumerator class over an imported generic ancestor reads Current at its base binding
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 12.1, 13.4
//! expect: run
//! output: 10000000000
//! issue: 10005
//! notes: Harvested from the #10005 review (rev-m30m34, probe B_xm_app and B_xm_lib, which spell Current
//!   as a method: re-spelled here as the `property Current` that IEnumerator<T> declares; written fresh
//!   from 29.2 and 14.1). The generic enumerator ancestor lives in the imported module Lib; Mid in this
//!   module closes it at long, so the inherited Current reads its T-typed field at long.
module App;
import Lib;
// trace: Mid(5000000000) yields _t twice (_i = 1, 2): n = 5000000000 + 5000000000 = 10000000000

public class Mid: AbsG<long>
  public constructor(t: long)
    base(t);
  end constructor;
end Mid;

public class Src: IEnumerable<long>
  public virtual method GetEnumerator(): owned IEnumerator<long>
    return new Mid(5000000000L);
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
