//! case: s28_8_1_9813
//! doc: spec
//! section: 28.8.1
//! title: marked `if` branches transfer the branch's local into an `owned` argument
//! rule: `move x` as an if-expression branch or an expression-`case` arm result
//! cites: 28.8.1, 28.3, A.7
//! expect: run
//! output: 8
//!   9
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Accepting twin of
//!   s28_8_1_9812 and s28_8_1_9814. Trace: Pick(true) takes p, V 8; Pick(false) takes q, V
//!   9.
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
    return Take((if c then move p else move q));
  end Pick;

  public static method Main(): int
    Console.WriteLine(Pick(true));
    Console.WriteLine(Pick(false));
    return 0;
  end Main;
end Program;
