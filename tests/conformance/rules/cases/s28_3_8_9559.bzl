//! case: s28_3_8_9559
//! doc: spec
//! section: 28.3.8
//! title: a copy of a record with `string?` and `int` properties, captured by a stored lambda, is
//!   accepted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source
//!   value, a `string` — contributes nothing
//! cites: 3.6, 9.2, 35.4
//! expect: run
//! stdout: 800
//! issue: 9739
//! notes: Harvested from the #9739 / #9730 reviews (r43-rev-c199ff-9739, probe
//!   a09_string_opt_prop). A string contributes nothing (28.3.8 clause 1). Hand trace: K = 4
//!   for each of 200 lambdas: 800.
module Conf;

public class Inner
  public n: int;

  public constructor(x: int)
    n := x;
  end constructor;
end Inner;

public record RS
  public readonly property S: string?;
  public readonly property K: int;

  public constructor(s: string?, k: int)
    S := s;
    K := k;
  end constructor;
end RS;

public class Box
  public v: int;
  public owned inner: Inner;
  public r: RS;

  public constructor(x: int)
    v := x;
    inner := new Inner(x);
    r := new RS(null, 4);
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
        Has(b) => do var x: RS := b.r; fs.Add(lambda() => x.K); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
