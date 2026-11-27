//! case: s27_5_9970
//! doc: spec
//! section: 27.5
//! title: a lambda returned from inside a for loop still reads its captured string parameter
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 890
//! notes: Harvested from the #9556 review (r43-rev-m245-9556, probe p1). A parameter
//!   captured by a lambda that is returned from inside a loop. The corpus runner has no leak leg,
//!   so the case pins the printed total and absence of a crash; the leak face is pinned by the
//!   gtest rows of the fix. The lambda reads s.Length; s is `zz` plus the decimal index j, so the
//!   lengths sum to 200*2 plus 10*1+90*2+100*3 digits: 890.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => s.Length;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
