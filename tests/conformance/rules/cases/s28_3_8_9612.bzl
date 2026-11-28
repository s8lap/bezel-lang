//! case: s28_3_8_9612
//! doc: spec
//! section: 28.3.8
//! title: an owning-match arm-local alias passed by ref to a constructor, then added to, is rejected
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 28.11, 35.5, 22.7
//! expect: reject
//! diagnostic: outlive
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe j_ctor_ref). The constructor `Cap(ref r, x)` may store its plain parameter `x` (here the outer array `bs`) into `r`; the constructed object is itself a source the location may receive. After the call `h` may denote `bs`, which outlives the arm, and `h.Add(b)` adds the arm payload to it. Deletion test: without `h.Add(b);` the file compiles.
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
    var bs := new Array<Box>();
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; var c := new Cap(ref h, bs); h.Add(b); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
  end Main;
end Program;
