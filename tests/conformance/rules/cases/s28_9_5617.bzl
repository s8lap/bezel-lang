//! case: s28_9_5617
//! doc: spec
//! section: 28.9
//! title: a function value read from a generic box stays callable after the field
//!   is overwritten
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 40800
//! issue: 9543
//! notes: k = Mk(i+5); r := b.Get() = Mk(i); b.item := k. r() = i; b.item() = i+5.
//!   Per i: 2i + 5; sum 40800.
module M;
import System;
public class Box<T>
  public item: T;
  public constructor(x: T) item := x; end constructor;
  public method Get(): T return item; end Get;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(i + 5); var b := new Box<() -> int>(Mk(i)); var r := b.Get(); b.item := k; total := total + r() + b.item();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
