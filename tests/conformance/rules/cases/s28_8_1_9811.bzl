//! case: s28_8_1_9811
//! doc: spec
//! section: 28.8.1
//! title: a marked `case` arm result transfers the arm's local into an `owned` argument
//! rule: `move x` as an if-expression branch or an expression-`case` arm result
//! cites: 28.8.1, 28.3, A.7
//! expect: run
//! output: 8
//!   9
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Accepting twin of
//!   s28_8_1_9810: the marker moves onto each arm result (K3.4, the marked arm transfer).
//!   Trace: Pick(true) takes p, V 8; Pick(false) takes q, V 9; the unselected local is
//!   auto-dropped.
module Conf;
import System;

public class Pt
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Pt;

public class Program
  public static method Take(owned p: Pt): int
    using var h := move p;
    return h.V;
  end Take;

  public static method Pick(c: bool): int
    var p := new Pt(8);
    var q := new Pt(9);
    return Take((case c of true => move p, false => move q));
  end Pick;

  public static method Main(): int
    Console.WriteLine(Pick(true));
    Console.WriteLine(Pick(false));
    return 0;
  end Main;
end Program;
