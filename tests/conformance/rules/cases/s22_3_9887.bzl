//! case: s22_3_9887
//! doc: spec
//! section: 22.3
//! title: out this.G writes the other field and leaves F's lambda unchanged (control)
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 27.5
//! expect: run
//! output: 5500
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p07_other_field_G). Control (green
//!   before the fix too). Mk writes G only, so F() = n+11 and the method returns 3n+23, total 5500.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.Mk(out this.G);
    return r() + a + F();
  end Use;
end Box;

public class Program
  public static method Mk(out f: () -> int)
    f := lambda() => 9;
  end Mk;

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
