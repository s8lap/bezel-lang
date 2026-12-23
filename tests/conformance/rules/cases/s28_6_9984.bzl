//! case: s28_6_9984
//! doc: spec
//! section: 28.6
//! title: Dispose() on a ?? of two LinkedList element borrows is refused
//! rule: Dispose() or a direct DisposeAsync() call through a borrow is a compile
//!   error.
//! cites: 28.6, 28.3
//! expect: reject
//! diagnostic: cannot call `Dispose()`
//! issue: 11055
//! notes: Trace: First and Last lend list elements, so the ?? of them is a borrow. Base accepts it and disposes the object the using var owns.
module Conf;
import System;
import System.Collections.Generic;

public class Item
  destructor
    Console.WriteLine("drop");
  end destructor;
end Item;
public class Program
  public static method Main()
    var list := new LinkedList<Item>();
    using var item := new Item();
    list.AddLast(item);
    (list.First ?? list.Last)!.Dispose();
    Console.WriteLine("end");
  end Main;
end Program;
