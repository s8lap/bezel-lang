//! case: s28_3_8_9618
//! doc: spec
//! section: 28.3.8
//! title: a lambda that passes its own int local by ref is no caller storage, so a later add is admitted
//! rule: whose type, after substitution, can carry a borrow
//! cites: 28.3.8, 22.3, 27.5, 28.11
//! expect: run
//! stdout: 200
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe u_lambda_int_ref). The lambda's `Bump(ref q)` targets an `int` local of the lambda itself, a type that cannot carry a borrow, so it marks nothing. Trace per iteration: g() runs Bump (q is local to the lambda), `h.Add(b)` makes `loc.Count` 1; 200 iterations print 200.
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
  public static method Bump(ref n: int)
    n := n + 1;
  end Bump;
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => do var q := 0; Bump(ref q); end; g(); h.Add(b); total := total + loc.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
