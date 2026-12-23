//! case: s38_4_0002
//! doc: spec
//! section: 38.4
//! title: move a[0] on an Array, which holds borrows, is rejected
//! rule: `move coll[i]` is the analogous form for an owned-element collection slot
//! cites: 41.1
//! expect: reject
//! diagnostic: move
//! issue: 11273
//! notes: issue 11273
module Conf;
import System;
import System.Collections.Generic;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class Program
  static method E(owned i: I?) Console.WriteLine("e"); end E;
  public static method Main(): int
    using var i := new I();
    var a := new Array<I?>();
    a.Add(i);
    E(move a[0]);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
