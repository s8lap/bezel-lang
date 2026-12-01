//! case: s29_2_9923
//! doc: spec
//! section: 29.2
//! title: a three-level chain in which each level wraps its parameter in Pair is read at the leaf's binding
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 8000000022
//! issue: 10042
//! notes: Harvested from the rev-m41 (#10042) review (probe p2_three_level_wrapping_each, re-spelled with
//!   the property Current; written fresh from 29.2 and 14.1)
module Conf;
// trace: Leaf: M1<long>, M1<U>: M2<Pair<U>>, M2<V>: AbsG<Pair<V>>: T = Pair<Pair<long>>. The element is Pair(Pair(1, 2), Pair(4000000000, 8)): 1 + 2 + 4000000000 + 8 = 4000000011.
// trace: Yielded twice: 8000000022.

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

public abstract class M1<U>: M2<Pair<U>>
  public constructor(t: Pair<Pair<U>>)
    base(t);
  end constructor;
end M1;

public class Leaf: M1<long>
  public constructor(t: Pair<Pair<long>>)
    base(t);
  end constructor;
end Leaf;

public class Src: IEnumerable<Pair<Pair<long>>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<Pair<long>>>
    return new Leaf(new Pair<Pair<long>>(new Pair<long>(1L, 2L), new Pair<long>(4000000000L, 8L)));
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x.A.A + x.A.B + x.B.A + x.B.B;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
