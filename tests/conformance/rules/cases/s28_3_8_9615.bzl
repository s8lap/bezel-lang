//! case: s28_3_8_9615
//! doc: spec
//! section: 28.3.8
//! title: an arm-local alias passed by value to a callee, then added to, is admitted
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 22.3, 28.11, 35.5
//! expect: run
//! stdout: 200
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe c_byvalue; the admitting twin of s28_3_8_9610). A by-value argument names no `ref` or `out` location, so the caller-storage sentence does not apply and `Use(h)` cannot make `h` denote anything new. Trace per iteration: `Use(h)` reads the empty `loc` (0), `h.Add(b)` makes `loc.Count` 1, so total grows by 0 + 1; 200 iterations print 200.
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
  public static method Use(r: Array<Box>): int
    return r.Count;
  end Use;
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; total := total + Use(h); h.Add(b); total := total + loc.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
