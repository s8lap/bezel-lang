//! case: s5_1_8506
//! doc: spec
//! section: 5.1
//! title: an instance field [2]double initializer converts long and float elements to double
//! rule: | `float` | `double` |
//! cites: 5.1, 15.1, 15.4
//! expect: run
//! output: True
//!   True
//! issue: 10761
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Box
  public data: [2]double := [5000000000L, 0.5f];
end Box;
public class Program
  public static method Main()
    using var b := new Box();
    Console.WriteLine(b.data[0] = 5000000000.0);
    Console.WriteLine(b.data[1] = 0.5);
  end Main;
end Program;
