//! case: s28_11_9931
//! doc: spec
//! section: 28.11
//! title: a record of the owning-match payload kept in an arm-local collection does not escape the
//!   arm
//! rule: every carried source must provably outlive the collection — statically checked
//! cites: 28.11, 9.7, 35.5
//! expect: run
//! stdout: 19907
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe V25). The collection loc is
//!   declared inside the arm, after b, so every carried source outlives it; nothing leaves the
//!   arm. Trace: the loop adds r.I.v = i per iteration: 19900, plus other.v = 7: 19907. Green
//!   on the base too.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record R(I: Box);

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var other := new Box(7);
    var fs := new Array<() -> int>();
    var ss := new Array<() -> string>();
    var rs := new Array<R>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(var b) => do var loc := new Array<R>(); loc.Add(new R(b)); for var r in loc do total := total + r.I.v; end; end,
        Empty => ()
      end;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
