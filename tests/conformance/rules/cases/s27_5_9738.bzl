//! case: s27_5_9738
//! doc: spec
//! section: 27.5
//! title: a closure stored in a closure that outlives its maker sees the shared written cell
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 170
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe
//!   r25_closure_in_outliving_closure_two; calls are sequenced as statements).
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
  public w: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Make(h: Holder, n: int)
    var s := "a" + n.ToString();
    var f: () -> int := lambda() => s.Length;
    h.fn := lambda() => f() + 1;
    h.w := lambda() => do s := s + "q"; return 0; end;
    s := "bbb" + n.ToString();
  end Make;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      Program.Make(h, i);
      total += h.fn();
      total += h.w();
      total += h.fn();
      h.w := lambda() => 3;
      total += h.fn();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
