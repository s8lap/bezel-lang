//! case: s27_5_9986
//! doc: spec
//! section: 27.5
//! title: a captured parameter written through a ref helper in the loop
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 22.3
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a6_write_via_ref). `s` is a by-value
//!   parameter of Use: one variable for the whole call, written in a loop and captured by a lambda that
//!   is returned (the issue's shape). Admitting twin (green on the base too): the write is made through
//!   a ref alias in a helper, and the lambda formed afterwards reads the written value "abcde" (5): 200
//!   * 5 = 1000.
module Conf;

public class Program
  static method Set(ref t: string)
    t := "abcde";
  end Set;

  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      Set(ref s);
      if i = 1 then
        return lambda() => s.Length;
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
