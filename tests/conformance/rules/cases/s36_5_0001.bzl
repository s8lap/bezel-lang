//! case: s36_5_0001
//! doc: spec
//! section: 36.5
//! title: a fresh Lock cannot leave an unmarked instance method return
//! rule: A fresh owned value is rejected at each.
//! cites: 36.4, 37.3
//! expect: reject
//! diagnostic: owned
//! issue: 8193
//! notes: rv-10903-r2 z_lock_method
module Conf;
import System;
import System.Threading;
public class G
  private owned _mx: Mutex := new Mutex();
  public method Enter(): Lock => _mx.Acquire();
end G;
public class Program
  public static method Main(): int
    using var g := new G();
    using var l := g.Enter();
    Console.WriteLine("held");
    return 0;
  end Main;
end Program;
