//! case: s28_9_5618
//! doc: spec
//! section: 28.9
//! title: the result of a generic Take discarded with `_ :=` leaves the new
//!   function value in the box
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1, 17.13
//! expect: run
//! output: 20100
//! issue: 9543
//! notes: Take(Mk(i+1)) stores Mk(i+1) and returns the old value, which `_ :=`
//!   discards. b.item() = i+1. Per i: i + 1; sum 20100.
module M;
import System;
public class Box<T>
  public item: T;
  public constructor(x: T) item := x; end constructor;
  public method Take(x: T): T var old := item; item := x; return old; end Take;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var b := new Box<() -> int>(Mk(i)); _ := b.Take(Mk(i + 1)); total := total + b.item();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
