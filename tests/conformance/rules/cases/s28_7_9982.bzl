//! case: s28_7_9982
//! doc: spec
//! section: 28.7
//! title: a collection local passed to a call, then reassigned, is passed again with its new value
//! rule: Assignment to an owned field or owned local disposes the displaced value
//! cites: 28.7, 15.4
//! expect: run
//! stdout: 2000
//! notes: Harvested from the #9362 review (r43-rev-m169-9362, probe a11_passcall). The observable here is the
//!   program completing with the right total over 200 passes; the displaced backing storage of the
//!   previous collection value is released at each reassignment (28.7), a leak the corpus runner cannot
//!   see but a double release or a use of the released storage would show as a crash or a wrong total. 3
//!   + 7 = 10 per pass, 200 x 10 = 2000.
module Conf;
import System.Collections;

public class Program
  public static method Sum(a: Array<int>): int
    var t := 0;
    for var x in a do
      t := t + x;
    end for;
    return t;
  end Sum;

  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var st: Array<int> := [1, 2];
      acc := acc + Program.Sum(st);
      st := [3, 4];
      acc := acc + Program.Sum(st);
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
