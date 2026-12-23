//! case: s29_7_9992
//! doc: spec
//! section: 29.7
//! title: the finally of an abandoned iterator reads the value a closure stored in the parameter
//! rule: Runs the pending cleanup actions active at the point of suspension
//! cites: 27.5
//! expect: run
//! output: 11
//!   12
//! issue: 11221
//! notes: issue 11221
module Conf;
import System;
import System.Collections.Generic;
public class H
  public F: () -> int := lambda(): int => 0;
end H;
public class Program
  static method Gen(h: H, p: int): IEnumerable<int>
    try
      h.F := lambda(): int => do p := p + 1; return p; end;
      yield return 1;
    finally
      Console.WriteLine(p);
    end;
  end Gen;
  public static method Main(): int
    using var h := new H();
    for var v in Gen(h, 10) do _ := h.F(); break; end for;
    Console.WriteLine(h.F());
    return 0;
  end Main;
end Program;
