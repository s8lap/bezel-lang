//! case: s22_3_9888
//! doc: spec
//! section: 22.3
//! title: ref o.F on a different object leaves this object's F lambda unchanged (control)
//! rule: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5
//! expect: run
//! output: 5500
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p12_ref_o). Control (green before the
//!   fix too). Rf writes the other Box's F (c, distinct from b), so b.F() = n+11 and the method
//!   returns 3n+23, total 5500.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.Rf(ref o.F);
    return r() + a + F();
  end Use;
end Box;

public class Program
  public static method Rf(ref f: () -> int)
    f := lambda() => 9;
  end Rf;

  public static method Main(): int
    var total := 0;
    var b := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
