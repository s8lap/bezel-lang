//! case: s28_3_8_9538
//! doc: spec
//! section: 28.3.8
//! title: a closure over an Array borrow of a payload field may not be added to an outer array
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 27.5, 35.5
//! expect: reject
//! diagnostic: stored
//! issue: 9723
//! notes: Harvested from the #9723 reviews (audit/a_arrint_C; heap-use-after-free on the pre-fix base). x borrows b's field b.arr, so it carries
//!   b's source; the closure that captures x has a non-empty set and may not be stored in fs.
module Conf;

public class Box
  public v: int;
  public owned arr: Array<int>;
  public constructor(v: int)
    this.v := v;
    this.arr := new Array<int>();
    this.arr.Add(v);
  end constructor;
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
        Has(b) => do var x: Array<int> := b.arr; fs.Add(lambda() => x[0]); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    var total := 0;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
