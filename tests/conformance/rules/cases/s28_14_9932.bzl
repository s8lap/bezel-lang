//! case: s28_14_9932
//! doc: spec
//! section: 28.14
//! title: storing the invoked result of a call-bounded parameter in a collection is admitted
//! rule: Within the callee the callback may be invoked, bound to locals, and passed on as an argument to
//!   another call-bounded parameter
//! cites: 28.14
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9506 review (r43-rev-m219-9506, probe p14). The stored element is an int, the
//!   result of invoking g, not the callback: g(1) = 7; 200 x 7 = 1400. Accepting twin of s28_14_9934.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method Use(g: (int) -> int): int
    var arr: Array<int> := [];
    arr.Add((if true then g(1) else 2));
    return arr[0];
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
