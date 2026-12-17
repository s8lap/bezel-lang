//! case: s5_1_8505
//! doc: spec
//! section: 5.1
//! title: a method returning [2]double converts long elements of a returned inline array literal
//! rule: | `long` | `float`, `double`, `decimal` |
//! cites: 5.1, 15.1, 15.4
//! expect: run
//! output: True
//!   True
//! issue: 10761
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  public static method F(): [2]double
    return [5000000000L, 1L];
  end F;
  public static method Main()
    var x := Program.F();
    Console.WriteLine(x[0] = 5000000000.0);
    Console.WriteLine(x[1] = 1.0);
  end Main;
end Program;
