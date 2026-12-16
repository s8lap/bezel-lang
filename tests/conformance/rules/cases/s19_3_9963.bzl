//! case: s19_3_9963
//! doc: spec
//! section: 19.3
//! title: a case binding stored in an outer local outlives the case arm and the source
//!   array
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a
//!   shared reference
//! cites: 19.3, 28.9
//! expect: run
//! stdout: 39800
//! issue: 10028
//! notes: Inside the arm g() = i, after the arm and Clear the held reference still
//!   yields i, so each iteration adds 2i; 2 * 19900 = 39800. Source: base-green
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
public class Program
  static method FillA(d: Array<Fn>, k: int)
    var h := new H(k);
    d.Add(h.cb);
  end FillA;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var d := new Array<Fn>(); Program.FillA(d, i); d.Add(lambda() => i + 1000);
      var held: Fn? := null;
      case d[0] of var g => do held := g; t := t + g(); end end case;
      d.Clear(); t := t + held!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
