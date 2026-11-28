//! case: s28_3_8_9590
//! doc: spec
//! section: 28.3.8
//! title: a lambda returning the arm's payload borrow cannot feed an assignment to an outer local
//! rule: A borrow may not be assigned to a local whose scope strictly encloses the borrow's source's scope
//! cites: 28.3, 35.5
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r10). g returns the payload binding b (35.5),
//!   so g() carries b as its source; assigning it to keep, a local declared outside the arm, is an assignment to a
//!   local whose scope strictly encloses the source's scope. Rejected on both the base and the fixed tree: it pins
//!   that the #9752 handling of a return inside a lambda body opens no hole.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var keep: Box? := null;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          var g := lambda() => b;
          keep := g();
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
  end Main;
end Program;
