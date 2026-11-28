//! case: s28_3_8_9619
//! doc: spec
//! section: 28.3.8
//! title: an out var of type int is no caller storage, so an alias added to afterwards is admitted
//! rule: whose type, after substitution, can carry a borrow
//! cites: 28.3.8, 22.3, 28.11, 35.5
//! expect: run
//! stdout: 2600
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe v_outvar_int). `out var n` is an `int` location, which cannot carry a borrow. Trace per iteration: Fill sets n to 12, `h.Add(b)` makes `loc.Count` 1, total grows by 12 + 1 = 13; 200 iterations print 2600.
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
  public static method Fill(out n: int): bool
    n := 12;
    return true;
  end Fill;
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; var ok := Fill(out var n); h.Add(b); total := total + n + loc.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
