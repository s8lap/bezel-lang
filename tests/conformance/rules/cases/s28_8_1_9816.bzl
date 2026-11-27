//! case: s28_8_1_9816
//! doc: spec
//! section: 28.8.1
//! title: marked `if` branches over a null test transfer into an `owned` argument
//! rule: `move x` as an if-expression branch or an expression-`case` arm result
//! cites: 28.8.1, 28.3, A.7
//! expect: run
//! output: 8
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Accepting twin of
//!   s28_8_1_9815. Trace: n is null, so the else branch moves p; V is 8.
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
    var n: Pt? := null;
    var p := new Pt(8);
    return Take((if n <> null then move n! else move p));
  end Pick;

  public static method Main(): int
    Console.WriteLine(Pick(true));
    return 0;
  end Main;
end Program;
