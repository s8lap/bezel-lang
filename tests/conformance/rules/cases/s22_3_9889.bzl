//! case: s22_3_9889
//! doc: spec
//! section: 22.3
//! title: out this.F in an iterator body leaves the frame's captured local usable across the yields
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 27.5, 29.2
//! expect: run
//! output: 4800
//! notes: Harvested from the #9769 review (r43-rev-c246-9769, probe p16_iter_out). The async half of the
//!   probe is left out. Per j: first yield r() + a = (n+1) + (n+11) = 2n+12, second yield F() = 9
//!   after Mk; so 2n+21 per j, total 4800.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;

  public method It(n: int): IEnumerable<int>
    var r := lambda() => n + 1;
    F := lambda() => r() + 10;
    var a := F();
    Program.Mk(out this.F);
    yield return r() + a;
    yield return F();
  end It;
end Box;

public class Program
  public static method Mk(out f: () -> int)
    f := lambda() => 9;
  end Mk;

  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var j in 0 ..< 200 do
      for var x in b.It(j mod 4) do
        total := total + x;
      end for;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
