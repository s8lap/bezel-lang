//! case: s5_1_8507
//! doc: spec
//! section: 5.1
//! title: a method argument [2]double inline array literal converts long and float elements to double
//! rule: | `float` | `double` |
//! cites: 5.1, 15.4
//! expect: run
//! output: True
//!   True
//! issue: 10761
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  public static method Show(a: [2]double)
    Console.WriteLine(a[0] = 5000000000.0);
    Console.WriteLine(a[1] = 0.5);
  end Show;
  public static method Main()
    Program.Show([5000000000L, 0.5f]);
  end Main;
end Program;
