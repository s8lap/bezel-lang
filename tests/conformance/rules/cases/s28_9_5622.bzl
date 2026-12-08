//! case: s28_9_5622
//! doc: spec
//! section: 28.9
//! title: a generic method assigning its function-typed parameter returns the
//!   second argument
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 60100
//! issue: 9543
//! notes: Pick(f, g): x := y; return x returns g = Mk(i+1). o() = i+1; f() = i; g()
//!   = i+1. Per i: 3i + 2; sum 60100.
module M;
import System;
public class Box<T>
  public item: T;
  public constructor(x: T) item := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Pick<T>(x: T, y: T): T x := y; return x; end Pick;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i); var g := Mk(i + 1); var o := Program.Pick(f, g); total := total + o() + f() + g();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
