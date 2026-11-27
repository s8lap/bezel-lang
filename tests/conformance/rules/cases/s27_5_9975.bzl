//! case: s27_5_9975
//! doc: spec
//! section: 27.5
//! title: a lambda captures a function-typed alias, and the alias is reassigned before the lambda runs
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe q21). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; h captures t; t := arr[0] after the
//!   capture is visible inside h (shared variable), so h() calls the lambda returning 2: 400.
//!   Printed value only (no leak leg in the corpus runner); a premature release shows as a crash or
//!   a wrong total.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g: (() -> int)? := lambda() => 1;
      var t := g;
      var h := lambda() => t!();
      g := null;
      t := arr[0];
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
