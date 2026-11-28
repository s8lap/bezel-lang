//! case: s28_3_8_9614
//! doc: spec
//! section: 28.3.8
//! title: a ref constructor call with all arguments arm-local still marks the alias: a later add is rejected
//! rule: The rule reads only the callee's signature: a callee that stores nothing is checked as one that stores everything.
//! cites: 28.3.8, 28.11, 35.5, 22.7
//! expect: reject
//! diagnostic: outlive
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe k_ctor_ref_local). Every argument of `new Cap(ref h, loc2)` is an arm-local, but the rule reads only the callee's signature: the constructor is checked as one that stores everything, and the constructed object is itself a borrow source the location may receive. After the call `h` may carry sources that outlive the arm, so `h.Add(b)` is rejected. This is the flip the review ruled REQUIRED (a read-only callee cannot be told from a storing one at the call site). Deletion test: without `h.Add(b);` the file compiles.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot Empty, Has(owned b: Box);
end OSlot;

public class Cap
  public constructor(ref r: Array<Box>, x: Array<Box>)
    r := x;
  end constructor;
end Cap;

public class Program
  public static method Main()
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var loc2 := new Array<Box>(); var h := loc; var c := new Cap(ref h, loc2); h.Add(b); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
  end Main;
end Program;
