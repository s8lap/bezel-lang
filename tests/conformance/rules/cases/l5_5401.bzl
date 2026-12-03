//! case: l5_5401
//! doc: stdlib
//! section: 5
//! title: FirstOrNull over an empty array returns null
//! rule: non-throwing form: the `*OrNull` variants, which return `null` instead
//! cites: 
//! expect: run
//! output: 200
//! issue: 9998
//! notes: The array is empty, so `a.FirstOrNull()` returns `null` instead of raising; `q
//!   = null` holds on every iteration and t counts 1 per iteration: 200.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      var q := a.FirstOrNull();
      if q = null then t := t + 1; end if;
      a.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
