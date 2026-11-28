//! case: s28_3_8_9620
//! doc: spec
//! section: 28.3.8
//! title: a non-escaping lambda that only reads an arm-local alias does not stop a later add through it
//! rule: is caller storage: the callee may store into it a borrow sourced at its receiver, a plain parameter, or static storage, and a borrow of its own scope-bound locals, temporaries or `owned` parameters is rejected there as at a field.
//! cites: 28.3.8, 27.5, 28.11, 35.5
//! expect: run
//! stdout: 200
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe g_lambda_nowrite). The lambda reads `h` and writes through no `ref` or `out` argument, so nothing marks `h`. Trace per iteration: `h.Add(b)` makes `loc.Count` 1 and g() returns h.Count = 1; 200 iterations print 200.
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
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Count; h.Add(b); total := total + g(); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
