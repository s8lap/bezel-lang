//! case: s28_3_8_9613
//! doc: spec
//! section: 28.3.8
//! title: an arm-local alias passed as out var to a call in an if condition, then added to, is rejected
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 28.11, 35.5, 22.3
//! expect: reject
//! diagnostic: outlive
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe h_outvar_nested). `holder.TryBoxes(out h)` sits as a call argument inside an `if` condition. A plain `out` location is caller storage under the same sentence: the callee stores a borrow sourced at its receiver into it, so after the call `h` may denote the receiver's field and `h.Add(b)` adds the arm payload to outliving storage. Deletion test: without `h.Add(b);` the file compiles.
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

  public method TryBoxes(out r: Array<Box>): bool
    r := boxes;
    return true;
  end TryBoxes;
end Holder;

public class Program
  public static method Id(b: bool): bool
    return b;
  end Id;

  public static method Main()
    using var holder := new Holder();
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; if Id(holder.TryBoxes(out h)) then h.Add(b); end; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
  end Main;
end Program;
