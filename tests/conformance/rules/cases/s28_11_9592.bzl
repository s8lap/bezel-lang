//! case: s28_11_9592
//! doc: spec
//! section: 28.11
//! title: a store inside a lambda body that is never called is rejected at the store site
//! rule: The store-site check is structural and decidable
//! cites: 28.3, 35.5
//! expect: reject
//! diagnostic: store rule
//! issue: 9752
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r09; the lambda-body half is #9752). The store
//!   check judges the store site in the program text, not whether it executes (the same way a store in a dead `if
//!   false` branch is judged): bs.Add(b) in the lambda body stores a borrow of the payload binding b into bs, a
//!   local of strictly wider scope (28.11 clause 2), although g is never called. The base accepted it. The same
//!   program with the lambda body reading bs.Count compiles.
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
          var g := lambda() => bs.Add(b);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
  end Main;
end Program;
