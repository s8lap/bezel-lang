//! case: s27_5_9762
//! doc: spec
//! section: 27.5
//! title: a pre-loop string local shared by closures formed on passes that continue or break is one
//!   variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 4800
//! notes: Pins #9652 (fix 4437e67d3), reviewer probe r08.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n * 2 do
      if i = 1 then
        continue;
      end if;
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
      if i = 4 then
        break;
      end if;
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
