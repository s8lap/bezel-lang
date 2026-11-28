//! case: s28_3_8_9561
//! doc: spec
//! section: 28.3.8
//! title: a copy of a record with a computed property over a scalar, captured by a stored lambda,
//!   is accepted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source
//!   value, a `string` — contributes nothing
//! cites: 3.6, 9.2, 35.4
//! expect: run
//! stdout: 1600
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   a11_computed_over_scalar). A computed property is not storage (9.2: storage is the
//!   auto-properties). Hand trace: Dbl = 8; 200 lambdas sum to 1600.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record RK
  public readonly property K: int;
  public property Dbl: int => K * 2;

  public constructor(k: int)
    K := k;
  end constructor;
end RK;

public class Box
  public v: int;
  public owned inner: Inner;
  public r: RK;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    r := new RK(4);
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
        Has(b) => do var x: RK := b.r; fs.Add(lambda() => x.Dbl); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
