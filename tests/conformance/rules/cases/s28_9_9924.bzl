//! case: s28_9_9924
//! doc: spec
//! section: 28.9
//! title: a closure local bound from a conditional of two auto-property reads, then reassigned, stays callable
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 23.1
//! expect: run
//! stdout: 20200
//! notes: Harvested from the #9317 review (r43-rev-m205-9317, probe p07, made observable). The local is bound
//!   to one of two property reads and then reassigned to g2.S, whose function is x + 100; f(1) = 101; 200
//!   x 101 = 20200.
module Conf;

public class GN
  public property S: (int) -> int := lambda(x: int) => x + 9;
  public constructor() end constructor;
end GN;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var g := new GN();
      using var g2 := new GN();
      g2.S := lambda(x: int) => x + 100;
      var f := (if i < 100 then g.S else g2.S);
      f := g2.S;
      t := t + f(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
