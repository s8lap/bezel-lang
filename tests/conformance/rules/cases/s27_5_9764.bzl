//! case: s27_5_9764
//! doc: spec
//! section: 27.5
//! title: a pre-loop string local shared by closures is one variable in a generic method
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9, 14.1
//! expect: run
//! stdout: 3600
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r10.
module Conf;

public class Program
  public static method Use2<T>(x: T, s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    return f;
  end Use2;

  public static method Use(s0: string, n: int): () -> int
    return Use2<int>(7, s0, n);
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
