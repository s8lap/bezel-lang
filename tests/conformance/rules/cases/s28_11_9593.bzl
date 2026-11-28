//! case: s28_11_9593
//! doc: spec
//! section: 28.11
//! title: a store into a lambda parameter's collection of the arm's payload borrow is rejected
//! rule: is held by a parameter that is not `owned` or reached through one (caller storage, which outlives every
//!   scope of the body)
//! cites: 28.3, 35.5
//! expect: reject
//! diagnostic: owned local
//! issue: 9752
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r30; the lambda-body half is #9752). Inside
//!   the lambda body xs is a parameter that is not owned: its collection is caller storage, which the body cannot
//!   bound, so the store of a borrow of the payload binding b (35.5) is rejected at the store site by 28.11 clause
//!   2 even though this caller passes an arm-local collection. The base accepted it. The same program with the
//!   lambda body reading xs.Count compiles.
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
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          var loc := new Array<Box>();
          var g := lambda(xs: Array<Box>) => xs.Add(b);
          g(loc);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
  end Main;
end Program;
