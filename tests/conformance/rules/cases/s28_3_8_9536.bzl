//! case: s28_3_8_9536
//! doc: spec
//! section: 28.3.8
//! title: a closure over an Object-typed borrow of an owning-match payload may not be added to an outer array
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 27.5, 35.5
//! expect: reject
//! diagnostic: stored
//! issue: 9723
//! notes: Harvested from the #9723 reviews (audit/a_object_C; heap-use-after-free on the pre-fix base, 200/200). x is a borrowed local
//!   whose source is b, an owned local of the arm's scope (a captured borrowed local contributes that binding's source), so the closure's set
//!   is non-empty and fs outlives the arm. Accepting twin: s28_3_8_9532 (the same shape over an int copy).
module Conf;

public class Box
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Box;

public choice Slot Empty, Has(owned b: Box);
end Slot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    while i < 200 do
      var o := Slot.Has(new Box(i));
      case move o of
        Has(b) => do var x: Object := b; fs.Add(lambda() => x.ToString().Length); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    var total := 0;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
