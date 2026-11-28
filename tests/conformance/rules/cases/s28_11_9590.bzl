//! case: s28_11_9590
//! doc: spec
//! section: 28.11
//! title: a store through an out var bound to a collection held by an outer holder's field is rejected
//! rule: the collection is a field, is reachable from one
//! cites: 28.3, 22.4, 35.5
//! expect: reject
//! diagnostic: collection store rule
//! issue: 9749
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r02). The inline out var h is a borrow whose
//!   sources are the call's (22.4), here the outer holder's boxes field, so the collection h names is reachable
//!   from a field; b is the owning match's payload binding, disposed at the arm's end (35.5), so storing a borrow
//!   of it into h is rejected at the store site (28.11 clause 2). The base accepted this and the stored borrow
//!   dangled after the arm (heap-use-after-free). The same program with h.Add(b) replaced by a read of h.Count
//!   compiles.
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

public class Holder
  private owned boxes: Array<Box>;
  public constructor()
    boxes := new Array<Box>();
  end constructor;
  public method TryBoxes(out r: Array<Box>): bool
    r := boxes;
    return true;
  end TryBoxes;
end Holder;

public class Program
  public static method Main()
    var holder := new Holder();
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          _ := holder.TryBoxes(out var h);
          h.Add(b);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
  end Main;
end Program;
