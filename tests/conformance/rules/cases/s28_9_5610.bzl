//! case: s28_9_5610
//! doc: spec
//! section: 28.9
//! title: one function value added twice to an Array<Object> survives reassignment
//!   of its source local
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.11
//! expect: run
//! output: 41200
//! issue: 9543
//! notes: a[0] and a[1] both hold Mk(i); f := Mk(7). Per i: 2i + 7; sum 41200.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var a := new Array<Object>();
      a.Add(f); a.Add(f);
      f := Mk(7);
      total := total + (a[0] as Fn)!() + (a[1] as Fn)!() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
