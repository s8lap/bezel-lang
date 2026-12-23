//! case: s27_5_0019
//! doc: spec
//! section: 27.5
//! title: closures formed in a loop over one captured string local release it once
//! rule: For `for` loop variables, each iteration produces a fresh binding. A
//!   lambda captured inside the body sees that iteration's value.
//! cites: 36.4
//! expect: run
//! stdout: 3270
//! notes: issue 9666
module Conf;
import System;
import System.Collections.Generic;
public class Program
  public static method Use(s: string, n: int): owned Array<() -> int>
    var t := s;
    var fs := new Array<() -> int>();
    for var i in 0 ..< n do
      fs.Add(lambda() => t.Length + i);
    end for;
    return fs;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      using var fs := Use(s, 3);
      for var g in fs do
        total := total + g();
      end for;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
