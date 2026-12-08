//! case: s28_9_5612
//! doc: spec
//! section: 28.9
//! title: an Array<Object> holds the then-current function value at each Add across
//!   a reassignment
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.11
//! expect: run
//! output: 21900
//! issue: 9543
//! notes: a[0] = Mk(i); f := Mk(3); a[1] = Mk(3); f := Mk(7). Per i: i + 3 + 7; sum
//!   = 19900 + 2000 = 21900.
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
      a.Add(f); f := Mk(3); a.Add(f);
      f := Mk(7);
      total := total + (a[0] as Fn)!() + (a[1] as Fn)!() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
