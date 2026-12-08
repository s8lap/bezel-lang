//! case: s28_9_5602
//! doc: spec
//! section: 28.9
//! title: a function-typed field added to an array and then reassigned keeps both
//!   stored values callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.3, 28.11
//! expect: run
//! output: 40400
//! issue: 9543
//! notes: Put adds h = Mk(1), reassigns h := Mk(n = i), adds it again: a[0]() = 1,
//!   a[1]() = i, o.h() = i. Then o.h := Mk(2), so o.h() = 2. Per i: 1 + 2i + 2
//!   = 2i + 3; sum = 40400. (The probe's Dictionary<Object, int> key use is
//!   dropped: hashing a function value held at Object is not what this rule
//!   decides.)
module M;
import System;
type Fn := () -> int;
public class H
  public h: Fn;
  public constructor() h := Program.Mk(1); end constructor;
  public method Put(a: Array<Object>, n: int)
    a.Add(h);
    h := Program.Mk(n);
    a.Add(h);
  end Put;
end H;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Object>();
      var o := new H();
      o.Put(a, i);
      total := total + (a[0] as Fn)!() + (a[1] as Fn)!() + o.h();
      o.h := Mk(2);
      total := total + o.h();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
