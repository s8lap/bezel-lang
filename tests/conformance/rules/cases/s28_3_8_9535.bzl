//! case: s28_3_8_9535
//! doc: spec
//! section: 28.3.8
//! title: a scalar record copy captured by a closure added to an outer array from an owning arm is admitted
//! rule: a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap
//!   capture cell
//! cites: 28.3.8, 27.5, 35.5, 9.7
//! expect: run
//! stdout: 19900
//! issue: 9723
//! notes: Harvested from the #9723 reviews (audit/a_recscalar_C; base-green control for the collection shape). The closure over a
//!   P value that holds no borrow has an empty source set; the sum of x.X over 0..199 is 19900.
module Conf;

public record P(X: int, Y: int);

public class Box
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Box;

public choice Slot Empty, Has(owned b: Box);
end Slot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    while i < 200 do
      var o := Slot.Has(new Box(i));
      case move o of
        Has(b) => do var x := new P(b.v, 1); fs.Add(lambda() => x.X); end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    var total := 0;
    for var g in fs do total := total + g(); end;
    Console.WriteLine(total);
  end Main;
end Program;
