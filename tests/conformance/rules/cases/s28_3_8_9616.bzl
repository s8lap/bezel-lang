//! case: s28_3_8_9616
//! doc: spec
//! section: 28.3.8
//! title: a ref argument of a borrow-free record type is no caller storage, so a later add is admitted
//! rule: whose type, after substitution, can carry a borrow
//! cites: 28.3.8, 22.3, 9.1, 28.11
//! expect: run
//! stdout: 1600
//! issue: 9767
//! notes: Harvested from the #9767 review (r43-rev-c212-9767, probe d_rec_ref). `Rec(n: int)` carries no borrow, so its `ref` location is not caller storage. Trace per iteration: `MutRec(ref r)` sets r to Rec(7), `h.Add(b)` makes `loc.Count` 1, total grows by 7 + 1 = 8; 200 iterations print 1600.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot Empty, Has(owned b: Box);
end OSlot;

public record Rec(n: int);

public class Program
  public static method MutRec(ref r: Rec)
    r := new Rec(7);
  end MutRec;
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var loc := new Array<Box>(); var h := loc; var r := new Rec(1); MutRec(ref r); h.Add(b); total := total + r.n + loc.Count; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
