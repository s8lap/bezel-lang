//! case: s27_5_9974
//! doc: spec
//! section: 27.5
//! title: two lambdas of one function, one captured in the loop body and one returned, keep separate values
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 9700
//! notes: Harvested from the #9556 review (r43-rev-m245-9556, probe p6 (control, green on
//!   base too)). A parameter captured by a lambda that is returned from inside a loop. The corpus
//!   runner has no leak leg, so the case pins the printed total and absence of a crash; the leak
//!   face is pinned by the gtest rows of the fix. With L = s.Length: the hit path returns 2L+keep
//!   with keep = L + (L+1) = 2L+1 (4L+1); the other path ends loop with keep = 3L+3, adds L,
//!   returns L+keep = 5L+3. Per j one call hits and one does not: 10L+4; summed over 200 values (L
//!   total 890): 8900 + 800 = 9700.
module Conf;

public class Program
  public static method Use(s: string, n: int, hit: bool): () -> int
    var keep := 0;
    for var i in 0 ..< n do
      var g := lambda() => s.Length + i;
      keep := keep + g();
      if hit and i = 1 then
        return lambda() => s.Length * 2 + keep;
      end if;
    end for;
    keep := keep + s.Length;
    return lambda() => s.Length + keep;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3, j mod 2 = 0);
      var g := Use(s, 3, j mod 2 = 1);
      total := total + f() + g() + s.Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
