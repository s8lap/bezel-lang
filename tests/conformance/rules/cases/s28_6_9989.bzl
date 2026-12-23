//! case: s28_6_9989
//! doc: spec
//! section: 28.6
//! title: ?.Dispose() on a local that borrows an owning collection is refused
//! rule: A borrow of an owning collection — produced by returning a bare
//!   owning-collection field (above), or by any borrow-producing read of one —
//!   may not be disposed
//! cites: 28.6
//! expect: reject
//! diagnostic: cannot call `Dispose` on a borrowed owning collection
//! issue: 8503
//! notes: Trace: view is bound from the field k.L, a borrow; ?. has the access of . so the receiver rule applies. Base accepts it and the program crashes. The #8503 fix refuses it.
module Conf;
import System;
import System.Collections.Generic;

public class Item
  destructor
    Console.WriteLine("drop");
  end destructor;
end Item;
public class K
  public owned L: OwningArray<Item> := new OwningArray<Item>();
  public property G: OwningArray<Item> => this.L;
end K;
public class Program
  public static method Main()
    using var k := new K();
    k.L.Add(new Item());
    var view: OwningArray<Item>? := k.L;
    view?.Dispose();
    Console.WriteLine(k.L.Count);
  end Main;
end Program;
