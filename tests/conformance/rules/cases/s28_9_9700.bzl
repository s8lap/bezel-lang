//! case: s28_9_9700
//! doc: spec
//! section: 28.9
//! title: a function value kept in an outer array stays callable after its local is overwritten
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9621 review (r43-rev-c145-9621, probe p01_outer_array_keep_overwrite). Each
//!   iteration binds g to a lambda returning 1, stores that function value in the outer array, then
//!   overwrites g with a lambda returning 5 and calls it. Function values are runtime-managed (28.9),
//!   so the stored value is unaffected by the overwrite: 200 * 5 in the loop plus 200 * 1 read back =
//!   1200.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    using var keep: Array<(() -> int)?> := new Array<(() -> int)?>();
    for var i in 0 ..< 200 do
      var g: (() -> int)? := lambda() => 1;
      keep.Add(g);
      g := lambda() => 5;
      acc := acc + g!();
    end for;
    for var j in 0 ..< 200 do
      acc := acc + keep[j]!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
