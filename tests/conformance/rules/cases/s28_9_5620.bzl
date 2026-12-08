//! case: s28_9_5620
//! doc: spec
//! section: 28.9
//! title: a function value passed to a generic Set and still held by its local is
//!   callable through both
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 60100
//! issue: 9543
//! notes: b.Set(g) stores g = Mk(i+1); b.v() = i+1; f() = i; g() = i+1. Per i: 3i +
//!   2; sum 60100.
module M;
import System;
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
  public method Set(x: T) v := x; end Set;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i); var g := Mk(i + 1); var b := new Box<() -> int>(f); b.Set(g); sum := sum + b.v() + f() + g();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
