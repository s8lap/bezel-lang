//! case: s29_2_9929
//! doc: spec
//! section: 29.2
//! title: a middle class spelling its parameter T like the ancestor's, wrapped twice, binds Pair<Pair<long>>
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 10000000004
//! issue: 10058
//! notes: Harvested from the rev-c28 (#10058) review (probe e3_three_levels_wrap_twice, re-spelled with
//!   the property Current; written fresh from 29.2 and 14.1 (the #10058 same-spelling shape))
module Conf;
// trace: AbsG<T>, Mid0<T>: AbsG<Pair<T>>, Mid<T>: Mid0<Pair<T>>, Leaf: Mid<long>: Mid0<Pair<long>>: AbsG<Pair<Pair<long>>>. The element is Pair(Pair(5000000000, 7), Pair(1, 2)): x.A.A + x.B.B = 5000000000 + 2.
// trace: Yielded twice: 10000000004.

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

public abstract class Mid0<T>: AbsG<Pair<T>>
  public constructor(t: Pair<T>)
    base(t);
  end constructor;
end Mid0;

public abstract class Mid<T>: Mid0<Pair<T>>
  public constructor(t: Pair<Pair<T>>)
    base(t);
  end constructor;
end Mid;

public class Leaf: Mid<long>
  public constructor(t: Pair<Pair<long>>)
    base(t);
  end constructor;
end Leaf;

public class Src: IEnumerable<Pair<Pair<long>>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<Pair<long>>>
    return new Leaf(new Pair<Pair<long>>(new Pair<long>(5000000000L, 7L), new Pair<long>(1L, 2L)));
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x.A.A + x.B.B;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
