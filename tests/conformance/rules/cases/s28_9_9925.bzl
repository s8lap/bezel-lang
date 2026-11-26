//! case: s28_9_9925
//! doc: spec
//! section: 28.9
//! title: a closure local stored back into the auto-property it was read from and re-read stays callable
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 23.1
//! expect: run
//! stdout: 4000
//! notes: Harvested from the #9317 review (r43-rev-m205-9317, probe p10). f := g.S; g.S := f; f := g.S: f(1) =
//!   10 and g.S(1) = 10; 200 x 20 = 4000.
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
      g.S := f;
      f := g.S;
      t := t + f(1) + g.S(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
