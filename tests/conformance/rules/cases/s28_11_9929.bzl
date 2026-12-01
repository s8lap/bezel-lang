//! case: s28_11_9929
//! doc: spec
//! section: 28.11
//! title: a record rebuilt with the payload as a borrow is stored in a collection
//! rule: every carried source must provably outlive the collection — statically checked
//! cites: 28.11, 9.7, 35.5
//! expect: reject
//! diagnostic: outlive
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe X03). new R(other) with(I := b)
//!   replaces the borrow of other with a borrow of b, an owned local of the arm body's scope,
//!   so the stored record carries b, which does not outlive rs. Delete test: without rs.Add
//!   the program compiles. Green on staging (fix #9751).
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
        Has(var b) => do var x := new R(other) with(I := b); rs.Add(x); end,
        Empty => ()
      end;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
