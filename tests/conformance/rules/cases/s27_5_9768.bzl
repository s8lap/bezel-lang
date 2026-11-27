//! case: s27_5_9768
//! doc: spec
//! section: 27.5
//! title: a second closure formed under a condition in the loop reads the same pre-loop string
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 123600
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r24: one closure formed straight-line and one
//!   under an if, both over the same local.
module Conf;

public class Program
  public static method Use(s0: string, n: int): int
    var s := s0;
    var f: () -> int := lambda() => 0;
    var g: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
      if i = 1 then
        g := lambda() => s.Length * 100;
      end if;
    end for;
    return f() + g();
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Program.Use("zz" + j.ToString(), 3);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
