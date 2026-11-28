//! case: s28_3_8_9533
//! doc: spec
//! section: 28.3.8
//! title: a nullable int copy of a payload field captured by a closure assigned to an outer local is admitted
//! rule: a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap
//!   capture cell
//! cites: 28.3.8, 27.5, 35.5
//! expect: run
//! stdout: 199
//! issue: 9723
//! notes: Harvested from the #9723 reviews (old/p21; rejected by the pre-fix base). An int? is a value type that holds no borrow.
//!   The last pass leaves f capturing Some(199); `v ?? 0` is 199.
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
        Has(b) => do var v: int? := b.v; f := lambda() => v ?? 0; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
