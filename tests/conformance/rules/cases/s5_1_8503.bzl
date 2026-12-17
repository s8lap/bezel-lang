//! case: s5_1_8503
//! doc: spec
//! section: 5.1
//! title: an Array<double?> literal converts long, float and int elements to the double payload
//! rule: | `long` | `float`, `double`, `decimal` |
//! cites: 5.1, 15.4
//! expect: run
//! output: True
//!   True
//!   True
//! issue: 10621
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  public static method Main()
    using var e: Array<double?> := [5000000000L, 0.5f, 3];
    Console.WriteLine((e[0] ?? 0.0) = 5000000000.0);
    Console.WriteLine((e[1] ?? 0.0) = 0.5);
    Console.WriteLine((e[2] ?? 0.0) = 3.0);
  end Main;
end Program;
