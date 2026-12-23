//! case: s36_5_0004
//! doc: spec
//! section: 36.5
//! title: a static method declaring IOrderedEnumerable cannot return a fresh OrderBy query
//! rule: while the derived interfaces themselves stay outside the head set at every
//!   declared-type-keyed boundary
//! cites: 36.4, 36.6
//! expect: reject
//! diagnostic: owned
//! issue: 9809
//! notes: rv-10903-r2 i9809st
module Conf;
import System;
import System.Collections.Generic;
public class H
  public static method Mk(a: Array<int>): IOrderedEnumerable<int> => a.OrderBy(lambda(x) => x);
end H;
public class Program
  public static method Main(): int
    using var a: Array<int> := [3, 1];
    Console.WriteLine(H.Mk(a).Count());
    return 0;
  end Main;
end Program;
