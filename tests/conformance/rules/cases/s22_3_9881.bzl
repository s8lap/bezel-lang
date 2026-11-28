//! case: s22_3_9881
//! doc: spec
//! section: 22.3
//! title: ref this.F with a writing callee stores into the field and the frame's captured local stays
//!   usable
//! rule: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5
//! expect: run
//! output: 4800
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p02_ref_this_write). Same trace as the
//!   out form: Rf writes the 9-lambda through the alias, so F() = 9 and the method returns 2n+21,
//!   total 4800.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.Rf(ref this.F);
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
