//! case: s28_3_8_9553
//! doc: spec
//! section: 28.3.8
//! title: a copy of a record with an interface-typed auto-property, captured by a stored lambda,
//!   is rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 3.6, 9.7
//! expect: reject
//! diagnostic: source set
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   a12_iface_prop_class). An interface-typed field is borrow-carrying (9.7: a field
//!   declared Object or an interface type, nullable or not, is borrow-carrying). Variant of
//!   the review's probe with a class that implements the interface; the record is built from
//!   the Box's own owned field, so the constructor carries no second ground.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public interface IN
  method N(): int;
end IN;

public class Impl: IN
  public method N(): int => 1;
end Impl;

public record RI
  public readonly property I: IN;

  public constructor(i: IN)
    I := i;
  end constructor;
end RI;

public class Box
  public v: int;
  public owned impl: Impl;
  public r: RI;

  public constructor(x: int)
    v := x;
    impl := new Impl();
    r := new RI(impl);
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
        Has(b) => do var x: RI := b.r; fs.Add(lambda() => x.I.N()); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
