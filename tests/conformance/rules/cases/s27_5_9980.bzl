//! case: s27_5_9980
//! doc: spec
//! section: 27.5
//! title: a captured parameter written after the capture in the returning iteration
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a2_write_on_returning_iter). `s` is a
//!   by-value parameter of Use: one variable for the whole call, written in a loop and captured by a
//!   lambda that is returned (the issue's shape). The write `s := "abcd"` after the capture is visible
//!   through the closure when it is called after Use returns (27.5), so f() = 4 and the 200 calls total
//!   800.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      s := "abc";
      if i = 1 then
        var g: () -> int := lambda() => s.Length;
        s := "abcd";
        return g;
      end if;
    end for;
    return lambda() => 0;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
