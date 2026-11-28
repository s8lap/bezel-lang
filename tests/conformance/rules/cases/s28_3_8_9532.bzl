//! case: s28_3_8_9532
//! doc: spec
//! section: 28.3.8
//! title: an int copy of a payload field captured by a closure added to an outer array is admitted
//! rule: a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap
//!   capture cell
//! cites: 28.3.8, 27.5, 35.5
//! expect: run
//! stdout: 19900
//! issue: 9723
//! notes: Harvested from the #9723 reviews (audit/a_int_C; base-green, a control for the collection shape). Each pass stores a
//!   closure over its own int copy; the sink rule admits a function value whose set is empty. The sum of the copies 0..199 is 19900.
//!   Twin of the Object, Array and function-value rejects s28_3_8_9536, 9538 and 9539.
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
        Has(b) => do var x: int := b.v; fs.Add(lambda() => x); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    var total := 0;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
