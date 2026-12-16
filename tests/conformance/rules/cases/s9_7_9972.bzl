//! case: s9_7_9972
//! doc: spec
//! section: 9.7
//! title: a record built in a loop that breaks keeps a valid function component
//! rule: runtime-managed values have unbounded lifetime by construction, so no
//!   borrow-lifetime rules apply
//! cites: 9.7, 28.9
//! expect: run
//! stdout: 19900
//! issue: 10028
//! notes: j = 0 adds r.F() = i, j = 1 breaks before the add; a.Clear() after the loop
//!   leaves nothing dangling; sum 0..199 = 19900. Source: base-green control for
//!   #10028 (the red shapes core-dump on the base without ASan, so the control is
//!   not vacuous). Slots hold capture-free values only (§28.3 function-typed
//!   holders), so the d[0] read is a capture-free function value and the fixture
//!   has no second error ground.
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
      var a := new Array<Fn>(); Program.FillA(a, i);
      for var j in 0 ..< 3 do var r := new R(a[0]); if j = 1 then break; end if; t := t + r.F(); end for;
      a.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
