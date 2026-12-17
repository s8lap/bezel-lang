//! case: s5_1_8504
//! doc: spec
//! section: 5.1
//! title: a single-element Array<double?> literal converts an int and a float element to the double payload
//! rule: | `int` | `long`, `float`, `double`, `decimal` |
//! cites: 5.1, 15.4
//! expect: run
//! output: True
//!   True
//! issue: 10621
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  public static method Main()
    using var a: Array<double?> := [5];
    using var b: Array<double?> := [0.5f];
    Console.WriteLine((a[0] ?? 0.0) = 5.0);
    Console.WriteLine((b[0] ?? 0.0) = 0.5);
  end Main;
end Program;
