//! case: s27_5_9765
//! doc: spec
//! section: 27.5
//! title: a string local of a lambda body, written in a loop there, is one variable read by an
//!   inner lambda
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 3600
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r11. The local is declared in the outer
//!   lambda's body, outside that body's loop.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var outer: () -> (() -> int) := lambda() => do
      var s := s0;
      var f: () -> int := lambda() => 0;
      for var i in 0 ..< n do
        s := "ab" + (i * 1000).ToString();
        var prev := f;
        f := lambda() => do
          var inner := lambda() => s.Length;
          return prev() + inner();
        end;
      end for;
      return f;
    end;
    return outer();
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
