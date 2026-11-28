//! case: s28_3_8_9537
//! doc: spec
//! section: 28.3.8
//! title: a closure over an Object borrow of an owning-match payload may not be assigned to an outer local
//! rule: A borrowed local may not be captured by a closure that may outlive the borrow's source.
//! cites: 28.3.8, 27.5, 35.5
//! expect: reject
//! diagnostic: outlive
//! issue: 9723
//! notes: Harvested from the #9723 reviews (old/p27, the gtest control moved to the corpus). x is a borrow of b, an owned local of the arm's
//!   scope; the closure captures it and is assigned to f, which outlives the arm. Rejected on the base as well as the tip. Accepting twin:
//!   s28_3_8_9531 (the same shape over an int copy).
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
        Has(b) => do var x: Object := b; f := lambda() => x.ToString().Length; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
