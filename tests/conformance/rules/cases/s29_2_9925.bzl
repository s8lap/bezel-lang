//! case: s29_2_9925
//! doc: spec
//! section: 29.2
//! title: direct MoveNext and Current calls on a leaf and on its Mid<long> view read the ancestor at Pair
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 20000000014
//! issue: 10042
//! notes: Harvested from the rev-m41 (#10042) review (probe p6_direct_static_leaf_and_iface, re-spelled
//!   with the property Current; written fresh from 29.2 and 14.1)
module Conf;
// trace: e is a Leaf: two MoveNext rounds, each adds Current.A + Current.B = 5000000007: 10000000014. m is the same class viewed as Mid<long>: two rounds add Current.A = 5000000000 each: 10000000000.
// trace: Total 20000000014.

public record Pair<V>(A: V, B: V);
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

public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>)
    base(t);
  end constructor;
end Mid;

public class Leaf: Mid<long>
  public constructor(t: Pair<long>)
    base(t);
  end constructor;
end Leaf;

public class Program
  public static method Main()
    var n: long := 0;
    using var e := new Leaf(new Pair<long>(5000000000L, 7L));
    while e.MoveNext() do
      n := n + e.Current.A + e.Current.B;
    end while;
    using var m: Mid<long> := new Leaf(new Pair<long>(5000000000L, 7L));
    while m.MoveNext() do
      n := n + m.Current.A;
    end while;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
