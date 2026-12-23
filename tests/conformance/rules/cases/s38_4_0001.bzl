//! case: s38_4_0001
//! doc: spec
//! section: 38.4
//! title: move a[0]! takes the element of a nullable owning collection and leaves the slot empty
//! rule: `move coll[i]` is the analogous form for an owned-element collection slot
//! cites: 17.8
//! expect: run
//! output: end
//!   dtor I
//! issue: 11271
//! notes: issue 11271
module Conf;
import System;
import System.Collections.Generic;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class Program
  public static method Main(): int
    using var a := new OwningArray<I?>();
    a.Add(new I());
    using var x := move a[0]!;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
