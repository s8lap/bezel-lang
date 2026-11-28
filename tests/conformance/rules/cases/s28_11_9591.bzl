//! case: s28_11_9591
//! doc: spec
//! section: 28.11
//! title: a store through a collection returned by a lambda that captures an outer collection is rejected
//! rule: stored into a collection that provably outlives that scope
//! cites: 28.3, 28.3.8, 35.5
//! expect: reject
//! diagnostic: collection store rule
//! issue: 9749
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r04). mk captures the outer local bs and
//!   returns it, so the call's result h names bs, a local of strictly wider scope than the payload binding b
//!   (35.5); h.Add(b) stores a borrow of b into it, which 28.11 clause 2 rejects at the store site. The base
//!   accepted it and the stored borrow dangled after the arm (heap-use-after-free). The same program with h.Add(b)
//!   replaced by a read of h.Count compiles.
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
    var bs := new Array<Box>();
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          var mk := lambda() => bs;
          var h := mk();
          h.Add(b);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
  end Main;
end Program;
