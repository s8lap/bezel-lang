//! case: s28_3_8_9967
//! doc: spec
//! section: 28.3.8
//! title: a closure over a borrow-free record built from the owning-match payload may be stored
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap capture cell
//! cites: 28.3.8, 35.5
//! expect: run
//! stdout: 20107
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe V02; producer candidate A01).
//!   P(A: int, S: string) has no class component, so it holds no borrow, and b.v is an int:
//!   the closure's source set is empty and the store is admitted. Trace: each iteration i adds
//!   i + 1 (x.A = i, x.S.Length = 1) and the final line adds other.v = 7 and rs.Count = 0:
//!   sum(0..199) = 19900, plus 200, plus 7 = 20107. Green on the base too (a spec-decided
//!   control).
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record P(A: int, S: string);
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
        Has(var b) => do var x := new P(b.v, "s"); fs.Add(lambda() => x.A + x.S.Length); end,
        Empty => ()
      end;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
