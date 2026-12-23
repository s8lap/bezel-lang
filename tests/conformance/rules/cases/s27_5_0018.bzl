//! case: s27_5_0018
//! doc: spec
//! section: 27.5
//! title: an early return in a loop before the closure that captures a function local does not free it
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 36.4
//! expect: run
//! stdout: 1275
//! issue: 11190
//! notes: issue 11190
module Conf;
import System;
public class H
  public F: () -> int := lambda(): int => 0;
end H;
public class Program
  static method Mk(k: int): () -> int
    return lambda(): int => k;
  end Mk;
  static method Body(h: H, n: int): int
    var x := Mk(n);
    for var i in 0..<3 do
      if i = 1 then return 0; end if;
      h.F := lambda(): int => do x := Mk(x() + 1); return x(); end;
    end for;
    return 1;
  end Body;
  public static method Main(): int
    var t := 0;
    for var r in 0..<50 do
      using var h := new H();
      _ := Body(h, r);
      t := t + h.F();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
