//! case: s28_9_9920
//! doc: spec
//! section: 28.9
//! title: a closure local bound from a function-typed auto-property read stays callable across 200 iterations
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 23.1
//! expect: run
//! stdout: 2000
//! notes: Harvested from the #9317 review (r43-rev-m205-9317, probe c02). The auto-property read is a copy of
//!   a runtime-managed function value (28.9), so the local keeps it. f(1) = 1 + 9 = 10; 200 x 10 = 2000.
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
      t := t + f(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
