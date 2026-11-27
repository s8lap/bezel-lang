//! case: s27_5_9763
//! doc: spec
//! section: 27.5
//! title: a pre-loop string local shared by closures is one variable when the loop is left by a
//!   throw
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 3600
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r09 (the catch arm body is an assignment).
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var caught := 0;
    var f: () -> int := lambda() => 0;
    try
      for var i in 0 ..< n do
        s := "ab" + (i * 1000).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
        if i = 2 then
          throw new InvalidOperationException("stop");
        end if;
      end for;
    catch
      InvalidOperationException => caught := caught + 1;
    end try;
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
