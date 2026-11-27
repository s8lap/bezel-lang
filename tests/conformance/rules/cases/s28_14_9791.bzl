//! case: s28_14_9791
//! doc: spec
//! section: 28.14
//! title: an expression `case` returning a call-bounded parameter in its default arm is rejected
//! rule: returned, captured by a closure that itself escapes the callee (judged by these same rules, applied transitively)
//! cites: 28.14, 19.2
//! expect: reject
//! diagnostic: call-bounded
//! notes: Harvested from the #9675 review (r43-rev-c173-9675, probe default arm of a guarded case).
//!   The accepting twins (arms with only fresh lambdas) are not harvested: any expression `case`
//!   in a callee with a function-typed parameter leaks its caller's closure cell (#9679).
module Conf;

public class Program
  public static method Pick(i: int, p: () -> int): () -> int
    return (case i of var n when n > 100 => lambda() => 11, _ => p);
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
