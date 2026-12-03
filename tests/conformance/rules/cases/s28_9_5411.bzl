//! case: s28_9_5411
//! doc: spec
//! section: 28.9
//! title: a function value returned by FirstOrNull out of a method whose array dies is callable at the caller
//! rule: Function-typed values — values of any function type `(T1, ..., Tn) -> R`,
//!   regardless of whether they capture.
//! cites: 28.11, 9.7
//! expect: run
//! output: 1400
//! issue: 9998
//! notes: Pick builds a local array, adds `() => 7` and returns `a.FirstOrNull()` as
//!   `Fn?`; the array is gone when the caller uses the value. The function value is
//!   runtime-managed (§28.9), so `q!()` returns 7 on each of 200 iterations: 1400.
module M;
import System;
type Fn := () -> int;
public class Program
  static method Pick(): Fn?
    var a := new Array<Fn>();
    a.Add(lambda() => 7);
    return a.FirstOrNull();
  end Pick;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := Program.Pick();
      if q <> null then t := t + q!(); end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
