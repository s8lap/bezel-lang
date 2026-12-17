//! case: s5_1_8501
//! doc: spec
//! section: 5.1
//! title: a local [2]long? inline array literal converts an int element to long? and keeps a null element null
//! rule: | `int` | `long`, `float`, `double`, `decimal` |
//! cites: 5.1, 15.1, 15.4
//! expect: run
//! stdout: 5|-1
//! issue: 10620
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  public static method Main()
    var g: [2]long? := [5, null];
    Console.WriteLine($"{g[0] ?? 0L}|{g[1] ?? -1L}");
  end Main;
end Program;
