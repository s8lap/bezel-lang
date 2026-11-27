//! case: s6_6_9970
//! doc: spec
//! section: 6.6
//! title: `??=` through a function-typed alias assigns only when the alias is null
//! rule: `x ??= e` assigns `e` only when `x`'s current value is null, with the typing and ownership
//!   rules of [§7.7](#sec-null-coalescing-and-=).
//! cites: 6.6, 28.9
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe q22). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; t is null when `t ??= g` runs, so t
//!   takes g's current lambda (returns 4); g := null afterwards does not affect t: 200*4 = 800.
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
      var g := arr[0];
      var t := g;
      g := lambda() => 4;
      t := null;
      t ??= g;
      g := null;
      arr.Clear();
      acc := acc + t!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
