//! case: l5_9900
//! doc: stdlib
//! section: 5
//! title: a stored GroupBy captured by an escaping lambda reports its group count
//! rule: `GroupBy` is lazy until its first enumeration, then **materializes fully**
//! cites: 29.11
//! expect: run
//! stdout: 600
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe p04_lambda_escape). The
//!   binding is consumed once (one call of the lambda).
module Conf;

import System;

public class Program
  public static method Mk(xs: Array<int>): () -> int
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => g.Count();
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
