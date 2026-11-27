//! case: s28_14_9793
//! doc: spec
//! section: 28.14
//! title: an arrow-bodied method whose expression `case` returns a call-bounded parameter is rejected
//! rule: returned, captured by a closure that itself escapes the callee (judged by these same rules, applied transitively)
//! cites: 28.14, 19.2
//! expect: reject
//! diagnostic: call-bounded
//! notes: Harvested from the #9675 review (r43-rev-c173-9675, probe arrow-body spelling).  The
//!   accepting twins (arms with only fresh lambdas) are not harvested: any expression `case` in a
//!   callee with a function-typed parameter leaks its caller's closure cell (#9679).
module Conf;

public class Program
  public static method Pick(i: int, p: () -> int): () -> int =>
    (case i mod 2 of 0 => p, _ => lambda() => 11);

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var f: () -> int := lambda() => 5;
      var r := Program.Pick(i, f);
      t := t + r();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
