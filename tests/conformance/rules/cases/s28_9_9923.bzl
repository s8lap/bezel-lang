//! case: s28_9_9923
//! doc: spec
//! section: 28.9
//! title: swapping two auto-property function values through a closure local keeps both callable
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 23.1
//! expect: run
//! stdout: 22200
//! notes: Harvested from the #9317 review (r43-rev-m205-9317, probe p08, made observable). g2.S is x + 100 and
//!   g.S is x + 9; after the swap this.S(1) = 101 and o.S(1) = 10; 200 x 111 = 22200.
module Conf;

public class Pair2
  public property S: (int) -> int := lambda(x: int) => x + 9;
  public constructor() end constructor;
  public method Swap(o: Pair2): int
    var f := this.S;
    this.S := o.S;
    o.S := f;
    return this.S(1) + o.S(1);
  end Swap;
end Pair2;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var g := new Pair2();
      using var g2 := new Pair2();
      g2.S := lambda(x: int) => x + 100;
      t := t + g.Swap(g2);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
