//! case: s28_11_9596
//! doc: spec
//! section: 28.11
//! title: a lambda capturing only a value local copied from the payload is storable into an outer collection
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a `string` —
//!   contributes nothing
//! cites: 28.3, 28.3.8, 35.5
//! expect: run
//! stdout: 19900
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r14). n is an int copied out of the payload,
//!   so the captured value carries no borrow and contributes nothing to the lambda's source set: the store into
//!   the outer fs is admitted. Each pass binds a fresh n (27.5), so the closures return 0, 1, ..., 199: 199 * 200
//!   / 2 = 19900. Same output on the base.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          var n := b.v;
          fs.Add(lambda() => n);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
    for var g in fs do total := total + g(); end for;
    Console.WriteLine(total);
  end Main;
end Program;
