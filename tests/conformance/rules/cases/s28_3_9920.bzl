//! case: s28_3_9920
//! doc: spec
//! section: 28.3
//! title: a conditional of two static method references stored in a local array carries no borrow
//! rule: a static method reference carries the empty set
//! cites: 28.3.8, 28.14
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9506 review (r43-rev-m219-9506, probe p03). Both arms are static method
//!   references, so the merged value carries the empty set and may be stored although the enclosing
//!   parameter g is call-bounded; the stored P(1) = 1; 200 x 1 = 200. Accepting twin of s28_14_9934,
//!   s28_14_9935, s28_14_9936, s28_14_9937.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Use(g: (int) -> int): int
    var arr: Array<(int) -> int> := [];
    var f := (if true then P else Q);
    arr.Add(f);
    return arr[0](1);
  end Use;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x * 7;
      t := t + Program.Use(g);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
