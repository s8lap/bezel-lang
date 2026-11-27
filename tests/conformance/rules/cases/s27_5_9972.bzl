//! case: s27_5_9972
//! doc: spec
//! section: 27.5
//! title: a lambda returned from nested loops reads two captured parameters, one also read afterwards
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 3850
//! notes: Harvested from the #9556 review (r43-rev-m245-9556, probe p5). A parameter
//!   captured by a lambda that is returned from inside a loop. The corpus runner has no leak leg,
//!   so the case pins the printed total and absence of a crash; the leak face is pinned by the
//!   gtest rows of the fix. Per j: f() = len(s)+len(t) = (2+d)+(1+d) = 3+2d, called twice, plus
//!   t.Length (1+d): 7+5d; summed over 200 values (digit total 490): 1400 + 2450 = 3850.
module Conf;

public class Program
  public static method Use(s: string, t: string, n: int): () -> int
    for var i in 0 ..< n do
      for var j in 0 ..< n do
        if i = 1 and j = 1 then
          return lambda() => s.Length + t.Length;
        end if;
      end for;
    end for;
    return lambda() => t.Length;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var t := "q" + j.ToString();
      var f := Use(s, t, 3);
      total := total + f() + f() + t.Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
