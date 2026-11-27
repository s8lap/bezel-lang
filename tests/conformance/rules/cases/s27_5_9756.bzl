//! case: s27_5_9756
//! doc: spec
//! section: 27.5
//! title: a parameter written and captured over zero, one and two passes of a loop
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5
//! expect: run
//! stdout: 993
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    return f;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Program.Use("zz" + j.ToString(), j mod 3);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
