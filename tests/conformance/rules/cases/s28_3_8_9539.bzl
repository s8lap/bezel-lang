//! case: s28_3_8_9539
//! doc: spec
//! section: 28.3.8
//! title: a closure over a function value that captured a payload may not be added to an outer array
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3.8, 27.5, 35.5
//! expect: reject
//! diagnostic: stored
//! issue: 9723
//! notes: Harvested from the #9723 reviews (audit/a_func_C; SEGV on the pre-fix base, 200/200). The inner lambda captures the owned payload
//!   binding b, so its set is b's arm scope; a captured function value contributes its own set, transitively, so the outer closure's set is
//!   non-empty too.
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
        Has(b) => do var x: () -> int := lambda() => b.v; fs.Add(lambda() => x()); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    var total := 0;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
