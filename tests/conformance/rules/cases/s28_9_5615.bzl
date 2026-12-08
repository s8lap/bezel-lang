//! case: s28_9_5615
//! doc: spec
//! section: 28.9
//! title: a generic box that saves, stores and restores a function value ends with
//!   the original
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: Twice(x): old := item; item := x; item := old. The final item is Mk(i);
//!   b.item() = i. Sum 19900.
module M;
import System;
public class Box<T>
  public item: T;
  public constructor(x: T) item := x; end constructor;
  public method Twice(x: T) var old := item; item := x; item := old; end Twice;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var b := new Box<() -> int>(Mk(i)); b.Twice(Mk(i + 1)); total := total + b.item();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
