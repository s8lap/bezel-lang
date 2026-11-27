//! case: l5_9990
//! doc: stdlib
//! section: 5
//! title: a Max selector forwarding to a function parameter whose callback consumes its minted string
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 28.3
//! expect: run
//! stdout: 2
//! issue: 9540
//! notes: Harvested from the #9540 review (r43-rev-m234-9540, probe a9_mint_consumed_in_cb).
//!   Admitted control for the Min/Max selector forwarding to a function value: the projected
//!   value mints nothing the aggregation would launder. The output follows from the declared
//!   Max<U> signature alone. Both projections are the length 2 of s3 and s9, so the greatest is
//!   2.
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
  static method S(a: Array<Box>, f: (Box) -> int): int => a.Max(lambda(x) => f(x));

  public static method Main()
    var a := new Array<Box>();
    using var b1 := new Box(3);
    using var b2 := new Box(9);
    a.Add(b1);
    a.Add(b2);
    Console.WriteLine(Program.S(a, lambda(b) => ("s" + b.V().ToString()).Length));
  end Main;
end Program;
