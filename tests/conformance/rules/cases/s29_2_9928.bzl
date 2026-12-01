//! case: s29_2_9928
//! doc: spec
//! section: 29.2
//! title: two middle classes, one with its own parameter name T, forward the ancestor binding to the leaf
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 10000000014
//! issue: 10058
//! notes: Harvested from the rev-c28 (#10058) review (probe e2_mixed_spellings, re-spelled with the
//!   property Current; written fresh from 29.2 and 14.1)
module Conf;
// trace: Mid0<U>: AbsG<U>, Mid<T>: Mid0<Pair<T>>, Leaf: Mid<long>: the ancestor's T is Pair<long>. n = 2 * (5000000000 + 7) = 10000000014.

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

public abstract class Mid0<U>: AbsG<U>
  public constructor(t: U)
    base(t);
  end constructor;
end Mid0;

public abstract class Mid<T>: Mid0<Pair<T>>
  public constructor(t: Pair<T>)
    base(t);
  end constructor;
end Mid;

public class Leaf: Mid<long>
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
