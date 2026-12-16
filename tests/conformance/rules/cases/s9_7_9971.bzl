//! case: s9_7_9971
//! doc: spec
//! section: 9.7
//! title: a record with a function-typed component stored in an array keeps the
//!   function value alive
//! rule: runtime-managed values have unbounded lifetime by construction, so no
//!   borrow-lifetime rules apply
//! cites: 9.7, 28.9
//! expect: run
//! stdout: 19900
//! issue: 10028
//! notes: a[0].F() yields i for each iteration, sum 0..199 = 19900. Source: base-green
//!   control for #10028 (the red shapes core-dump on the base without ASan, so
//!   the control is not vacuous). Slots hold capture-free values only (§28.3
//!   function-typed holders), so the d[0] read is a capture-free function value
//!   and the fixture has no second error ground.
module M;
import System;
import System.Collections.Generic;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k; end constructor;
end H;
public record R(F: Fn);
public class Program
  static method FillA(d: Array<Fn>, k: int)
    var h := new H(k);
    d.Add(h.cb);
  end FillA;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var d := new Array<Fn>(); Program.FillA(d, i); d.Add(lambda() => i + 1000);
      var a := new Array<R>(); var r := new R(d[0]); a.Add(r); t := t + a[0].F();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
