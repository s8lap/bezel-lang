//! case: s29_11_9901
//! doc: spec
//! section: 29.11
//! title: a stored GroupBy iterated by an escaping lambda raises IOE when the lambda is called again
//! rule: where a re-enumeration is reachable only at runtime, it raises `InvalidOperationException`
//! cites: 29.11, l5
//! expect: run
//! stdout: 1400 200
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe n13_lambda_for_twice). Prints
//!   a single summary line (not 200 lines).
module Conf;

import System;

public class Program
  public static method Mk(xs: Array<int>): () -> int
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => do
      var n := 0;
      for var gr in g do n := n + gr.Count(); end for;
      return n;
    end;
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    var caught := 0;
    for var i in 0 ..< 200 do
      var f := Mk(xs);
      t := t + f();
      try
        t := t + f() * 1000;
      catch
        var e: InvalidOperationException => caught := caught + 1;
      end try;
    end for;
    Console.WriteLine($"{t} {caught}");
    return 0;
  end Main;
end Program;
