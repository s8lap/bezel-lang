//! case: s5_1_8502
//! doc: spec
//! section: 5.1
//! title: an Array<long?> literal converts an int element to long? and keeps a null element null
//! rule: | `int` | `long`, `float`, `double`, `decimal` |
//! cites: 5.1, 15.4
//! expect: run
//! stdout: 5|-1|7
//! issue: 10621
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  public static method Main()
    using var a: Array<long?> := [5, null, 7];
    Console.WriteLine($"{a[0] ?? 0L}|{a[1] ?? -1L}|{a[2] ?? 0L}");
  end Main;
end Program;
