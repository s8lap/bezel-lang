//! case: s22_3_9886
//! doc: spec
//! section: 22.3
//! title: ref this.F with a read-only callee leaves the field's lambda unchanged (control)
//! rule: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5
//! expect: run
//! output: 5500
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p03_ref_this_readonly). Control (green
//!   before the fix too). RdOnly only reads F, so F() stays r()+10 = n+11 and the method returns
//!   (n+1) + (n+11) + (n+11) = 3n+23; 50 * (23+26+29+32) = 5500.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.RdOnly(ref this.F);
    return r() + a + F();
  end Use;
end Box;

public class Program
  public static method RdOnly(ref f: () -> int)
    var z := f();
  end RdOnly;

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
