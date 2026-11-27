//! case: s27_5_9983
//! doc: spec
//! section: 27.5
//! title: a returned capturing lambda bound to a second local and called through both
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter excepted
//!   (below).
//! cites: 27.5
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a9_aliased_closure). `s` is a by-value
//!   parameter of Use: one variable for the whole call, written in a loop and captured by a lambda that
//!   is returned (the issue's shape). The captured variable lives in the closure object after Use
//!   returns (27.5); f and g are the one function value, so each of the three calls reads "abc" (3) and
//!   the 200 iterations total 9 * 200 = 1800.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      s := "abc";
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
      var g := f;
      total := total + f() + g() + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
