//! case: s28_3_8_9551
//! doc: spec
//! section: 28.3.8
//! title: a copy of a combined-form record with a nullable class property, captured by a lambda,
//!   is rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 3.6, 9.2
//! expect: reject
//! diagnostic: source set
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   p14_combined_rec_autoprop). The positional component K is an auto-property (9.1) and so
//!   is W; the record holds W's borrow (3.6 holds-borrows: at least one borrow-carrying
//!   field).
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record RC(K: int)
  public property W: Inner? := null;
end RC;

public class Box
  public v: int;
  public owned inner: Inner;
  public rc: RC;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    rc := new RC(1);
    rc.W := inner;
  end constructor;
end Box;

public choice OSlot Empty, Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do var x: RC := b.rc; fs.Add(lambda() => x.W!.n); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
