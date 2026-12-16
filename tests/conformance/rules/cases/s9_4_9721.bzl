//! case: s9_4_9721
//! doc: spec
//! section: 9.4
//! title: a nested-scope function local stored into an outer record's field is still
//!   callable after the scope
//! rule: an external store through a named binding's lvalue chain — `r.X := 5` on a
//!   settable auto-property — remains legal, the store landing in `r`'s storage
//! cites: 9.4, 28.9
//! expect: run
//! output: 10
//! issue: 10525
//! notes: Harvested from the r47 rev-c-hB review (#10525, probe issue repro 2,
//!   simplified).
module Conf;
// trace: i = 0 and 2 store x * 3 into b.F, read after the if: 3 each; i = 1 and 3 keep the default x * 2: 2 each; total 3 + 2 + 3 + 2 = 10.
public record BQ
  public F: (int) -> int := lambda(x: int) => x * 2;
end BQ;
public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 4 do
      var b := new BQ();
      if i mod 2 = 0 then
        var gl := lambda(x: int) => x * 3;
        b.F := gl;
      end if;
      acc := acc + b.F(1);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
