//! case: s28_3_8_9558
//! doc: spec
//! section: 28.3.8
//! title: a copy of a doubly nested record with scalar properties, captured by a stored lambda,
//!   is accepted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source
//!   value, a `string` — contributes nothing
//! cites: 3.6, 9.2, 35.4
//! expect: run
//! stdout: 1000
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   a04_nested2_scalar_prop). Admitting twin of s28_3_8_9552. Hand trace: each lambda
//!   returns 5; 200 of them sum to 1000.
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

public record R2
  public readonly property A: RW;

  public constructor(a: RW)
    A := a;
  end constructor;
end R2;

public record R3
  public readonly property B: R2;

  public constructor(a: R2)
    B := a;
  end constructor;
end R3;

public class Box
  public v: int;
  public owned inner: Inner;
  public r: R3;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    r := new R3(new R2(new RW(5)));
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
        Has(b) => do var x: R3 := b.r; fs.Add(lambda() => x.B.A.W); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
