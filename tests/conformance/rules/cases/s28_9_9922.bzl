//! case: s28_9_9922
//! doc: spec
//! section: 28.9
//! title: a closure local read from an auto-property keeps the old function after the property is reassigned
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 23.1
//! expect: run
//! stdout: 22200
//! notes: Harvested from the #9317 review (r43-rev-m205-9317, probe p02). f is bound before the property is
//!   reassigned, so f(1) = 1 + 9 = 10 and g.S(1) = 1 + 100 = 101; 200 x 111 = 22200. The old value must
//!   stay alive for f while the property holds the new one.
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
      var f := g.S;
      g.S := lambda(x: int) => x + 100;
      t := t + f(1) + g.S(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
