//! case: l5_9905
//! doc: stdlib
//! section: 5
//! title: a key selector that throws during a stored GroupBy's materialization propagates to the caller
//! rule: `GroupBy` is lazy until its first enumeration, then **materializes fully**
//! cites: 29.11, 31.2
//! expect: run
//! stdout: 200
//! notes: Harvested from the F5 stored-GroupBy review (r43-rev-c97-f5-ff, probe n18_key_throws).
module Conf;

import System;

public class Program
  public static method K(x: int): int
    if x = 5 then throw new InvalidOperationException("k"); end if;
    return x mod 3;
  end K;
  public static method Run(xs: Array<int>): int
    var g := xs.GroupBy(lambda(x) => K(x));
    var n := 0;
    for var gr in g do n := n + gr.Count(); end for;
    return n;
  end Run;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0 ..< 200 do
      try
        t := t + Run(xs);
      catch
        var e: InvalidOperationException => t := t + 1;
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
