//! case: s28_9_5407
//! doc: spec
//! section: 28.9
//! title: a function value bound from Array<Fn>.First() stays callable after the array is cleared
//! rule: Function-typed values — values of any function type `(T1, ..., Tn) -> R`,
//!   regardless of whether they capture.
//! cites: 28.11, 9.7
//! expect: run
//! output: 1400
//! issue: 9998
//! notes: The non-capturing lambda `() => 7` is a function value, runtime-managed
//!   regardless of capture (§28.9), so the local `q` bound from `a.First()` stays
//!   callable after `a.Clear()`: each iteration adds 7, 200 * 7 = 1400.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      a.Add(lambda() => 7);
      var q := a.First();
      a.Clear();
      t := t + q();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
