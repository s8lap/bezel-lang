//! case: s28_3_8_9557
//! doc: spec
//! section: 28.3.8
//! title: a copy of a nullable scalar record field of the payload, captured by a stored lambda,
//!   is accepted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source
//!   value, a `string` — contributes nothing
//! cites: 3.6, 9.2, 35.4
//! expect: run
//! stdout: 19900
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   p05_nullable_scalar_rec). P holds no borrow and P? follows it (3.6 nullable forms).
//!   Hand trace: the lambda of box i returns X = i; the sum is 19900.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record P(X: int, Y: int);

public class Box
  public v: int;
  public pp: P?;

  public constructor(x: int)
    v := x;
    pp := new P(x, 2);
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
        Has(b) => do var x: P? := b.pp; fs.Add(lambda() => (if x = null then 0 else x!.X)); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
