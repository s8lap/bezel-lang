//! case: s28_11_9594
//! doc: spec
//! section: 28.11
//! title: a store of a lambda-returned payload borrow into an outer collection is rejected
//! rule: stored into a collection that provably outlives that scope
//! cites: 28.3, 28.3.8, 35.5
//! expect: reject
//! diagnostic: collection store rule
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r12). g() carries the payload binding b as its
//!   source (35.5), and bs.Add(k) stores that borrow into bs, a local of strictly wider scope: rejected at the
//!   store site by 28.11 clause 2 on both the base and the fixed tree. The same program with bs.Add(k) replaced by
//!   a read of k.v compiles.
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
          var g := lambda() => b;
          var k := g();
          bs.Add(k);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
  end Main;
end Program;
