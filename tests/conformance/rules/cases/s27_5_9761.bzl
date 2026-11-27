//! case: s27_5_9761
//! doc: spec
//! section: 27.5
//! title: a string local written in a loop and again after it is one variable read by every chained
//!   closure
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 6000
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r07. A pre-loop local is ONE variable, so the
//!   three chained closures read its final value, written after the loop.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    s := "0123456789";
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
