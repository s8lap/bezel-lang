//! case: s28_9_9921
//! doc: spec
//! section: 28.9
//! title: a closure local bound from a plain function-typed field read and then reassigned stays callable
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3
//! expect: run
//! stdout: 2000
//! notes: Harvested from the #9317 review (r43-rev-m205-9317, probe c01): the plain-field twin of s28_9_9922.
//!   The second read replaces the local; f(1) = 10; 200 x 10 = 2000.
module Conf;

public class GF
  public F: (int) -> int;
  public constructor()
    this.F := lambda(x: int) => x + 9;
  end constructor;
end GF;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var g := new GF();
      using var g2 := new GF();
      var f := g.F;
      f := g2.F;
      t := t + f(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
