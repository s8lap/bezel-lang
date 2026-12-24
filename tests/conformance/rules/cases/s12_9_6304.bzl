//! case: s12_9_6304
//! doc: spec
//! section: 12.9
//! title: a class conforming to an invariant interface at another argument refuses the ordered call
//! rule: Type parameters without `out` or `in` are invariant.
//! cites: 12.9, 14.2, 11.2
//! expect: reject
//! diagnostic: is invariant
//! notes: Derived from the #10019 fix commit's refused shape: `Bb` lists
//!   `IComparable<X>` only, and `IComparable`'s parameter is invariant, so
//!   the conformance gives no `IComparable<Bb>` and the ordered call's
//!   `where T: IComparable<T>` fails at `T = Bb`.

module Conf;
public class X
  public Z: int;
  public constructor() this.Z := 0; end constructor;
end X;
public class Bb: X, IComparable<X>
  public N: int;
  public constructor(n: int) base(); this.N := n; end constructor;
  public method CompareTo(other: X): int => 0;
end Bb;
public class Program
  public static method Main(): int
    using var x := new Bb(3);
    using var y := new Bb(1);
    Console.WriteLine(Math.Min(x, y).N.ToString());
    return 0;
  end Main;
end Program;
