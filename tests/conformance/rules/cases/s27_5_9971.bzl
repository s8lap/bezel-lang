//! case: s27_5_9971
//! doc: spec
//! section: 27.5
//! title: a lambda returned from inside a for-in loop reads its captured parameter and the loop variable
//! rule: A lambda captured inside the body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1290
//! notes: Harvested from the #9556 review (r43-rev-m245-9556, probe p3). A parameter
//!   captured by a lambda that is returned from inside a loop. The corpus runner has no leak leg,
//!   so the case pins the printed total and absence of a crash; the leak face is pinned by the
//!   gtest rows of the fix. The returned lambda captures the loop variable x at the iteration that
//!   returns (x = 2), so each call is s.Length + 2: 890 + 400 = 1290.
module Conf;

public class Program
  public static method Use(s: string, xs: Array<int>): () -> int
    for var x in xs do
      if x = 2 then
        return lambda() => s.Length + x;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      using var xs: Array<int> := new Array<int>();
      xs.Add(0); xs.Add(1); xs.Add(2);
      var f := Use(s, xs);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
