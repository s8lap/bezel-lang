//! case: s36_6_6405
//! doc: spec
//! section: 36.6
//! title: an element read lends the owning collection that the outer collection holds
//! rule: Only an `owned` return, a task or an iterable announces ownership
//! cites: 36.6
//! expect: run
//! output: 1
//!   1
module Conf;

import System.Collections.Linq;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    using var groups := new OwningArray<OwningArray<R>>();
    var group := new OwningArray<R>();
    group.Add(new R(1));
    groups.Add(move group);
    const first := groups.First();
    Console.WriteLine(first.Count);
    var last := groups.First();
    last := groups.Last();
    Console.WriteLine(last.Count);
  end Main;
end Program;
