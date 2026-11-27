//! case: s27_5_9770
//! doc: spec
//! section: 27.5
//! title: a string local declared inside the loop body is a fresh variable on each pass
//! rule: each execution of its declaration binds a fresh variable
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 3000
//! notes: Control for #9652 (reviewer probe r15), green before and after: the fix must not turn a
//!   loop-body local into one shared variable.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      var s := s0;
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
