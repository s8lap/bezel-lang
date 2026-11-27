//! case: s6_6_9971
//! doc: spec
//! section: 6.6
//! title: `??=` on a non-null function-typed local leaves it unchanged, and the earlier `??` alias is returned
//! rule: `x ??= e` assigns `e` only when `x`'s current value is null, with the typing and ownership
//!   rules of [§7.7](#sec-null-coalescing-and-=).
//! cites: 6.6, 7.7
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe f01). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; t = k ?? g is the lambda returning
//!   1; `g ??= a[0]` does not assign (g non-null); g := lambda 3. The method returns t on even i
//!   and g on odd i: 100*1 + 100*3 = 400. Printed value only (no leak leg in the corpus runner); a
//!   premature release shows as a crash or a wrong total.
module Conf;

public class Program
  public static method RetKept(a: Array<(() -> int)?>, c: bool): (() -> int)?
    var k: (() -> int)? := null;
    var g: (() -> int)? := lambda() => 1;
    var t := k ?? g;
    g ??= a[0];
    g := lambda() => 3;
    if c then return t; end if;
    return g;
  end RetKept;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var r := Program.RetKept(arr, i mod 2 = 0);
      arr.Clear();
      acc := acc + r!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
