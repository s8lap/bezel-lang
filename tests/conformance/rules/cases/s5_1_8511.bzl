//! case: s5_1_8511
//! doc: spec
//! section: 5.1
//! title: an instance field [N]long? and [N]double? initializer converts int and float and keeps null
//! rule: | `float` | `double` |
//! cites: 5.1, 15.1, 15.4
//! expect: run
//! output: 7
//!   -1
//!   True
//!   True
//! issue: 10766
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Box
  public ns: [3]long? := [5, null, 7];
  public ds: [2]double? := [5, 0.5f];
end Box;
public class Program
  public static method Main()
    using var b := new Box();
    Console.WriteLine(b.ns[2] ?? 0L);
    Console.WriteLine(b.ns[1] ?? -1L);
    Console.WriteLine((b.ds[0] ?? -1.0) = 5.0);
    Console.WriteLine((b.ds[1] ?? -1.0) = 0.5);
  end Main;
end Program;
