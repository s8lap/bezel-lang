//! case: s28_6_9985
//! doc: spec
//! section: 28.6
//! title: Dispose() on an if-expression whose two arms are getter borrows is refused
//! rule: Dispose() or a direct DisposeAsync() call through a borrow is a compile
//!   error.
//! cites: 28.6, 28.3
//! expect: reject
//! diagnostic: cannot call `Dispose()` on a getter result
//! issue: 11055
//! notes: Trace: both arms are getter results, so the joined receiver is a borrow. Base accepts it, disposes the object a owns and reads it afterwards.
module Conf;
import System;
import System.Collections.Generic;

public class Item
  public N: int := 7;
  destructor
    Console.WriteLine("drop");
  end destructor;
end Item;
public class K
  public owned F: Item := new Item();
  public property G: Item => this.F;
end K;
public class Program
  public static method Main()
    using var a := new K();
    using var b := new K();
    var first := true;
    (if first then a.G else b.G).Dispose();
    Console.WriteLine(a.G.N);
  end Main;
end Program;
