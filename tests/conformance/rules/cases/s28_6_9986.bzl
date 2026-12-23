//! case: s28_6_9986
//! doc: spec
//! section: 28.6
//! title: (move k.G).Dispose() of a getter read is refused
//! rule: Dispose() or a direct DisposeAsync() call through a borrow is a compile
//!   error.
//! cites: 28.6, 28.8.1
//! expect: reject
//! diagnostic: `move` is not admitted on a property
//! issue: 11055
//! notes: Trace: a getter result is a borrow (28.6 list) and a property read is not a place for move. Base runs the destructor of the object k still owns and reads it afterwards.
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
    using var k := new K();
    (move k.G).Dispose();
    Console.WriteLine(k.G.N);
  end Main;
end Program;
