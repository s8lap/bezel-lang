//! case: s5_1_8509
//! doc: spec
//! section: 5.1
//! title: a with-replacement [2]double inline array literal converts long and int elements
//! rule: | `long` | `float`, `double`, `decimal` |
//! cites: 5.1, 15.4
//! expect: run
//! output: True
//!   True
//! issue: 10765
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public record Rec2(A: [2]double, N: int);
public class Program
  public static method Main()
    var r := new Rec2([1.0, 2.0], 1);
    var w := r with (A := [5000000000L, 4]);
    Console.WriteLine(w.A[0] = 5000000000.0);
    Console.WriteLine(w.A[1] = 4.0);
  end Main;
end Program;
