//! case: s28_3_8_9611
//! doc: spec
//! section: 28.3.8
//! title: an arm alias passed by ref through a receiver that stores its field, then added to, is rejected
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 28.11, 35.5
//! expect: reject
//! diagnostic: outlive
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe i_recv_ref). `holder.SetIt(ref h)` may store a borrow sourced at its receiver `holder`, which lives outside the arm, into `h`; `h.Add(b)` then adds the arm payload to storage that may be the receiver's. Deletion test: without `h.Add(b);` the file compiles. Accepting twin s28_3_8_9615.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot Empty, Has(owned b: Box);
end OSlot;

public class Holder
  private owned boxes: Array<Box>;

  public constructor()
    boxes := new Array<Box>();
  end constructor;

  public method SetIt(ref r: Array<Box>)
    r := boxes;
  end SetIt;
end Holder;

public class Program
  public static method Main()
    using var holder := new Holder();
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; holder.SetIt(ref h); h.Add(b); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
  end Main;
end Program;
