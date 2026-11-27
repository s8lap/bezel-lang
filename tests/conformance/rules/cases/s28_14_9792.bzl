//! case: s28_14_9792
//! doc: spec
//! section: 28.14
//! title: an expression `case` in an if-expression arm that returns a call-bounded parameter is rejected
//! rule: returned, captured by a closure that itself escapes the callee (judged by these same rules, applied transitively)
//! cites: 28.14, 19.2
//! expect: reject
//! diagnostic: call-bounded
//! notes: Harvested from the #9675 review (r43-rev-c173-9675, probe case nested in an if arm).  The
//!   accepting twins (arms with only fresh lambdas) are not harvested: any expression `case` in a
//!   callee with a function-typed parameter leaks its caller's closure cell (#9679).
module Conf;

public class Program
  public static method Pick(i: int, p: () -> int): () -> int
    return (if i > 5 then (case i of 7 => p, _ => lambda() => 3) else lambda() => 11);
  end Pick;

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
