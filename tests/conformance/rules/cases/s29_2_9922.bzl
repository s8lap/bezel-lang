//! case: s29_2_9922
//! doc: spec
//! section: 29.2
//! title: a three-level chain whose middle wraps its parameter in Pair is read at the leaf's binding in for-in
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 10000000014
//! issue: 10042
//! notes: Harvested from the rev-m41 (#10042) review (probe p1_three_level, re-spelled with the property
//!   Current IEnumerator<T> declares; written fresh from 29.2 and 14.1)
module Conf;
// trace: Leaf: M1<long>, M1<U>: M2<U>, M2<V>: AbsG<Pair<V>>, so the enumerator's T is Pair<long> and Current reads the Pair<long> stored by the constructor.
// trace: The enumerator yields it twice: n = 2 * (5000000000 + 7) = 10000000014.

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

public abstract class M2<V>: AbsG<Pair<V>>
  public constructor(t: Pair<V>)
    base(t);
  end constructor;
end M2;

public abstract class M1<U>: M2<U>
  public constructor(t: Pair<U>)
    base(t);
  end constructor;
end M1;

public class Leaf: M1<long>
  public constructor(t: Pair<long>)
    base(t);
  end constructor;
end Leaf;

public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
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
