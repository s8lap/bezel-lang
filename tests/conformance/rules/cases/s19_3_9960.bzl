//! case: s19_3_9960
//! doc: spec
//! section: 19.3
//! title: a case binding over a function value is a shared reference that survives
//!   Clear of the source array
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a
//!   shared reference
//! cites: 19.3, 28.9
//! expect: run
//! stdout: 19900
//! issue: 10028
//! notes: Per-iteration t gains g() = i, the sum 0..199 = 19900; the closure k
//!   captures the binding g, the source array is cleared, then k() still reads i.
//!   Source: base-green control for #10028 (the red shapes core-dump on the base
//!   without ASan, so the control is not vacuous). Slots hold capture-free values
//!   only (§28.3 function-typed holders), so the d[0] read is a capture-free
//!   function value and the fixture has no second error ground.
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
      case d[0] of var g => do var k := lambda() => g() + 0; d.Clear(); t := t + k(); end end case;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
