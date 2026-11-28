//! case: s28_3_8_9591
//! doc: spec
//! section: 28.3.8
//! title: a store through a ref-argument location rebound by a call is judged at the call's carried borrows
//! rule: The caller therefore treats each such location as receiving any borrow the call carries
//! cites: 28.11, 22.3, 35.5
//! expect: reject
//! diagnostic: stores a borrow of owning-match payload binding
//! issue: 9767
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r24), flipped by the fix of #9767 (rev-h55). h
//!   is passed as a ref argument, so it is caller storage the call may rebind: the caller treats the location as
//!   receiving any borrow the call carries, and the rule reads only the callee's signature, so the body of SetTo
//!   (which stores only the plain parameter x) does not narrow what h holds afterwards. h is therefore not an
//!   arm-local collection at the store h.Add(b), which stores a borrow of the owning-match payload binding b
//!   (35.5) and is rejected at the store site by 28.11 clause 2 (the compiler names the call's receiver Util as
//!   the source h aliases). The same program with the store written loc2.Add(b) (no ref rebinding in play)
//!   compiles. The base accepted this program and printed 200.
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

public class Util
  public static method SetTo(ref r: Array<Box>, x: Array<Box>)
    r := x;
  end SetTo;
end Util;

public class Program
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          var loc := new Array<Box>();
          var loc2 := new Array<Box>();
          var h := loc;
          Util.SetTo(ref h, loc2);
          h.Add(b);
          total := total + loc2.Count;
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
