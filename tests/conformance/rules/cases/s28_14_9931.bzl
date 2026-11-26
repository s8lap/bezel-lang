//! case: s28_14_9931
//! doc: spec
//! section: 28.14
//! title: a mixed conditional over a call-bounded parameter is passed on to another call-bounded parameter
//! rule: Within the callee the callback may be invoked, bound to locals, and passed on as an argument to
//!   another call-bounded parameter
//! cites: 28.14, 28.9
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9506 review (r43-rev-m219-9506, probe p11). The conditional takes P and Take
//!   invokes it: P(2) = 2; 200 x 2 = 400.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Take(h: (int) -> int): int => h(2);
  static method Use(g: (int) -> int): int
    return Take((if true then P else g));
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
