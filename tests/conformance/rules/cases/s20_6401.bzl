//! case: s20_6401
//! doc: spec
//! section: 20
//! title: a marked branch moves an owned parameter, and the other branch leaves it to the scope end
//! rule: the marked branch `move x` — `x` a local binding or `owned` parameter — transfers, consuming on the path where its branch is selected
//! cites: 20, 36.4, 38.4
//! expect: run
//! output: drop 1
//!   2
//!   drop 2
//!   1
//!   drop 1
module Conf;

public class W
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor
    Console.WriteLine($"drop {N}");
  end destructor;
end W;

public class Program
  static method Pick(owned a: W, keep: bool): owned W
    return (if keep then move a else new W(2));
  end Pick;

  static method Show(keep: bool)
    using var w := Pick(new W(1), keep);
    Console.WriteLine(w.N);
  end Show;

  public static method Main()
    Show(false);
    Show(true);
  end Main;
end Program;
