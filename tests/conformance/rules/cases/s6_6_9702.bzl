//! case: s6_6_9702
//! doc: spec
//! section: 6.6
//! title: ??= from a field's function value keeps the value after the field is cleared
//! rule: **`??=`** is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current value is
//!   null
//! cites: 6.6, 7.7, 28.9
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9621 review (r43-rev-c145-9621, probe
//!   p33_coalesce_from_field_then_field_cleared). g is null, so `g ??= box.f` assigns the field's
//!   current function value (the 3-lambda) to g. The field is then set to null, but g holds its own
//!   copy of the function value: g! returns 3 each round, 200 * 3 = 600.
module Conf;

public class Box
  public f: (() -> int)? := null;
end Box;

public class Program
  public static method Main(): int
    var acc := 0;
    using var box := new Box();
    for var i in 0 ..< 200 do
      box.f := lambda() => 3;
      var g: (() -> int)? := lambda() => 1;
      g := null;
      g ??= box.f;
      box.f := null;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
