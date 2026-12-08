//! case: s28_9_5611
//! doc: spec
//! section: 28.9
//! title: a function value stored with Dictionary.TryAdd survives reassignment of
//!   its source local
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.11
//! expect: run
//! output: 21300
//! issue: 9543
//! notes: TryAdd(1, f) on an empty dictionary adds Mk(i); f := Mk(7). d[1]() = i.
//!   Per i: i + 7; sum 21300.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var d := new Dictionary<int, Object>();
      var c := d.TryAdd(1, f);
      f := Mk(7);
      total := total + (d[1] as Fn)!() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
