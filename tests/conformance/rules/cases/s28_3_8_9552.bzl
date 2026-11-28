//! case: s28_3_8_9552
//! doc: spec
//! section: 28.3.8
//! title: a copy of a doubly nested record with a class property, captured by a stored lambda, is
//!   rejected
//! rule: a store of a function value admits a capture-free value and rejects one whose source set
//!   is non-empty
//! cites: 28.3.8, 3.6, 9.2
//! expect: reject
//! diagnostic: source set
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   a03_nested2_class_prop). Holding a borrow is read through nested value-kind components
//!   (3.6 holds-borrows: reading this property at a nested value-kind component).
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

public record R2
  public readonly property A: RW;

  public constructor(a: RW)
    A := a;
  end constructor;
end R2;

public class Box
  public v: int;
  public owned inner: Inner;
  public r: R2;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    r := new R2(new RW(inner));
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
        Has(b) => do var x: R2 := b.r; fs.Add(lambda() => x.A.W.n); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
