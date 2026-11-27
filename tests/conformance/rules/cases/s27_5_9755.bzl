//! case: s27_5_9755
//! doc: spec
//! section: 27.5
//! title: a caller keeps its own argument; the callee parameter write is not visible to the caller
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5
//! expect: run
//! stdout: 7370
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
      var a := "zz" + (j * 100000).ToString();
      var f := Program.Use(a, 3);
      total := total + f() + a.Length;
      var g := Program.Use(a, 0);
      total := total + g() + a.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
