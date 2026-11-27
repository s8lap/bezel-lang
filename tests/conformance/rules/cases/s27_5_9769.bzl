//! case: s27_5_9769
//! doc: spec
//! section: 27.5
//! title: closures kept in an array during a loop and one formed after it share the pre-loop string
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 15600
//! notes: Pins #9652 / #9631 (fixes 4437e67d3, eae8ee8f5), reviewer probe r26.
module Conf;

public class Program
  public static method Use(s0: string, n: int): int
    var s := s0;
    using var fs := new Array<() -> int>();
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      fs.Add(lambda() => s.Length);
    end for;
    var g := lambda() => s.Length * 10;
    var t := g();
    for var h in fs do
      t := t + h();
    end for;
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Program.Use("zz" + j.ToString(), 3);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
