//! case: s28_3_8_9554
//! doc: spec
//! section: 28.3.8
//! title: a copy of a generic record instantiated at a class, captured by a stored lambda, is
//!   rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 3.6, 9.2
//! expect: reject
//! diagnostic: source set
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   a01_generic_rec_class_prop). A component whose declared type is a type parameter is
//!   classified after substitution (3.6 rule 2): G<Inner> holds a borrow.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record G<T>
  public readonly property V: T;

  public constructor(v: T)
    V := v;
  end constructor;
end G;

public class Box
  public v: int;
  public owned inner: Inner;
  public g: G<Inner>;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    g := new G<Inner>(inner);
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
        Has(b) => do var x: G<Inner> := b.g; fs.Add(lambda() => x.V.n); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
