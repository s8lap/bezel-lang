//! case: s28_3_8_9534
//! doc: spec
//! section: 28.3.8
//! title: a scalar record copy captured by a closure assigned to an outer local from an owning arm is admitted
//! rule: a value type that holds none, a null-source value, a `string` — contributes nothing, and lives in its heap
//!   capture cell
//! cites: 28.3.8, 27.5, 35.5, 9.7
//! expect: run
//! stdout: 199
//! issue: 9723
//! notes: Harvested from the #9723 reviews (audit/a_recscalar_A; base-green, a control for the assignment shape). P holds two ints and no borrow, so a
//!   captured P is "a value type that holds none". The last pass leaves x = P(199, 1); f() prints x.X = 199.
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
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < 200 do
      var o := Slot.Has(new Box(i));
      case move o of
        Has(b) => do var x := new P(b.v, 1); f := lambda() => x.X; end,
        Empty => ()
      end case;
      i := i + 1;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
