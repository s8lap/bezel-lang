//! case: s27_5_9758
//! doc: spec
//! section: 27.5
//! title: a record parameter reassigned and captured in a loop is one shared variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5
//! expect: run
//! stdout: 4800
module Conf;

public record R(Name: string, K: int);

public class Program
  public static method Use(r: R, n: int): () -> int
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      r := new R("ab" + (i * 1000).ToString(), i);
      var prev := f;
      f := lambda() => prev() + r.Name.Length + r.K;
    end for;
    return f;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Program.Use(new R("zz" + j.ToString(), 0), 3);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
