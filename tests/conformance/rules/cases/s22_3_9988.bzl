//! case: s22_3_9988
//! doc: spec
//! section: 22.3
//! title: out s.F where s is read from a field holding this keeps the captured local usable
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! output: 4800
//! notes: Harvested from the #9833 review (r43-rev-c253-9833, probe q2_field_holds_this). Self := this was
//!   stored just before, so s denotes this and the out argument writes this.F. Trace (alias of this):
//!   n = j mod 4 cycles 0..3, 50 times each. r() = n+1; F is set to a lambda reading r, a = F() =
//!   n+11. The out/ref call writes the SAME field F (the alias denotes this) so F() afterwards is 9.
//!   The method returns (n+1) + (n+11) + 9 = 2n+21; sum over n = 0..3 is 96; 50 * 96 = 4800. r is
//!   still in scope at the final r(), so reading it must be valid.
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
    var s := Self;
    if s <> null then Program.Mk(out s.F); end if;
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
