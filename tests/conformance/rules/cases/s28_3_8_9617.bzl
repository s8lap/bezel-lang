//! case: s28_3_8_9617
//! doc: spec
//! section: 28.3.8
//! title: an alias reassigned through a ref call, with the add made through another alias, is admitted
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 28.11, 35.5
//! expect: run
//! stdout: 200
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe s_ref_h_store_other). `SetTo(ref h, bs)` may leave `h` denoting outer storage, but the add goes through `loc`, a separate arm-local collection the call never reached. Trace per iteration: `loc.Add(b)` makes `loc.Count` 1; `h` now denotes the outer `bs`, which nothing adds to, so `h.Count` is 0; total grows by 1 + 0; 200 iterations print 200.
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
  public static method SetTo(ref r: Array<Box>, x: Array<Box>)
    r := x;
  end SetTo;
  public static method Main()
    var bs := new Array<Box>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; SetTo(ref h, bs); loc.Add(b); total := total + loc.Count + h.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
