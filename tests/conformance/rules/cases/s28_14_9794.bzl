//! case: s28_14_9794
//! doc: spec
//! section: 28.14
//! title: a local aliasing an expression `case` that includes a call-bounded parameter may not be returned
//! rule: returned, captured by a closure that itself escapes the callee (judged by these same rules, applied transitively)
//! cites: 28.14, 19.2
//! expect: reject
//! diagnostic: call-bounded
//! notes: Harvested from the #9675 review (r43-rev-c173-9675, probe local alias then return). Binding
//!   the case result to a local is admitted (28.14: bound to locals); returning the local returns
//!   p. The accepting twins (arms with only fresh lambdas) are not harvested: any expression
//!   `case` in a callee with a function-typed parameter leaks its caller's closure cell (#9679).
module Conf;

public class Program
  public static method Pick(i: int, p: () -> int): () -> int
    var q := (case i mod 2 of 0 => p, _ => lambda() => 11);
    return q;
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
