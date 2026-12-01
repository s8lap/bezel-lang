//! case: s28_3_8_9968
//! doc: spec
//! section: 28.3.8
//! title: a closure over an inline array of ints read from the owning-match payload may be stored
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap capture cell
//! cites: 28.3.8, 35.5
//! expect: run
//! stdout: 40007
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe V06). The ints b.v and b.v + 1
//!   are copied into a non-owning inline array of int, which holds no borrow, so the closure
//!   over it has an empty source set. Trace: each iteration adds x[0] + x[1] = i + (i + 1) =
//!   2i + 1; the sum over 0..199 is 2 * 19900 + 200 = 40000, plus other.v = 7: 40007. Green on
//!   the base too.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record R(I: Box);

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var other := new Box(7);
    var fs := new Array<() -> int>();
    var ss := new Array<() -> string>();
    var rs := new Array<R>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(var b) => do var x: [2]int := [b.v, b.v + 1]; fs.Add(lambda() => x[0] + x[1]); end,
        Empty => ()
      end;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
