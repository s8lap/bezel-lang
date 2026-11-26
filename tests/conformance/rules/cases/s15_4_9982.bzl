//! case: s15_4_9982
//! doc: spec
//! section: 15.4
//! title: an Array of fresh class elements reassigned twice in a row stays correct
//! rule: The compiler frees the aggregate — all nodes, one obligation — at that owner's release point.
//! cites: 15.4, 28.7
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9362 review (r43-rev-m169-9362, probe b5_twice_class). The observable here is
//!   the program completing with the right total over 200 passes; the displaced backing storage of the
//!   previous collection value is released at each reassignment (28.7, 15.4), a leak the corpus runner
//!   cannot see but a double release or a use of the released storage would show as a crash or a wrong
//!   total. Count 2 + st[1].V 4 = 6 per pass, 1200.
module Conf;
import System.Collections;

public class Rec
  public V: int := 0;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Rec;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var st: Array<Rec> := [new Rec(1)];
      st := [new Rec(2)];
      st := [new Rec(3), new Rec(4)];
      acc := acc + st.Count + st[1].V;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
