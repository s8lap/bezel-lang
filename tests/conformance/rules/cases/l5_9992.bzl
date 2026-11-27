//! case: l5_9992
//! doc: stdlib
//! section: 5
//! title: a Max selector forwarding to a function parameter whose callback returns a borrowed string field
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 28.3
//! expect: run
//! stdout: n
//! issue: 9540
//! notes: Harvested from the #9540 review (r43-rev-m234-9540, probe a1_borrow). Admitted control
//!   for the Min/Max selector forwarding to a function value: the projected value mints nothing
//!   the aggregation would launder. The output follows from the declared Max<U> signature alone.
//!   Both elements project the string n.
module Conf;
import System.Collections.Linq;

public class Box
  private _v: int;
  private _n: string;

  public constructor(v: int)
    _v := v;
    _n := "n";
  end constructor;

  public method V(): int => _v;
  public method Name(): string => _n;
end Box;

public class Program
  static method S(a: Array<Box>, f: (Box) -> string): string => a.Max(lambda(x) => f(x));

  public static method Main()
    var a := new Array<Box>();
    using var b1 := new Box(3);
    using var b2 := new Box(9);
    a.Add(b1);
    a.Add(b2);
    Console.WriteLine(Program.S(a, lambda(b: Box) => b.Name()));
  end Main;
end Program;
