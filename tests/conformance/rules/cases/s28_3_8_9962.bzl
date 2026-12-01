//! case: s28_3_8_9962
//! doc: spec
//! section: 28.3.8
//! title: a closure stored in a collection captures a record built from an owning-match payload
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 35.5, 9.7
//! expect: reject
//! diagnostic: outlive
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, the issue's own repro, probe X01). In
//!   the arm, b is an owned local of the arm body's scope (35.5). The record R(I: Box) holds b
//!   as a borrow, and the lambda captures x, a local of a value type that holds borrows, so
//!   its source set is {b} (Provenance clause 1). fs is a collection, so the sink rule forbids
//!   the store. Delete test: without fs.Add the program compiles. Green on staging (fix
//!   #9751).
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
        Has(var b) => do var x := new R(b); fs.Add(lambda() => x.I.v); end,
        Empty => ()
      end;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
