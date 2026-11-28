//! case: s28_3_8_9531
//! doc: spec
//! section: 28.3.8
//! title: an int copy of a payload field captured by a closure assigned to an outer local is admitted
//! rule: a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap
//!   capture cell
//! cites: 28.3.8, 27.5, 35.5
//! expect: run
//! stdout: 199
//! issue: 9723
//! notes: Harvested from the #9723 reviews (r43-rev-c190ff-9723, audit/a_int_A; rejected by the pre-fix base). The copy x is an int, which
//!   carries no borrow, so the closure's source set is empty and assigning it to a local declared outside the arm is admitted.
//!   The last pass (i = 199) leaves f capturing 199; f() prints 199. Twin of the Object reject s28_3_8_9537.
module Conf;

public class Box
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Box;

public choice Slot Empty, Has(owned b: Box);
end Slot;

public class Program
  public static method Main()
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < 200 do
      var o := Slot.Has(new Box(i));
      case move o of
        Has(b) => do var x: int := b.v; f := lambda() => x; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
