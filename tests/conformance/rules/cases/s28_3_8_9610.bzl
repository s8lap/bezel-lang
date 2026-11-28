//! case: s28_3_8_9610
//! doc: spec
//! section: 28.3.8
//! title: an arm alias passed by ref to a callee that may store static storage, then added to, is rejected
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 28.11, 35.5
//! expect: reject
//! diagnostic: outlive
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe a_static_callee; admitting twin s28_3_8_9615, which passes the alias by value). `GrabS` stores a static array into its `ref` location (measured as an ASan heap-use-after-free when admitted). The call is checked against the signature alone, so `h` may afterwards denote storage that outlives the arm, and adding the arm's payload `b` to it stores a borrow of an arm-scoped owned local into outliving storage. Deletion test: without `h.Add(b);` the file compiles.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot Empty, Has(owned b: Box);
end OSlot;

public class Program
  public static readonly S: Array<Box> := new Array<Box>();
  public static method GrabS(ref r: Array<Box>)
    r := S;
  end GrabS;
  public static method Main()
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; GrabS(ref h); h.Add(b); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
  end Main;
end Program;
