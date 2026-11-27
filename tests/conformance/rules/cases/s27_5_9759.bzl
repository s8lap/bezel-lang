//! case: s27_5_9759
//! doc: spec
//! section: 27.5
//! title: a parameter also captured before the loop keeps one shared variable (admitting control)
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5
//! expect: run
//! stdout: 123600
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    var g := lambda() => s.Length * 100;
    var f: () -> int := lambda() => g();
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
      var f := Program.Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
