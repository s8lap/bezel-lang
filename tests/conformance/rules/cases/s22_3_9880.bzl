//! case: s22_3_9880
//! doc: spec
//! section: 22.3
//! title: out this.F stores a function into the field and the frame's captured local stays usable
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 27.5
//! expect: run
//! output: 4800
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p01_out_this). Trace: n = j mod 4
//!   cycles 0..3 (50 each); r() = n+1; a = F() = r()+10 = n+11; after Mk(out this.F) F() = 9; the
//!   method returns (n+1) + (n+11) + 9 = 2n+21; 50 * (21+23+25+27) = 4800.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.Mk(out this.F);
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
