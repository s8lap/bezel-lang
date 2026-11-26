//! case: l5_9901
//! doc: stdlib
//! section: 5
//! title: a stored GroupBy iterated inside an escaping lambda visits every element once
//! rule: `GroupBy` is lazy until its first enumeration, then **materializes fully**
//! cites: 29.11
//! expect: run
//! stdout: 1400
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe p30_lambda_escape_for). One
//!   enumeration only.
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
    for var i in 0 ..< 200 do
      var f := Mk(xs);
      t := t + f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
