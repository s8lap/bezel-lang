//! case: s29_2_9924
//! doc: spec
//! section: 29.2
//! title: a middle class that swaps two parameters into the ancestor's Dual is read at the leaf's binding
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 10000000014
//! issue: 10042
//! notes: Harvested from the rev-m41 (#10042) review (probe p3_swapped_two_params; written fresh from 29.2
//!   and 14.1)
module Conf;
// trace: Mid<P, Q>: AbsG<Dual<Q, P>>; Leaf: Mid<int, long> gives T = Dual<long, int>. The element Dual(5000000000, 7) has A + B = 5000000007, yielded twice: 10000000014.

public record Dual<X, Y>(A: X, B: Y);

public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T)
    _t := t;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;

public abstract class Mid<P, Q>: AbsG<Dual<Q, P>>
  public constructor(t: Dual<Q, P>)
    base(t);
  end constructor;
end Mid;

public class Leaf: Mid<int, long>
  public constructor(t: Dual<long, int>)
    base(t);
  end constructor;
end Leaf;

public class Src: IEnumerable<Dual<long, int>>
  public virtual method GetEnumerator(): owned IEnumerator<Dual<long, int>>
    return new Leaf(new Dual<long, int>(5000000000L, 7));
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x.A + x.B;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
