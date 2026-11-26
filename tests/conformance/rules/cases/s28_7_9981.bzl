//! case: s28_7_9981
//! doc: spec
//! section: 28.7
//! title: a collection local reassigned from an empty literal is still a usable collection
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.7, 15.4
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9362 review (r43-rev-m169-9362, probe a7_empty). The observable here is the
//!   program completing with the right total over 200 passes; the displaced backing storage of the
//!   previous collection value is released at each reassignment (28.7), a leak the corpus runner cannot
//!   see but a double release or a use of the released storage would show as a crash or a wrong total.
//!   Each pass sees [5]: 5 + 1 = 6, 200 x 6 = 1200.
module Conf;
import System.Collections;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var st: Array<int> := [1, 2];
      st := [];
      st.Add(5);
      acc := acc + st[0] + st.Count;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
