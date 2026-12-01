//! case: s28_3_8_9963
//! doc: spec
//! section: 28.3.8
//! title: a closure stored in a collection captures a choice built from an owning-match payload
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 35.5, 35.4
//! expect: reject
//! diagnostic: outlive
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe X02). CB.Has(w: Box) holds its
//!   payload as a borrow, so the captured choice x carries the source b, an owned local of the
//!   arm body's scope; the stored closure over it has a non-empty source set. Delete test:
//!   without ss.Add the program compiles. Green on staging (fix #9751).
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record R(I: Box);
public choice CB
  None,
  Has(w: Box);
end CB;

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
        Has(var b) => do var x := CB.Has(b); ss.Add(lambda() => $"{(case x of Has(var w) => w.v, None => 0)}"); end,
        Empty => ()
      end;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
