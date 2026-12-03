//! case: s28_9_5410
//! doc: spec
//! section: 28.9
//! title: the indexer twin: a function value read with a[0] stays callable after Clear
//! rule: Function-typed values — values of any function type `(T1, ..., Tn) -> R`,
//!   regardless of whether they capture.
//! cites: 28.11, 9.7
//! expect: run
//! output: 19900
//! issue: 9998
//! notes: The admitting twin of s28_9_5408: `var q := a[0];` binds the function value
//!   read from the slot, runtime-managed (§28.9); it stays callable after `a.Clear()`. t
//!   = sum of i for i in 0..<200 = 19900.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      a.Add(lambda() => i);
      var q := a[0];
      a.Clear();
      t := t + q();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
