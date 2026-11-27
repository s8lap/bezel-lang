//! case: s27_5_9982
//! doc: spec
//! section: 27.5
//! title: two lambdas formed in different iterations share one captured parameter
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5
//! expect: run
//! stdout: 3200
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a8_two_closures_cell_shared). `s` is a
//!   by-value parameter of Use: one variable for the whole call, written in a loop and captured by a
//!   lambda that is returned (the issue's shape). Both inner lambdas capture the one variable s, which
//!   holds "abc" when the combined lambda runs: f() + g() = 3 + 13 = 16 and the 200 calls total 3200.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    var f: () -> int := lambda() => 0;
    var g: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "abc";
      if i = 0 then
        f := lambda() => s.Length;
      end if;
      if i = 2 then
        g := lambda() => s.Length + 10;
      end if;
    end for;
    return lambda() => f() + g();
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
