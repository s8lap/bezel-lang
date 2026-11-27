//! case: s27_5_9984
//! doc: spec
//! section: 27.5
//! title: a capturing lambda returned from a while loop after a continue
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted
//!   (below).
//! cites: 27.5, 21.5
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a11_while_continue). `s` is a by-value
//!   parameter of Use: one variable for the whole call, written in a loop and captured by a lambda that
//!   is returned (the issue's shape). The first pass writes s and continues; the second pass writes s
//!   and returns the capturing lambda, which reads "abc" (3) after Use has returned, so the 200 calls
//!   total 600.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    var i := 0;
    while true do
      s := "abc";
      i := i + 1;
      if i < 2 then
        continue;
      end if;
      return lambda() => s.Length;
    end while;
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
