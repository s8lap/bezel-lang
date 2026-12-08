//! case: s28_9_5603
//! doc: spec
//! section: 28.9
//! title: a function local reassigned on one path, then added to an array and
//!   returned, stays callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.3, 28.11
//! expect: run
//! output: 37352
//! issue: 9543
//! notes: Put: f = Mk(1); when n > 50, f := Mk(n); the array and the return both
//!   hold that value. r() + a[0]() = 2*(n if n > 50 else 1); sum = 102 +
//!   2*18625 = 37352.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Put(a: Array<Object>, n: int): Fn
    var f := Mk(1);
    if n > 50 then f := Mk(n); end if;
    a.Add(f);
    return f;
  end Put;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Object>();
      var r := Put(a, i);
      total := total + r() + (a[0] as Fn)!();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
