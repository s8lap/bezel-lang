//! case: s27_5_0020
//! doc: spec
//! section: 27.5
//! title: an async method reads one shared parameter from a chain of closures formed in a loop
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 30.1
//! expect: run
//! stdout: 3600
//! issue: 9658
//! notes: issue 9658
module Conf;
import System;
import System.Threading;
public class Program
  public static async method Use(s: string, n: int): Task<int>
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
      await Task.Delay(0);
    end for;
    return f();
  end Use;
  public static async method Main(): Task<int>
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + await Use("zz" + j.ToString(), 3);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
