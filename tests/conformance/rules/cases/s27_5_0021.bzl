//! case: s27_5_0021
//! doc: spec
//! section: 27.5
//! title: an iterator reads one shared parameter from a chain of closures formed in a loop
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 29.2
//! expect: run
//! stdout: 6600
//! issue: 9658
//! notes: issue 9658
module Conf;
import System;
public class Program
  public static method Gen(s: string, n: int): IEnumerable<int>
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
      yield return f();
    end for;
  end Gen;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      for var x in Gen("zz" + j.ToString(), 3) do total := total + x; end for;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
