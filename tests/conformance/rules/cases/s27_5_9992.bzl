//! case: s27_5_9992
//! doc: spec
//! section: 27.5
//! title: a capturer stored into a nullable function-typed field keeps the captured local usable
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 20798
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe t03_nullable_capturer). F is null
//!   until n = 1 (null reads contribute 0). n = j mod 4 cycles 0..3, 50 times each. The stored w is
//!   built at n = 1 and reads r() + 100 = 102; the loop adds f() = r() (n+1) + F(). Iteration 0: 1 +
//!   0 (F still the initial lambda); then 2+102, 3+102, 4+102 = 321 ... computed: first cycle
//!   1+104+105+106 = 316, every later cycle 103+104+105+106 = 418, so 316 + 49 * 418 = 20798.
module Conf;

public class Holder
  public F: (() -> int)? := null;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    if n = 1 then
      h.F := w;
    end if;
    return r;
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      var f := Use(j mod 4, h);
      total := total + f() + (h.F?() ?? 0);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
