//! case: s27_5_9767
//! doc: spec
//! section: 27.5
//! title: closures that write a pre-loop string local in a while loop share it with the loop and
//!   each other
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 5400
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r14. The call prev() is sequenced in its own
//!   statement before s.Length is read, so no operand order is assumed. Per call: 3 appends,
//!   innermost 9, next 9 + 9 = 18, outer 18 + 9 = 27; 200 x 27.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => do
        s := s + "q";
        var a := prev();
        return a + s.Length;
      end;
      i := i + 1;
    end while;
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
