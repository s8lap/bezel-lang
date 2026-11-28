//! case: s22_3_9883
//! doc: spec
//! section: 22.3
//! title: out this.F in a derived class method over an inherited field keeps the captured local usable
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 27.5
//! expect: run
//! output: 4800
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p15_derived). Sub inherits F from Box;
//!   Use2 follows the p01 trace (r() = n+1, a = n+11, F() = 9 after Mk), returning 2n+21; total 4800.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Box;

public class Sub: Box
  public method Use2(n: int): int
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.Mk(out this.F);
    return r() + a + F();
  end Use2;
end Sub;

public class Program
  public static method Mk(out f: () -> int)
    f := lambda() => 9;
  end Mk;

  public static method Main(): int
    var total := 0;
    var b := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + new Sub().Use2(j mod 4);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
