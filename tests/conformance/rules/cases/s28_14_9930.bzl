//! case: s28_14_9930
//! doc: spec
//! section: 28.14
//! title: a mixed conditional over a call-bounded parameter bound to a local and invoked twice is admitted
//! rule: Within the callee the callback may be invoked, bound to locals, and passed on as an argument to
//!   another call-bounded parameter
//! cites: 28.14, 28.9
//! expect: run
//! output: 1000
//! notes: Harvested from the #9506 review (r43-rev-m219-9506, probe p05). Binding to a local and invoking are
//!   the permitted uses; the conditional takes P: 3 + 2 = 5; 200 x 5 = 1000.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Use(g: (int) -> int): int
    var f := (if true then P else g);
    return f(3) + (if true then P else g)(2);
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
