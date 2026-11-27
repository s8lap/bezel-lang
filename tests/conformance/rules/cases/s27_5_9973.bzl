//! case: s27_5_9973
//! doc: spec
//! section: 27.5
//! title: 200 lambdas returned from a loop over an int parameter and kept in an array are called later
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9556 review (r43-rev-m245-9556, probe p7). A parameter
//!   captured by a lambda that is returned from inside a loop. The corpus runner has no leak leg,
//!   so the case pins the printed total and absence of a crash; the leak face is pinned by the
//!   gtest rows of the fix. The lambda returned at i = 1 reads a + i = j + 1; all 200 are stored
//!   first and called afterwards: sum of (j+1) over 0..199 is 20100.
module Conf;

public class Program
  public static method Use(a: int, n: int): () -> int
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => a + i;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    using var fs: Array<() -> int> := new Array<() -> int>();
    for var j in 0 ..< 200 do
      fs.Add(Use(j, 3));
    end for;
    for var j in 0 ..< 200 do
      total := total + fs[j]();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
