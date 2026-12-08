//! case: s28_9_5625
//! doc: spec
//! section: 28.9
//! title: a generic method binding its function-typed argument to an unused local
//!   returns normally
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 200
//! issue: 9543
//! notes: Use(x) returns 1 on every call; 200 iterations give 200.
module M;
import System;
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Use<T>(x: T): int var t: T := x; return 1; end Use;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + Program.Use(Mk(i));
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
