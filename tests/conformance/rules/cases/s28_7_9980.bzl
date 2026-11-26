//! case: s28_7_9980
//! doc: spec
//! section: 28.7
//! title: a reassigned Array<int> local in an inner loop completes with the right total
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.7, 28.3
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9362 review (r43-rev-m169-9362, probe a2_loop). The observable here is the
//!   program completing with the right total over 200 passes; the displaced backing storage of the
//!   previous collection value is released at each reassignment (28.7), a leak the corpus runner cannot
//!   see but a double release or a use of the released storage would show as a crash or a wrong total.
//!   Each pass ends with a two-element array: 200 x 2 = 400.
module Conf;
import System.Collections;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var st: Array<int> := new Array<int>();
      for var j in 0 ..< 3 do
        st := [j, j + 1];
      end for;
      acc := acc + st.Count;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
