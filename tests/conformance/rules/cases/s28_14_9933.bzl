//! case: s28_14_9933
//! doc: spec
//! section: 28.14
//! title: a local function value that is no parameter may be merged with a static method reference and stored
//! rule: stored into any collection, a local one included
//! cites: 28.14, 28.3.8
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9506 review (r43-rev-m219-9506, probe p15). The bar applies to a call-bounded
//!   parameter, and h is an ordinary local lambda: the conditional takes P and the stored P(1) = 1; 200 x
//!   1 = 200. Accepting twin of s28_14_9935.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Use(g: (int) -> int): int
    var arr: Array<(int) -> int> := [];
    var h := lambda(x: int) => x + 1;
    var f := (if true then P else h);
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
