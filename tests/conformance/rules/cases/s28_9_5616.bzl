//! case: s28_9_5616
//! doc: spec
//! section: 28.9
//! title: a generic box read before and after Set returns the old then the new
//!   function value
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 40000
//! issue: 9543
//! notes: r := b.Get() = Mk(i); Set(Mk(i+1)); r() = i; b.item() = i+1. Per i: 2i +
//!   1; sum 40000.
module M;
import System;
public class Box<T>
  public item: T;
  public constructor(x: T) item := x; end constructor;
  public method Get(): T return item; end Get;
  public method Set(x: T) item := x; end Set;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var b := new Box<() -> int>(Mk(i)); var r := b.Get(); b.Set(Mk(i + 1)); total := total + r() + b.item();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
