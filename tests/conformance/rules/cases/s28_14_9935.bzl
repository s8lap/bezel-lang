//! case: s28_14_9935
//! doc: spec
//! section: 28.14
//! title: a mixed conditional over a local alias of a call-bounded parameter, then stored, is rejected
//! rule: stored into any collection, a local one included
//! cites: 28.14, 28.3.8
//! expect: reject
//! diagnostic: call-bounded
//! notes: Harvested from the #9506 review (r43-rev-m219-9506, probe p12). The call-bounded parameter g reaches
//!   the array through the stored value, which 28.14 forbids; the file has no other error. Accepting
//!   twin: s28_14_9933.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Use(g: (int) -> int): int
    var arr: Array<(int) -> int> := [];
    var h := g;
    var f := (if true then P else h);
    arr.Add(f);
    return 0;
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
