//! case: s28_9_5614
//! doc: spec
//! section: 28.9
//! title: Swap on a generic box instantiated at a function type returns the old
//!   value and stores the new one
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 40000
//! issue: 9543
//! notes: Swap(Mk(i+1)) returns the old Mk(i) and stores Mk(i+1). o() = i; b.item()
//!   = i+1. Per i: 2i + 1; sum 40000.
module M;
import System;
public class Box<T>
  public item: T;
  public constructor(x: T) item := x; end constructor;
  public method Swap(x: T): T var old := item; item := x; return old; end Swap;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var b := new Box<() -> int>(Mk(i)); var o := b.Swap(Mk(i + 1)); total := total + o() + b.item();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
