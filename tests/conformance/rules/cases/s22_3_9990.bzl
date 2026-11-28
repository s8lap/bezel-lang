//! case: s22_3_9990
//! doc: spec
//! section: 22.3
//! title: out o.F on a genuinely different object leaves this.F and the captured local usable
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! output: 5500
//! notes: Harvested from the #9833 review (r43-rev-c253-9833, probe q6_true_other). Control: o is a
//!   different Box (c), the out argument writes c.F. Trace (other object): the out/ref call writes a
//!   different object's F, so this.F still reads r and F() = n+11 at the end. The method returns
//!   (n+1) + (n+11) + (n+11) = 3n+23; sum over n = 0..3 is 110; 50 * 110 = 5500.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public Self: Box? := null;

  public method Use(n: int, o: Box): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Self := this;
    var me := this;
    Program.Mk(out o.F);
    return r() + a + F();
  end Use;
end Box;

public class Program
  public static method Mk(out f: () -> int)
    f := lambda() => 9;
  end Mk;

  public static method Rf(ref f: () -> int)
    f := lambda() => 9;
  end Rf;

  public static method Main(): int
    var total := 0;
    var b: Box := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
