//! case: s28_9_5408
//! doc: spec
//! section: 28.9
//! title: a function value bound from Array<Fn>.FirstOrNull(pred) stays callable after the array is cleared
//! rule: Function-typed values — values of any function type `(T1, ..., Tn) -> R`,
//!   regardless of whether they capture.
//! cites: 28.11, 9.7
//! expect: run
//! output: 19900
//! issue: 9998
//! notes: The capturing lambda `() => i` is a function value, runtime-managed regardless
//!   of capture (§28.9). `FirstOrNull(lambda(f) => true)` matches the single element, so
//!   `q` is non-null and stays callable after `a.Clear()`: t = sum of i for i in 0..<200
//!   = 19900.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      a.Add(lambda() => i);
      var q := a.FirstOrNull(lambda(f) => true);
      a.Clear();
      if q <> null then t := t + q!(); end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
