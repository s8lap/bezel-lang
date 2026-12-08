//! case: s28_9_5601
//! doc: spec
//! section: 28.9
//! title: a function value added to an Array<Object> in an inner block stays
//!   callable after the block ends
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.3, 28.11
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: f = Mk(i) lives only in the if-block; the array holds the function value,
//!   so (a[0] as Fn)!() returns i after the block. Sum 0..199 = 19900.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Object>();
      if true then var f := Mk(i); a.Add(f); end if;
      total := total + (a[0] as Fn)!();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
