//! case: s28_9_5619
//! doc: spec
//! section: 28.9
//! title: writing a generic box's field leaves the original local's function value
//!   callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 40000
//! issue: 9543
//! notes: b.v := Mk(i+1) rebinds the field only; f is still Mk(i). b.v() + f() =
//!   i+1 + i. Per i: 2i + 1; sum 40000.
module M;
import System;
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i); var b := new Box<() -> int>(f); b.v := Mk(i + 1); sum := sum + b.v() + f();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
