//! case: s28_3_8_9556
//! doc: spec
//! section: 28.3.8
//! title: a copy of a body record with an `int` auto-property, captured by a stored lambda, is
//!   accepted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source
//!   value, a `string` — contributes nothing
//! cites: 3.6, 9.2, 35.4
//! expect: run
//! stdout: 19900
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   p16_bodyrec_autoprop_int_twin). Admitting twin of s28_3_8_9550: the property is an int,
//!   a value type that holds no borrow. Hand trace: each box i copies W = i; the 200 stored
//!   lambdas sum 0..199 = 19900.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record RW
  public readonly property W: int;

  public constructor(w: int)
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
    rw := new RW(x);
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
        Has(b) => do var x: RW := b.rw; fs.Add(lambda() => x.W); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
