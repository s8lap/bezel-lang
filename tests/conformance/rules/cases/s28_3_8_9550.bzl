//! case: s28_3_8_9550
//! doc: spec
//! section: 28.3.8
//! title: a copy of a body record with a class-typed auto-property, captured by a stored lambda,
//!   is rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 3.6, 9.2
//! expect: reject
//! diagnostic: source set
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   p01_bodyrec_autoprop_class). A body record's storage is its auto-properties (9.2), so
//!   RW holds the borrow carried by its class-typed property W; the captured copy x
//!   contributes the sources of the borrows it carries (28.3.8 clause 1), which are
//!   non-empty. The #9739 first commit admitted this program (an ASan use-after-free); the
//!   fix-forward closed it.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record RW
  public readonly property W: Inner;

  public constructor(w: Inner)
    W := w;
  end constructor;
end RW;

public class Box
  public v: int;
  public owned inner: Inner;
  public rw: RW;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    rw := new RW(inner);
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
        Has(b) => do var x: RW := b.rw; fs.Add(lambda() => x.W.n); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
