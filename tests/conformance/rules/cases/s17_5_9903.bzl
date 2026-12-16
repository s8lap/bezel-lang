//! case: s17_5_9903
//! doc: spec
//! section: 17.5
//! title: c in a over an Array<Fn> holding a different lambda is false
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 27.7.1
//! expect: run
//! stdout: 0
//! issue: 10732
//! notes: The array holds one lambda and the operand c is another with identical
//!   source text: not equal (§27.7.1), so the total is 0. Control beside
//!   s17_5_9901 (the HIT).
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      a.Add(lambda() => i);
      var c := lambda() => i;
      var b := c in a;
      if b then t := t + 1; end if;
      a.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
