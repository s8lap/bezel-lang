//! case: s29_7_9991
//! doc: spec
//! section: 29.7
//! title: a closure made in the finally of an abandoned iterator owns its captured local
//! rule: Runs the pending cleanup actions active at the point of suspension
//! cites: 27.5
//! expect: run
//! stdout: 1275
//! issue: 11191
//! notes: issue 11191
module Conf;
import System;
import System.Collections.Generic;
public class H
  public F: () -> int := lambda(): int => 0;
end H;
public class Program
  static method Gen(h: H, n: int): IEnumerable<int>
    var x := n;
    try
      yield return 1;
    finally
      h.F := lambda(): int => do x := x + 1; return x; end;
    end;
  end Gen;
  static method Clobber(d: int): int
    var a: [16]int := [d, d, d, d, d, d, d, d, d, d, d, d, d, d, d, d];
    var s := 0;
    for var i in 0..<16 do s := s + a[i]; end for;
    if d > 0 then s := s + Clobber(d - 1); end if;
    return s;
  end Clobber;
  public static method Main(): int
    var t := 0;
    for var r in 0..<50 do
      using var h := new H();
      for var v in Gen(h, r) do break; end for;
      if Clobber(4) < 0 then return 1; end if;
      t := t + h.F();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
