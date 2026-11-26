//! case: s15_4_9981
//! doc: spec
//! section: 15.4
//! title: a reassigned nested collection literal frees every node of the displaced tree
//! rule: The compiler frees the aggregate — all nodes, one obligation — at that owner's release point.
//! cites: 15.4, 28.7
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9362 review (r43-rev-m169-9362, probe a8_nested). The observable here is the
//!   program completing with the right total over 200 passes; the displaced backing storage of the
//!   previous collection value is released at each reassignment (28.7), a leak the corpus runner cannot
//!   see but a double release or a use of the released storage would show as a crash or a wrong total.
//!   Nested literal nodes are fresh nodes of the aggregate (15.4). Count 2 + st[0].Count 1 = 3 per pass,
//!   600.
module Conf;
import System.Collections;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var st: Array<Array<int>> := [[1], [2, 3]];
      st := [[4], [5]];
      acc := acc + st.Count + st[0].Count;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
