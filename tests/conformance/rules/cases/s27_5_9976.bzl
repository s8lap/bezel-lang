//! case: s27_5_9976
//! doc: spec
//! section: 27.5
//! title: a lambda captures a variable that `??=` left unchanged and the variable is then reassigned
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 6.6
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe f03). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; t = k ?? g is lambda 1; g ??= arr[0]
//!   does not assign; h captures g; g := lambda 3 is visible to h: t!() + h() = 1 + (3+1) = 5,
//!   200*5 = 1000. Printed value only (no leak leg in the corpus runner); a premature release shows
//!   as a crash or a wrong total.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var k: (() -> int)? := null;
      var g: (() -> int)? := lambda() => 1;
      var t := k ?? g;
      g ??= arr[0];
      var h := lambda() => g!() + 1;
      g := lambda() => 3;
      acc := acc + t!() + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
