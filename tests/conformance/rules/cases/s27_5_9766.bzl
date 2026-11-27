//! case: s27_5_9766
//! doc: spec
//! section: 27.5
//! title: a string local declared outside two nested loops is one variable read by closures from
//!   both
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 7200
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r13.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    for var k in 0 ..< 2 do
      for var i in 0 ..< n do
        s := "ab" + (k * 1000 + i).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
    end for;
    return f;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Program.Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
