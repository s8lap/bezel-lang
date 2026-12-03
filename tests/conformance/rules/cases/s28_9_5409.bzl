//! case: s28_9_5409
//! doc: spec
//! section: 28.9
//! title: a function value read with FirstOrNull and passed straight as an argument is callable in the callee
//! rule: Function-typed values — values of any function type `(T1, ..., Tn) -> R`,
//!   regardless of whether they capture.
//! cites: 28.11, 29.4
//! expect: run
//! output: 19900
//! issue: 9998
//! notes: Consume receives the function value read from the array as a borrow for the
//!   call and invokes it: Consume returns f!() = i. The sum of i for i in 0..<200 =
//!   19900.
module M;
import System;
type Fn := () -> int;
public class Helper
  public static method Consume(f: Fn?): int
    if f = null then return 0; end if;
    return f!();
  end Consume;
end Helper;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      a.Add(lambda() => i);
      t := t + Helper.Consume(a.FirstOrNull());
      a.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
